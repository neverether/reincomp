// Compiles one shard again for speed. The release build does this for the
// shards the game spends its time in (tune.mjs); the browser and a first
// launch compile everything with poll and coff alone.
//
// INPUT is poll_instrument's output for the shard, made with --speed
// --inline-poll=teb --direct-calls --inline-stores. Because this only works on
// that output, poll, coff and every object they make stay as they are.
//
//   tune --report=FILE [--no-return=PC]... INPUT          what each function reads and calls
//   tune --solve=PROGRAM [--unread=PC]... FOLDER          the whole program, from FOLDER's *.report and *.returns
//   tune --returns=FILE --program=PROGRAM [--no-return=PC]... INPUT    what callers read after a return
//   tune --program=PROGRAM [--profile=FILE] INPUT OBJECT  the shard itself
//   tune --program=PROGRAM --count=FILE INPUT OBJECT      the same, counting how often each block runs
//
// What it changes, each only where the rest of the program allows it:
//  * registers nobody reads again are no longer written to the State, and LLVM
//    is told that the State and guest memory never overlap (registers.h);
//  * a direct call checks once instead of twice whether the callee left early,
//    and a loop-free function that calls nothing (a leaf) gets no call frame
//    and no poll, because it always finishes promptly;
//  * a call or jump through a register looks its target up in the running
//    context's table of entries, and enters it without going to the runtime;
//  * -O3, with measured counts for every block, and the functions that run
//    most side by side in one section, sharing pages.
#include "registers.h"
#include <llvm/ADT/StringExtras.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/ProfileSummary.h>
#include <llvm/IR/Verifier.h>
#include <llvm/IRReader/IRReader.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/CommandLine.h>
#include <llvm/Support/FileSystem.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/Transforms/Utils/BasicBlockUtils.h>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <sstream>
#include <unordered_map>

using namespace llvm;
using registers::Liveness;
using registers::Program;

[[noreturn]] static void fail(const Twine &message) {
  errs() << "tune: " << message << '\n';
  std::exit(1);
}

static bool isLifted(const Function &function) { return !function.isDeclaration() && function.getName().starts_with("sub_"); }

// A function that has no loop and whose every call is a plain helper: nothing
// in it can hand control on, wait, trap or run for long.
static bool isLeaf(Function &function) {
  for (auto &block : function) for (auto &instruction : block) {
    auto *call = dyn_cast<CallBase>(&instruction);
    if (!call) continue;
    auto *callee = call->getCalledFunction();
    if (!callee) return false;
    const auto name = callee->getName();
    if (name.starts_with("llvm.") || name == "__remill_function_return" || name.starts_with("__remill_read_memory_") ||
        name.starts_with("__remill_write_memory_") || name.starts_with("__remill_flag_computation_") ||
        name.starts_with("__remill_compare_") || name.starts_with("__remill_undefined_") ||
        name.starts_with("__remill_fpu_exception_") || name == "__bunker_guest_poll_fast" || name == "__bunker_guest_poll_slow")
      continue;
    return false;
  }
  std::map<BasicBlock *, unsigned> color;
  for (auto &root : function) if (!color[&root]) {
    std::vector<std::pair<BasicBlock *, unsigned>> stack{{&root, 0}};
    color[&root] = 1;
    while (!stack.empty()) {
      auto &[block, successor] = stack.back();
      auto *end = block->getTerminator();
      if (successor == end->getNumSuccessors()) { color[block] = 2; stack.pop_back(); continue; }
      auto *next = end->getSuccessor(successor++);
      if (color[next] == 1) return false;
      if (!color[next]) { color[next] = 1; stack.emplace_back(next, 0); }
    }
  }
  return true;
}

// Removes the poll of a leaf, blocks included, as if there had never been one.
static void dropPoll(Function &leaf) {
  for (auto &block : leaf) {
    auto *branch = dyn_cast<BranchInst>(block.getTerminator());
    auto *compare = branch && branch->isConditional() ? dyn_cast<ICmpInst>(branch->getCondition()) : nullptr;
    auto *check = compare ? dyn_cast<CallInst>(compare->getOperand(0)) : nullptr;
    if (!check || !check->getCalledFunction() || check->getCalledFunction()->getName() != "__bunker_guest_poll_fast") continue;
    auto *deliver = branch->getSuccessor(0), *next = branch->getSuccessor(1);
    BranchInst::Create(next, branch);
    branch->eraseFromParent();
    compare->eraseFromParent();
    check->eraseFromParent();
    DeleteDeadBlock(deliver);
    if (!MergeBlockIntoPredecessor(next)) fail(leaf.getName() + ": the poll does not end its block");
    return;
  }
  fail(leaf.getName() + " has no poll");
}

// The cheaper calls. runtime/runtime.cpp holds the other side of this contract
// (GuestCallFrame, ExecutionContext and their static_asserts). No builder call
// here has another beside it in its arguments: C++ leaves their order to the
// compiler, and the output must not depend on which one built this tool.
class GuestCalls {
 public:
  explicit GuestCalls(Module &module)
      : module(module), context(module.getContext()), i8(Type::getInt8Ty(context)), i32(Type::getInt32Ty(context)),
        i64(Type::getInt64Ty(context)), ptr(PointerType::getUnqual(context)),
        lifted(FunctionType::get(ptr, {ptr, i64, ptr}, false)),
        likely(MDBuilder(context).createBranchWeights(2000, 1)), unlikely(MDBuilder(context).createBranchWeights(1, 2000)) {}

  size_t direct = 0, leaf = 0, indirect = 0, jumps = 0;

  void rewrite(const Program &program) {
    settleContext();
    weighHelpers();
    auto *jump = module.getFunction("__remill_jump");
    if (jump && (!jump->isDeclaration() || jump->getFunctionType() != lifted)) fail("__remill_jump differs from the runtime's contract");
    guestCall = module.getFunction("__bunker_guest_call");
    pending = module.getFunction("__bunker_guest_transfer_pending_inline");
    auto *inlined = module.getFunction("__bunker_guest_call_inline");
    if (guestCall && (!pending || !inlined)) fail("the input was not made with --direct-calls");
    Function *callDirect = nullptr, *callLeaf = nullptr, *callSlot = nullptr, *jumpSlot = nullptr;
    if (guestCall) {
      callDirect = callForm("__bunker_guest_call_inline_lean", true);
      callLeaf = leafForm("__bunker_guest_call_inline_leaf");
      callSlot = callForm("__bunker_guest_call_inline_slot", false);
    }
    if (jump) jumpSlot = jumpForm("__bunker_guest_jump_inline", jump);
    for (auto &function : module) {
      if (!isLifted(function)) continue;
      SmallVector<CallInst *, 32> sites;
      for (auto &block : function) for (auto &instruction : block) {
        auto *call = dyn_cast<CallInst>(&instruction);
        if (!call || !call->getCalledFunction()) continue;
        if (jump && call->getCalledFunction() == jump && call->isTailCall()) {
          call->setCalledFunction(jumpSlot);
          call->setAttributes(AttributeList());
          ++jumps;
        } else if (guestCall && (call->getCalledFunction() == inlined ||
                                 (call->getCalledFunction() == guestCall && isa<ConstantPointerNull>(call->getArgOperand(5))))) {
          // The lifter always follows a call with this check.
          auto *check = dyn_cast_or_null<CallInst>(call->getNextNode());
          if (check && check->getCalledFunction() == pending) sites.push_back(call);
        }
      }
      if (sites.empty()) continue;
      auto &entry = function.getEntryBlock();
      auto *flag = IRBuilder<>(&entry, entry.begin()).CreateAlloca(i32, nullptr, "guest.pending");
      flag->setAlignment(Align(16));
      for (auto *call : sites) {
        auto *check = cast<CallInst>(call->getNextNode());
        const auto callee = registers::entryOf(call->getArgOperand(5));
        auto *form = !callee ? callSlot : program.of(callee).leaf ? callLeaf : callDirect;
        ++(!callee ? indirect : program.of(callee).leaf ? leaf : direct);
        SmallVector<Value *, 7> values(call->args());
        values.push_back(flag);
        IRBuilder<> builder(call);
        call->replaceAllUsesWith(builder.CreateCall(form, values));
        builder.SetInsertPoint(check);
        check->replaceAllUsesWith(builder.CreateLoad(i32, flag));
        check->eraseFromParent();
        call->eraseFromParent();
      }
    }
  }

 private:
  Module &module;
  LLVMContext &context;
  Type *i8, *i32, *i64;
  PointerType *ptr;
  FunctionType *lifted;
  MDNode *likely, *unlikely;
  Function *guestCall = nullptr, *pending = nullptr;

  GlobalVariable *external(const char *name, Type *type) {
    if (auto *known = module.getGlobalVariable(name)) return known;
    auto *global = new GlobalVariable(module, type, false, GlobalValue::ExternalLinkage, nullptr, name);
    global->setDSOLocal(true);
    return global;
  }
  Function *internal(const char *name, FunctionType *type) {
    if (module.getNamedValue(name)) fail(Twine("the input already defines ") + name);
    auto *function = Function::Create(type, GlobalValue::InternalLinkage, name, module);
    function->addFnAttr(Attribute::AlwaysInline);
    return function;
  }
  FunctionType *callType() {
    auto parameters = guestCall->getFunctionType()->params().vec();
    parameters.push_back(ptr);  // receives whether a transfer is pending
    return FunctionType::get(ptr, parameters, false);
  }
  LoadInst *fixed(LoadInst *load) {
    load->setVolatile(false);
    load->setMetadata(LLVMContext::MD_invariant_load, MDNode::get(context, {}));
    return load;
  }
  Value *field(IRBuilder<> &builder, Type *type, Value *base, uint64_t offset, uint64_t align = 8) {
    return builder.CreateAlignedLoad(type, builder.CreateConstInBoundsGEP1_64(i8, base, offset), MaybeAlign(align));
  }
  void setField(IRBuilder<> &builder, Value *base, uint64_t offset, Value *value, uint64_t align = 8) {
    builder.CreateAlignedStore(value, builder.CreateConstInBoundsGEP1_64(i8, base, offset), MaybeAlign(align));
  }

  // The offset of a thread-local slot is a constant once the DLL is loaded,
  // and a thread's context is fixed while one of its guest functions runs
  // (a nested run puts it back). So one read per function is enough. poll
  // leaves the poll binding's own read volatile, and so does this.
  void settleContext() {
    auto *poll = module.getGlobalVariable("__bunker_poll_tls_offset"), *exec = module.getGlobalVariable("__bunker_exec_tls_offset");
    for (auto &function : module) {
      if (function.isDeclaration() || !function.getName().starts_with("__bunker_guest_")) continue;
      for (auto &block : function) for (auto &instruction : block) {
        auto *load = dyn_cast<LoadInst>(&instruction);
        if (!load) continue;
        auto *address = load->getPointerOperand();
        if (address == poll || address == exec) fixed(load);
        else if (load->getPointerAddressSpace() && function.getName() != "__bunker_guest_poll_fast") fixed(load);
      }
    }
  }
  // The profile counts only the game's functions. Without weights the rare part
  // of poll's helpers would stand in the way of every function they end up in.
  void weighHelpers() {
    // Asking the runtime is rare. Being done at once is the rule: most threads have no requests to look at.
    auto rank = [](BasicBlock *block) {
      if (any_of(*block, [](Instruction &instruction) { return isa<CallInst>(instruction); })) return 0;
      return isa<ReturnInst>(block->getTerminator()) ? 2 : 1;
    };
    for (auto *name : {"__bunker_guest_poll_fast", "__bunker_guest_transfer_pending_inline"}) {
      auto *helper = module.getFunction(name);
      if (!helper || helper->isDeclaration()) continue;
      for (auto &block : *helper) {
        auto *branch = dyn_cast<BranchInst>(block.getTerminator());
        if (!branch || !branch->isConditional()) continue;
        const int first = rank(branch->getSuccessor(0)), second = rank(branch->getSuccessor(1));
        if (first == second) fail(helper->getName() + " has an unknown branch");
        branch->setMetadata(LLVMContext::MD_prof, first > second ? likely : unlikely);
      }
    }
  }
  // The thread's ExecutionContext. No slot, or no context in it: `slow`.
  Value *contextOf(IRBuilder<> &builder, Function *function, BasicBlock *slow) {
    auto *offset = fixed(builder.CreateAlignedLoad(i64, external("__bunker_exec_tls_offset", i64), MaybeAlign(8)));
    auto *slot = BasicBlock::Create(context, "ctx.teb", function), *bound = BasicBlock::Create(context, "ctx.bound", function);
    builder.CreateCondBr(builder.CreateICmpEQ(offset, builder.getInt64(0)), slow, slot, unlikely);
    builder.SetInsertPoint(slot);
    auto *value = fixed(builder.CreateAlignedLoad(ptr, builder.CreateIntToPtr(offset, PointerType::get(context, 256)), MaybeAlign(8)));
    builder.CreateCondBr(builder.CreateIsNull(value), slow, bound, unlikely);
    builder.SetInsertPoint(bound);
    return value;
  }
  // Goes to `slow` if the target may have a hook, a Bunker replacement for a guest function.
  void skipHooked(IRBuilder<> &builder, Function *function, Value *target, BasicBlock *slow) {
    auto *filter = external("__bunker_guest_override_filter", ArrayType::get(i64, 1024));
    auto *bit = builder.CreateAnd(builder.CreateLShr(target, 2), builder.getInt64(65535));
    auto *word = builder.CreateAlignedLoad(i64, builder.CreateInBoundsGEP(i64, filter, builder.CreateLShr(bit, 6)), MaybeAlign(8));
    auto *plain = BasicBlock::Create(context, "call.plain", function);
    builder.CreateCondBr(builder.CreateTrunc(builder.CreateLShr(word, builder.CreateAnd(bit, 63)), builder.getInt1Ty()), slow, plain, unlikely);
    builder.SetInsertPoint(plain);
  }
  // ExecutionContext::slots (byte 72) holds one word for each slot: the guest
  // address + 2 in the low half and the entry's distance from
  // __bunker_trace_anchor, plus 2^31, in the high half. Hooked functions,
  // imports and engine calls are never in it.
  Value *entryAt(IRBuilder<> &builder, Function *function, Value *running, Value *target, BasicBlock *miss) {
    auto *probe = BasicBlock::Create(context, "slot.probe", function), *hit = BasicBlock::Create(context, "slot.hit", function);
    auto *slots = field(builder, ptr, running, 72);
    builder.CreateCondBr(builder.CreateIsNull(slots), miss, probe, unlikely);
    builder.SetInsertPoint(probe);
    auto *index = builder.CreateLShr(builder.CreateMul(builder.CreateLShr(target, 2), builder.getInt64(0x9E3779B97F4A7C15ull)), 44);
    auto *slot = builder.CreateAlignedLoad(i64, builder.CreateInBoundsGEP(i64, slots, index), MaybeAlign(8));
    slot->setAtomic(AtomicOrdering::Monotonic);
    auto *address = builder.CreateAnd(slot, 0xffffffffull);
    auto *wanted = builder.CreateAdd(target, builder.getInt64(2));
    builder.CreateCondBr(builder.CreateICmpEQ(address, wanted), hit, miss, likely);
    builder.SetInsertPoint(hit);
    return builder.CreateGEP(i8, external("__bunker_trace_anchor", i8),
                             builder.CreateSub(builder.CreateLShr(slot, 32), builder.getInt64(0x80000000ull)));
  }
  // The runtime's own way, for everything a form does not handle.
  void askRuntime(BasicBlock *block, Function *form) {
    IRBuilder<> builder(block);
    SmallVector<Value *, 6> arguments;
    for (unsigned i = 0; i < 6; ++i) arguments.push_back(form->getArg(i));
    auto *result = builder.CreateCall(guestCall, arguments);
    builder.CreateStore(builder.CreateCall(pending, {form->getArg(0)}), form->getArg(6));
    builder.CreateRet(result);
  }

  // A call with its GuestCallFrame {previous, expected_pc, caller_sp, root}.
  Function *callForm(const char *name, bool known) {
    auto *form = internal(name, callType());
    auto *state = form->getArg(0), *target = form->getArg(1), *memory = form->getArg(2), *expected = form->getArg(3),
         *sp = form->getArg(4), *flag = form->getArg(6);
    auto *entry = BasicBlock::Create(context, "", form), *slow = BasicBlock::Create(context, "call.slow", form);
    IRBuilder<> builder(entry);
    auto *frame = builder.CreateAlloca(ArrayType::get(i64, 4), nullptr, "guest.frame");
    frame->setAlignment(Align(16));
    auto *running = contextOf(builder, form, slow);
    if (known) skipHooked(builder, form, target, slow);
    Value *body = known ? static_cast<Value *>(form->getArg(5)) : entryAt(builder, form, running, target, slow);
    auto *previous = field(builder, ptr, running, 0);
    setField(builder, frame, 0, previous, 16);
    setField(builder, frame, 8, expected);
    setField(builder, frame, 16, sp, 16);
    setField(builder, frame, 24, builder.getInt64(0));
    setField(builder, running, 0, frame);
    setField(builder, running, 48, builder.getInt8(1), 1);  // call_protocol_used
    auto *result = builder.CreateCall(lifted, body, {state, target, memory});
    setField(builder, running, 0, previous);
    // An ordinary return: no transfer asked for, and back at the caller's address and stack.
    auto *transfer = field(builder, i8, running, 16, 1);
    auto *terminal = builder.CreateAlignedLoad(i8, field(builder, ptr, running, 8), MaybeAlign(1));
    auto *stayed = builder.CreateICmpEQ(builder.CreateOr(transfer, terminal), builder.getInt8(0));
    auto *samePc = builder.CreateICmpEQ(field(builder, i64, state, 1056), expected);
    auto *sameSp = builder.CreateICmpEQ(field(builder, i64, state, 1040), sp);
    auto *done = BasicBlock::Create(context, "call.done", form), *finish = BasicBlock::Create(context, "call.finish", form);
    builder.CreateCondBr(builder.CreateAnd(stayed, builder.CreateAnd(samePc, sameSp)), done, finish, likely);
    builder.SetInsertPoint(done);
    builder.CreateStore(builder.getInt32(0), flag);
    builder.CreateRet(result);
    builder.SetInsertPoint(finish);
    auto finisher = module.getOrInsertFunction("__bunker_guest_call_finish", FunctionType::get(ptr, {ptr, ptr, ptr}, false));
    auto *after = builder.CreateCall(finisher, {state, result, frame});
    builder.CreateStore(builder.CreateCall(pending, {state}), flag);
    builder.CreateRet(after);
    askRuntime(slow, form);
    return form;
  }
  Function *leafForm(const char *name) {
    auto *form = internal(name, callType());
    auto *entry = BasicBlock::Create(context, "", form), *slow = BasicBlock::Create(context, "leaf.slow", form);
    IRBuilder<> builder(entry);
    skipHooked(builder, form, form->getArg(1), slow);
    auto *result = builder.CreateCall(lifted, form->getArg(5), {form->getArg(0), form->getArg(1), form->getArg(2)});
    builder.CreateStore(builder.getInt32(0), form->getArg(6));
    builder.CreateRet(result);
    askRuntime(slow, form);
    return form;
  }
  // Both ways leave this frame first: a jump table inside a loop must not deepen the stack.
  Function *jumpForm(const char *name, Function *jump) {
    auto *form = internal(name, lifted);
    auto *entry = BasicBlock::Create(context, "", form), *slow = BasicBlock::Create(context, "jump.slow", form);
    SmallVector<Value *, 3> arguments{form->getArg(0), form->getArg(1), form->getArg(2)};
    IRBuilder<> builder(entry);
    auto *body = entryAt(builder, form, contextOf(builder, form, slow), form->getArg(1), slow);
    auto leave = [&](CallInst *call) { call->setTailCall(true); builder.CreateRet(call); };
    leave(builder.CreateCall(lifted, body, arguments));
    builder.SetInsertPoint(slow);
    leave(builder.CreateCall(jump, arguments));
    return form;
  }
};

// --- The whole program ------------------------------------------------------

static uint64_t number(StringRef text, StringRef what) {
  uint64_t value;
  if (text.getAsInteger(16, value)) fail("invalid " + what + " " + text);
  return value;
}

// One line for each function, `f PC CERTAIN POSSIBLE LEAF`, and one for each
// call (c) or jump (j) to another, `c PC TARGET UNTOUCHED`, in hexadecimal.
static void report(Module &module, const Program &program, raw_ostream &out) {
  for (auto &function : module) {
    if (!isLifted(function)) continue;
    registers::dropUnusedAddresses(function);
    const bool plain = registers::stateIsPlain(function);
    const auto pc = registers::entryOf(&function);
    auto reads = [&](Liveness::Reads kind) {
      return plain ? Liveness(function, program, kind, Liveness::Scope::Own).atEntry() : registers::kAll;
    };
    out << "f " << utohexstr(pc) << ' ' << utohexstr(reads(Liveness::Reads::Certain)) << ' '
        << utohexstr(reads(Liveness::Reads::Possible)) << ' ' << (isLeaf(function) ? 1 : 0) << '\n';
    Liveness(function, program, Liveness::Reads::Certain, Liveness::Scope::Own)
        .untouchedAtCalls([&](uint64_t callee, bool jump, registers::Set untouched) {
          out << (jump ? "j " : "c ") << utohexstr(pc) << ' ' << utohexstr(callee) << ' ' << utohexstr(plain ? untouched : registers::kAll) << '\n';
        });
  }
}

// `r CALLEE READ` for each direct call after which a register is read that the callee could have changed.
static void reportReturns(Module &module, const Program &program, raw_ostream &out) {
  for (auto &function : module) {
    if (!isLifted(function)) continue;
    registers::dropUnusedAddresses(function);
    const bool plain = registers::stateIsPlain(function);
    Liveness(function, program, Liveness::Reads::Certain, Liveness::Scope::Program)
        .afterCalls([&](uint64_t callee, registers::Set live) {
          if (!plain) live = registers::kAll;
          if (live) out << "r " << utohexstr(callee) << ' ' << utohexstr(live) << '\n';
        });
  }
}

static Program solve(const std::string &folder, const std::set<uint64_t> &unread) {
  struct Edge { uint32_t from, to; registers::Set mask; bool jump; };
  std::unordered_map<uint64_t, uint32_t> index;
  std::vector<registers::Use> functions;
  std::vector<Edge> edges;
  std::vector<std::pair<uint32_t, registers::Set>> returns;
  std::vector<bool> known;
  auto at = [&](uint64_t pc) {
    auto [found, added] = index.try_emplace(pc, uint32_t(functions.size()));
    if (added) {
      registers::Use use;  // reads everything until its report is found
      use.pc = uint32_t(pc);
      functions.push_back(use);
      known.push_back(false);
    }
    return found->second;
  };
  size_t files = 0;
  for (auto &entry : std::filesystem::directory_iterator(folder)) {
    const auto extension = entry.path().extension();
    if (extension != ".report" && extension != ".returns") continue;
    std::ifstream in(entry.path());
    char kind;
    in >> std::hex;
    while (in >> kind) {
      uint64_t pc, first, second;
      if (kind == 'f') {
        unsigned leaf;
        if (!(in >> pc >> first >> second >> leaf)) fail("invalid report " + entry.path().string());
        const auto i = at(pc);
        if (known[i]) fail("two reports of " + utohexstr(pc));
        known[i] = true;
        functions[i].call = unread.count(pc) ? 0 : first;
        functions[i].jump = second;
        functions[i].leaf = leaf;
      } else if (kind == 'c' || kind == 'j') {
        if (!(in >> pc >> first >> second)) fail("invalid report " + entry.path().string());
        const auto from = at(pc);
        edges.push_back({from, at(first), second, kind == 'j'});
      } else if (kind == 'r') {
        if (!(in >> pc >> first)) fail("invalid report " + entry.path().string());
        returns.emplace_back(at(pc), first);
      } else {
        fail("invalid report " + entry.path().string());
      }
    }
    ++files;
  }
  if (!files) fail("no reports in " + folder);
  std::sort(edges.begin(), edges.end(), [](const Edge &a, const Edge &b) { return a.from < b.from; });
  std::vector<uint32_t> first(functions.size() + 1);
  for (auto &edge : edges) ++first[edge.from + 1];
  for (size_t i = 0; i < functions.size(); ++i) first[i + 1] += first[i];
  std::vector<std::vector<uint32_t>> callers(functions.size());
  for (auto &edge : edges) callers[edge.to].push_back(edge.from);
  // Adds what callees read to their callers until nothing changes.
  auto settle = [&](registers::Set registers::Use::*field) {
    std::vector<uint32_t> work(functions.size());
    std::vector<bool> queued(functions.size(), true);
    for (uint32_t i = 0; i < work.size(); ++i) work[i] = i;
    while (!work.empty()) {
      const auto i = work.back();
      work.pop_back();
      queued[i] = false;
      auto value = functions[i].*field;
      for (uint32_t e = first[i]; e < first[i + 1]; ++e) {
        const auto &callee = functions[edges[e].to];
        value |= (edges[e].jump ? callee.*field : callee.call) & edges[e].mask;
      }
      if (value == functions[i].*field) continue;
      functions[i].*field = value;
      for (auto caller : callers[i]) if (!queued[caller]) { queued[caller] = true; work.push_back(caller); }
    }
  };
  settle(&registers::Use::call);
  settle(&registers::Use::jump);
  // A register read after a return is read after every function the callee ends in, too.
  std::vector<registers::Set> after(functions.size());
  std::vector<uint32_t> work;
  for (auto &[callee, live] : returns) { after[callee] |= live; work.push_back(callee); }
  while (!work.empty()) {
    const auto i = work.back();
    work.pop_back();
    for (uint32_t e = first[i]; e < first[i + 1]; ++e)
      if (edges[e].jump && (after[i] & ~after[edges[e].to])) { after[edges[e].to] |= after[i]; work.push_back(edges[e].to); }
  }
  Program program;
  size_t missing = 0;
  for (size_t i = 0; i < functions.size(); ++i) {
    if (!known[i]) { ++missing; continue; }  // left out: a missing function reads everything
    functions[i].after = after[i];
    functions[i].jump |= after[i];
    program.functions.push_back(functions[i]);
  }
  std::sort(program.functions.begin(), program.functions.end(), [](const registers::Use &a, const registers::Use &b) { return a.pc < b.pc; });
  outs() << "Program: " << program.functions.size() << " functions, " << edges.size() << " calls, " << missing << " callees without a report\n";
  return program;
}

// --- Measured counts ---------------------------------------------------------

// The profile has `summary TOTAL HIGHEST BLOCKS FUNCTIONS`, then a line
// `cutoff MILLIONTHS LEAST BLOCKS` for each step of LLVM's profile summary,
// then `block NAME HOT N COUNT...` for each function seen running. Critical
// edges are split first, in every use of the numbering, so that a branch's
// weights are its successors' counts.
static void applyProfile(Module &module, const std::string &file) {
  std::ifstream in(file);
  std::string word, name;
  uint64_t total = 0, highest = 0;
  uint32_t blocks = 0, functions = 0;
  SummaryEntryVector steps;
  MDBuilder metadata(module.getContext());
  size_t used = 0, changed = 0;
  while (in >> word) {
    if (word == "summary") {
      in >> total >> highest >> blocks >> functions;
    } else if (word == "cutoff") {
      uint32_t cutoff;
      uint64_t least, count;
      in >> cutoff >> least >> count;
      steps.emplace_back(cutoff, least, count);
    } else if (word == "block") {
      bool hot;
      size_t size;
      if (!(in >> name >> hot >> size) || size > 1000000) fail("invalid profile " + file);
      std::vector<uint64_t> counts(size);
      for (auto &count : counts) in >> count;
      if (!in) fail("invalid profile " + file);
      auto *function = module.getFunction(name);
      if (!function || function->isDeclaration()) { ++changed; continue; }
      if (hot) function->setSection(".text$hot");
      SplitAllCriticalEdges(*function, CriticalEdgeSplittingOptions());
      if (function->size() != size) { ++changed; continue; }  // no longer the measured code: optimized without counts
      DenseMap<BasicBlock *, uint64_t> count;
      size_t next = 0;
      for (auto &block : *function) count[&block] = counts[next++];
      function->setEntryCount(Function::ProfileCount(count[&function->getEntryBlock()], Function::PCT_Real));
      for (auto &block : *function) {
        auto *end = block.getTerminator();
        const unsigned successors = end->getNumSuccessors();
        if (successors < 2) continue;
        uint64_t most = 0;
        for (unsigned i = 0; i < successors; ++i) most = std::max(most, count[end->getSuccessor(i)]);
        if (!most) continue;
        SmallVector<uint32_t, 8> weights;
        for (unsigned i = 0; i < successors; ++i) weights.push_back(uint32_t(count[end->getSuccessor(i)] / (most / UINT32_MAX + 1)));
        end->setMetadata(LLVMContext::MD_prof, metadata.createBranchWeights(weights));
      }
      ++used;
    } else {
      fail("invalid profile " + file);
    }
  }
  if (steps.empty() || !total) fail("no summary in profile " + file);
  ProfileSummary summary(ProfileSummary::PSK_Instr, steps, total, highest, highest, highest, blocks, functions);
  module.setProfileSummary(summary.getMD(module.getContext()), ProfileSummary::PSK_Instr);
  outs() << "Profile: " << used << " functions used, " << changed << " no longer fit\n";
}

// One 64-bit counter for each block, in an array named after FILE, whose lines `NAME BLOCKS` say which is whose.
static void countBlocks(Module &module, const std::string &file) {
  auto *word = Type::getInt64Ty(module.getContext());
  std::vector<BasicBlock *> blocks;
  std::ofstream layout(file);
  for (auto &function : module) {
    if (!isLifted(function)) continue;
    SplitAllCriticalEdges(function, CriticalEdgeSplittingOptions());
    for (auto &block : function) blocks.push_back(&block);
    layout << function.getName().str() << ' ' << function.size() << '\n';
  }
  layout.close();
  if (!layout) fail("cannot write " + file);
  auto name = "__blocks_" + std::filesystem::path(file).stem().string();
  std::replace(name.begin(), name.end(), '-', '_');
  auto *type = ArrayType::get(word, blocks.size());
  auto *array = new GlobalVariable(module, type, false, GlobalValue::ExternalLinkage, ConstantAggregateZero::get(type), name);
  for (size_t i = 0; i < blocks.size(); ++i) {
    IRBuilder<> builder(&*blocks[i]->getFirstInsertionPt());
    auto *slot = builder.CreateConstInBoundsGEP2_64(type, array, 0, i);
    builder.CreateStore(builder.CreateAdd(builder.CreateLoad(word, slot), builder.getInt64(1)), slot);
  }
}

// --- The object ---------------------------------------------------------------

// coff.cpp's code generation, at -O3. Tests ask for a Linux object to run it.
//
// LLVM 18's CodeGenPrepare starts a block of a function with more than 10000
// blocks over without forgetting the addresses it already placed in it, and
// can then use one before it is computed. Some functions of the Unity library
// are that big, so its limit goes up, and the verifier looks at the result.
static void compile(Module &module, const std::string &triple, const std::string &path) {
  const char *options[] = {"tune", "-cgpp-huge-func=4294967295"};
  cl::ParseCommandLineOptions(2, options);
  LLVMInitializeX86TargetInfo();
  LLVMInitializeX86Target();
  LLVMInitializeX86TargetMC();
  LLVMInitializeX86AsmPrinter();
  LLVMInitializeX86AsmParser();
  std::string error;
  auto *target = TargetRegistry::lookupTarget(triple, error);
  if (!target) fail(error);
  std::unique_ptr<TargetMachine> machine(target->createTargetMachine(triple, "x86-64", "", TargetOptions{}, Reloc::PIC_, std::nullopt,
                                                                     CodeGenOptLevel::Default));
  module.setTargetTriple(triple);
  module.setDataLayout(machine->createDataLayout());
  LoopAnalysisManager loops;
  FunctionAnalysisManager functions;
  CGSCCAnalysisManager components;
  ModuleAnalysisManager modules;
  PassBuilder passes(machine.get());
  passes.registerModuleAnalyses(modules);
  passes.registerCGSCCAnalyses(components);
  passes.registerFunctionAnalyses(functions);
  passes.registerLoopAnalyses(loops);
  passes.crossRegisterProxies(loops, functions, components, modules);
  passes.buildPerModuleDefaultPipeline(OptimizationLevel::O3).run(module, modules);
  std::error_code code;
  raw_fd_ostream output(path, code, sys::fs::OF_None);
  if (code) fail(path + ": " + code.message());
  legacy::PassManager emit;
  if (machine->addPassesToEmitFile(emit, output, nullptr, CodeGenFileType::ObjectFile, /*DisableVerify=*/false)) fail("no x86-64 object emission");
  emit.run(module);
  output.close();
  if (output.has_error()) fail("cannot write " + path);
}

int main(int argc, char **argv) {
  std::string reportFile, returnsFile, solveFile, programFile, profileFile, countFile, triple = "x86_64-w64-windows-gnu";
  std::set<uint64_t> unread;
  Program program;
  std::vector<std::string> files;
  for (int i = 1; i < argc; ++i) {
    StringRef argument(argv[i]);
    auto value = [&](StringRef name, std::string &to) { return argument.consume_front(name) && (to = argument.str(), true); };
    if (value("--report=", reportFile) || value("--returns=", returnsFile) || value("--solve=", solveFile) ||
        value("--program=", programFile) || value("--profile=", profileFile) || value("--count=", countFile) || value("--triple=", triple)) continue;
    if (argument.consume_front("--no-return=")) program.noReturn.insert(number(argument, "address"));
    else if (argument.consume_front("--unread=")) unread.insert(number(argument, "address"));
    else if (argument.starts_with("--")) fail("unknown option " + argument);
    else files.push_back(argument.str());
  }
  const bool reporting = !reportFile.empty() || !returnsFile.empty();
  if (files.size() != (reporting || !solveFile.empty() ? 1 : 2)) fail("see the top of tune.cpp for its use");
  if (!solveFile.empty()) {
    if (!solve(files[0], unread).save(solveFile)) fail("cannot write " + solveFile);
    return 0;
  }
  if (reportFile.empty() && !program.load(programFile)) fail("cannot read the program summary " + programFile);
  LLVMContext context;
  SMDiagnostic diagnostic;
  auto module = parseIRFile(files[0], diagnostic, context);
  if (!module) { diagnostic.print(argv[0], errs()); return 1; }
  if (reporting) {
    std::error_code code;
    raw_fd_ostream out(reportFile.empty() ? returnsFile : reportFile, code);
    if (code) fail(code.message());
    if (reportFile.empty()) reportReturns(*module, program, out);
    else report(*module, program, out);
    out.close();
    if (out.has_error()) fail("cannot write the report");
    return 0;
  }
  GuestCalls calls(*module);
  calls.rewrite(program);
  registers::Removed stores;
  for (auto &function : *module) {
    if (!isLifted(function)) continue;
    if (program.of(registers::entryOf(&function)).leaf) {
      if (!isLeaf(function)) fail(function.getName() + " is not a leaf: the program summary is out of date");
      dropPoll(function);
    }
    registers::dropUnusedAddresses(function);
    if (!registers::stateIsPlain(function)) continue;
    const auto result = registers::dropDeadStores(function, program);
    stores.stores += result.stores;
    stores.removed += result.removed;
  }
  registers::Separation separation(context);
  for (auto &function : *module) if (!function.isDeclaration()) separation.run(function, isLifted(function));
  if (verifyModule(*module, &errs())) return 1;
  outs() << "Calls: " << calls.direct << " direct, " << calls.leaf << " to leaves, " << calls.indirect << " indirect, "
         << calls.jumps << " jumps; State stores: " << stores.removed << " of " << stores.stores << " removed\n";
  if (!countFile.empty()) countBlocks(*module, countFile);
  else if (!profileFile.empty()) applyProfile(*module, profileFile);
  compile(*module, triple, files[1]);
  return 0;
}
