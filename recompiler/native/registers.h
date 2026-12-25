// Which registers of the lifted CPU State are still read, and by whom.
//
// Lifted code keeps every ARM64 register in the State, because a callee or a
// caller could read it. The procedure call standard (AAPCS64) names registers
// that neither may: x9-x15, v16-v31 and the flags do not survive a call or a
// return, and the argument registers x2-x7 and v4-v7 do not survive a return.
// A store to one of them that no path reads again can go.
//
// Compilers bend that rule for functions they know: outlined code, register
// saves of variadic functions, a jump into the middle of a function. So the
// rule alone is not trusted. A report over the whole program (tune.cpp's
// --report, --solve and --returns) says for each function what it and its
// callees read at entry, and what its callers read after it returns. Those
// registers stay. A function missing from the report reads everything.
#pragma once
#include <llvm/ADT/PostOrderIterator.h>
#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/CFG.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/MDBuilder.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Utils/Local.h>
#include <algorithm>
#include <bitset>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace registers {

// The State's layout, fixed by static_asserts in runtime/runtime.cpp.
constexpr unsigned kStateBytes = 1200, kX0 = 544, kV0 = 16, kFlags = 0x471;
using Bytes = std::bitset<kStateBytes>;

// The registers this can drop, one bit each: 0-13 are x2-x15, 14-17 v4-v7,
// 18-33 v16-v31 and 34-37 the flags n, z, c and v. All others always count
// as read: x0, x1 and v0-v3 carry results, x16-x18 belong to the linker and
// the platform, and x19-x30, v8-v15 and sp survive a call.
using Set = uint64_t;
constexpr unsigned kCount = 38;
constexpr Set kAll = (Set(1) << kCount) - 1;
constexpr Set kArguments = Set(0x7f) | Set(15) << 14;  // x2-x8 and v4-v7, read by any callee
constexpr Set kResult = Set(1) << 6;                   // x8, which can still hold a result's address

struct Slot { unsigned offset, size; };
constexpr Slot slotOf(unsigned bit) {
  if (bit < 14) return {kX0 + 16 * (bit + 2), 8};
  if (bit < 18) return {kV0 + 16 * (bit - 14 + 4), 16};
  if (bit < 34) return {kV0 + 16 * (bit - 18 + 16), 16};
  return {kFlags + 2 * (bit - 34), 1};
}

inline Bytes bytesOf(Set set) {
  Bytes bytes;
  for (unsigned bit = 0; bit < kCount; ++bit)
    if (set >> bit & 1) for (unsigned i = 0, at = slotOf(bit).offset; i < slotOf(bit).size; ++i) bytes.set(at + i);
  return bytes;
}

inline Set setOf(const Bytes &bytes) {
  Set set = 0;
  for (unsigned bit = 0; bit < kCount; ++bit)
    for (unsigned i = 0, at = slotOf(bit).offset; i < slotOf(bit).size; ++i)
      if (bytes[at + i]) { set |= Set(1) << bit; break; }
  return set;
}

// What the whole program does with one function's registers.
struct Use {
  uint32_t pc = 0;
  uint32_t leaf = 0;   // has no loop, calls nothing and cannot wait, trap or leave early
  Set call = kAll;     // read when it is called
  Set jump = kAll;     // read when another function continues in it, its callers' reads included
  Set after = kAll;    // read by a caller after it returned
};
static_assert(sizeof(Use) == 32);

struct Program {
  std::vector<Use> functions;  // by pc
  std::set<uint64_t> noReturn;

  bool load(const std::string &file) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) return false;
    const std::streamoff size = in.tellg();
    if (size <= 0 || size % sizeof(Use)) return false;
    functions.resize(size / sizeof(Use));
    in.seekg(0);
    in.read(reinterpret_cast<char *>(functions.data()), size);
    return bool(in) && std::is_sorted(functions.begin(), functions.end(), [](const Use &a, const Use &b) { return a.pc < b.pc; });
  }
  bool save(const std::string &file) const {
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char *>(functions.data()), std::streamsize(functions.size() * sizeof(Use)));
    out.close();
    return bool(out);
  }
  Use of(uint64_t pc) const {
    auto found = std::lower_bound(functions.begin(), functions.end(), pc, [](const Use &use, uint64_t value) { return use.pc < value; });
    return found != functions.end() && found->pc == pc ? *found : Use{};
  }
};

// The guest address a lifted function's name gives: sub_ADDRESS, or
// sub_ADDRESS_spring for one that player-methods.mjs compiles separately.
inline uint64_t entryOf(const llvm::Value *value) {
  auto *function = llvm::dyn_cast<llvm::Function>(value);
  auto name = function ? function->getName() : llvm::StringRef();
  uint64_t pc;
  return name.consume_front("sub_") && !name.split('_').first.getAsInteger(16, pc) ? pc : 0;
}

// What an address points into. Lifted code reaches guest memory only through
// integers, and the State only through its first argument.
enum class Memory { Private, State, Guest, Unknown };

inline Memory memoryOf(const llvm::Function &function, llvm::Value *address, int64_t &offset) {
  const auto &layout = function.getParent()->getDataLayout();
  llvm::APInt constant(64, 0);
  auto *base = address->stripAndAccumulateConstantOffsets(layout, constant, true);
  offset = constant.getSExtValue();
  if (base == function.getArg(0)) return Memory::State;
  // A variable index into a private slot stays in that slot.
  auto *object = llvm::getUnderlyingObject(base);
  if (llvm::isa<llvm::AllocaInst>(object) || llvm::isa<llvm::GlobalVariable>(object)) return Memory::Private;
  return llvm::isa<llvm::IntToPtrInst>(object) ? Memory::Guest : Memory::Unknown;
}

// False if the State's address turns into a number that is used, or is stored
// and read back: accesses through it could not be followed.
inline bool stateIsPlain(llvm::Function &function) {
  llvm::SmallVector<llvm::Value *, 64> work{function.getArg(0)};
  llvm::SmallPtrSet<llvm::Value *, 32> seen;
  while (!work.empty()) {
    auto *value = work.pop_back_val();
    if (!seen.insert(value).second) continue;
    for (auto *user : value->users()) {
      if (llvm::isa<llvm::GetElementPtrInst, llvm::BitCastInst, llvm::PHINode, llvm::SelectInst>(user)) {
        work.push_back(user);
      } else if (llvm::isa<llvm::PtrToIntInst>(user)) {
        if (!user->use_empty()) return false;
      } else if (auto *store = llvm::dyn_cast<llvm::StoreInst>(user); store && store->getValueOperand() == value) {
        auto *slot = llvm::dyn_cast<llvm::AllocaInst>(store->getPointerOperand());
        if (!slot) return false;
        for (auto *other : slot->users()) {
          const bool harmless = llvm::isa<llvm::StoreInst>(other) ||
              (llvm::isa<llvm::LoadInst, llvm::PtrToIntInst>(other) && other->use_empty());
          if (!harmless) return false;
        }
      }
    }
  }
  return true;
}

// Backward liveness of the State's bytes in one lifted function.
class Liveness {
 public:
  // Possible: everything that could be read counts. This decides what goes.
  // Certain: only reads that are there count. This finds the exceptions to
  // the calling convention; counting possible reads would name them all.
  enum class Reads { Possible, Certain };
  // Own: what this function reads itself, for the solver to add its callees.
  enum class Scope { Own, Program };

  Liveness(llvm::Function &function, const Program &program, Reads reads, Scope scope)
      : function(function), program(program), possible(reads == Reads::Possible), own(scope == Scope::Own), self(entryOf(&function)) {}

  // The registers read at entry before they are written.
  Set atEntry() { solve(); return setOf(in[&function.getEntryBlock()]); }

  // Calls visit(call, callee, live) for each direct call, with what is read after it.
  template <class Visit> void afterCalls(Visit visit) {
    solve();
    for (auto &block : function) {
      auto live = atEnd(block);
      for (auto &instruction : llvm::reverse(block)) {
        uint64_t callee;
        if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction); call && transferOf(*call, callee) == Transfer::Call)
          visit(callee, setOf(live));
        step(instruction, live);
      }
    }
  }

  // Stores to registers that nothing reads again.
  size_t stores = 0;
  llvm::SmallVector<llvm::StoreInst *, 64> deadStores() {
    solve();
    stores = 0;
    llvm::SmallVector<llvm::StoreInst *, 64> dead;
    for (auto &block : function) {
      auto live = atEnd(block);
      for (auto &instruction : llvm::reverse(block)) {
        int64_t offset;
        if (auto *store = llvm::dyn_cast<llvm::StoreInst>(&instruction);
            store && memoryOf(function, store->getPointerOperand(), offset) == Memory::State) {
          ++stores;
          if (store->isSimple() && !any(live, offset, sizeOf(store->getValueOperand()))) dead.push_back(store);
        }
        step(instruction, live);
      }
    }
    return dead;
  }

  // Calls visit(callee, jump, untouched) for each direct call and jump to
  // another function, with the registers not written since entry on some path.
  template <class Visit> void untouchedAtCalls(Visit visit) {
    std::map<llvm::BasicBlock *, Bytes> start;
    start[&function.getEntryBlock()].set();
    auto write = [&](llvm::Instruction &instruction, Bytes &bytes) {
      int64_t offset;
      if (auto *store = llvm::dyn_cast<llvm::StoreInst>(&instruction);
          store && memoryOf(function, store->getPointerOperand(), offset) == Memory::State)
        mark(bytes, offset, sizeOf(store->getValueOperand()), false);
    };
    llvm::ReversePostOrderTraversal<llvm::Function *> order(&function);
    for (bool changed = true; changed;) {
      changed = false;
      for (auto *block : order) {
        Bytes bytes = start[block];
        for (auto &instruction : *block) write(instruction, bytes);
        for (auto *next : llvm::successors(block)) {
          const Bytes joined = start[next] | bytes;
          if (joined != start[next]) { start[next] = joined; changed = true; }
        }
      }
    }
    for (auto *block : order) {
      Bytes bytes = start[block];
      for (auto &instruction : *block) {
        uint64_t callee;
        if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction)) {
          const auto transfer = transferOf(*call, callee);
          if (transfer == Transfer::Call || transfer == Transfer::Jump) visit(callee, transfer == Transfer::Jump, setOf(bytes));
        }
        write(instruction, bytes);
      }
    }
  }

 private:
  // How a call instruction can hand the State on.
  enum class Transfer { None, Poll, Return, Call, Jump, IndirectCall, IndirectJump, Emulated, Unknown };

  llvm::Function &function;
  const Program &program;
  const bool possible, own;
  const uint64_t self;
  std::map<llvm::BasicBlock *, Bytes> in;
  bool solved = false;
  const Bytes others = ~bytesOf(kAll);  // never dropped

  uint64_t sizeOf(llvm::Value *value) const { return function.getParent()->getDataLayout().getTypeStoreSize(value->getType()); }
  static void mark(Bytes &bytes, int64_t offset, uint64_t size, bool on) {
    for (int64_t i = offset; i < offset + int64_t(size); ++i) if (i >= 0 && i < int64_t(kStateBytes)) bytes.set(i, on);
  }
  static bool any(const Bytes &bytes, int64_t offset, uint64_t size) {
    for (int64_t i = offset; i < offset + int64_t(size); ++i) if (i < 0 || i >= int64_t(kStateBytes) || bytes[i]) return true;
    return false;
  }

  bool takesState(llvm::CallBase &call, unsigned from = 0) const {
    for (unsigned i = from; i < call.arg_size(); ++i) {
      auto *argument = call.getArgOperand(i);
      if (!argument->getType()->isPointerTy()) continue;
      int64_t offset;
      const auto memory = memoryOf(function, argument, offset);
      if (memory == Memory::State || (memory == Memory::Unknown && llvm::getUnderlyingObject(argument) == function.getArg(0))) return true;
    }
    return false;
  }

  Transfer transferOf(llvm::CallBase &call, uint64_t &callee) const {
    callee = 0;
    auto *target = call.getCalledFunction();
    if (!target) return llvm::isa<llvm::InlineAsm>(call.getCalledOperand()) && !takesState(call) ? Transfer::None : Transfer::Unknown;
    const auto name = target->getName();
    if (name == "__bunker_guest_poll_slow") return Transfer::Poll;
    if (name == "__remill_function_return") return Transfer::Return;
    if (name == "__remill_jump" || name == "__bunker_guest_jump_inline") return Transfer::IndirectJump;
    if (name.starts_with("__bunker_guest_transfer_pending")) return Transfer::None;
    if (name == "__bunker_guest_call" || name.starts_with("__bunker_guest_call_inline")) {
      callee = entryOf(call.getArgOperand(5));
      return callee ? Transfer::Call : Transfer::IndirectCall;
    }
    if (name.starts_with("sub_")) { callee = entryOf(target); return Transfer::Jump; }
    // Exclusive loads and stores take the State to know whose they are. They touch no register in it.
    if (name.starts_with("__remill_aarch64_") && name.contains("_exclusive") && call.getArgOperand(0) == function.getArg(0)) {
      bool further = false;
      for (unsigned i = 1; i < call.arg_size(); ++i) {
        int64_t offset;
        if (call.getArgOperand(i)->getType()->isPointerTy() && memoryOf(function, call.getArgOperand(i), offset) != Memory::Private) further = true;
      }
      if (!further) return Transfer::None;
    }
    if (!takesState(call)) return Transfer::None;
    return name == "__remill_error" || name == "__remill_sync_hyper_call" ? Transfer::Emulated : Transfer::Unknown;
  }

  Set readAtCall(uint64_t callee) const { return (possible ? kArguments : 0) | (own ? 0 : program.of(callee).call); }
  Set readAtJump(uint64_t callee) const {
    const auto use = own ? Use{0, 0, 0, 0, 0} : program.of(callee);
    return possible ? kArguments | use.jump : use.call;
  }
  Set readAtReturn() const { return possible ? kResult | (own ? 0 : program.of(self).after) : 0; }

  // `live` is what is read after the instruction; becomes what is read before it.
  void step(llvm::Instruction &instruction, Bytes &live) const {
    int64_t offset;
    if (auto *load = llvm::dyn_cast<llvm::LoadInst>(&instruction)) {
      const auto memory = memoryOf(function, load->getPointerOperand(), offset);
      if (memory == Memory::State) mark(live, offset, sizeOf(load), true);
      else if (memory == Memory::Unknown) live.set();
    } else if (auto *store = llvm::dyn_cast<llvm::StoreInst>(&instruction)) {
      if (memoryOf(function, store->getPointerOperand(), offset) == Memory::State)
        mark(live, offset, sizeOf(store->getValueOperand()), false);
    } else if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction)) {
      uint64_t callee;
      switch (transferOf(*call, callee)) {
        case Transfer::None: case Transfer::Return: break;
        // The collector may look for references here. What is not read later holds none that matters.
        case Transfer::Poll: live |= others; break;
        case Transfer::Call:
          // The program's null-reference throw never comes back: the code after it reads nothing.
          if (!possible && program.noReturn.count(callee)) live = others;
          else live |= others | bytesOf(readAtCall(callee));
          break;
        case Transfer::IndirectCall: live |= others | bytesOf(possible ? kArguments : 0); break;
        case Transfer::Jump: live = others | bytesOf(readAtJump(callee)); break;
        case Transfer::IndirectJump: live = others | bytesOf(possible ? kAll : 0); break;
        // A trap, or an instruction the runtime carries out with the whole State. That is this
        // function's business: its callers' registers mean nothing there.
        case Transfer::Emulated: live = others | bytesOf(possible ? kAll : 0); break;
        case Transfer::Unknown: live.set(); break;
      }
    } else if (auto *end = llvm::dyn_cast<llvm::ReturnInst>(&instruction)) {
      auto *call = end->getNumOperands() ? llvm::dyn_cast<llvm::CallInst>(end->getOperand(0)) : nullptr;
      uint64_t callee;
      if (call && transferOf(*call, callee) == Transfer::Return) live = others | bytesOf(readAtReturn());
      // Leaving early, for an exception or a longjmp: the place it goes to reads no scratch register.
      else live = others | bytesOf(possible && !own ? kAll : 0);
    } else if (llvm::isa<llvm::UnreachableInst>(instruction) || (instruction.mayReadFromMemory() && instruction.getNumOperands())) {
      live.set();
    }
  }

  Bytes atEnd(llvm::BasicBlock &block) {
    Bytes live;
    for (auto *next : llvm::successors(&block)) live |= in[next];
    return live;
  }

  void solve() {
    if (solved) return;
    std::vector<llvm::BasicBlock *> order;
    for (auto *block : llvm::post_order(&function)) order.push_back(block);
    for (bool changed = true; changed;) {
      changed = false;
      for (auto *block : order) {
        auto live = atEnd(*block);
        for (auto &instruction : llvm::reverse(*block)) step(instruction, live);
        if (live != in[block]) { in[block] = live; changed = true; }
      }
    }
    solved = true;
  }
};

// Removes the stores nobody reads, then those that only fed them.
struct Removed { size_t stores = 0, removed = 0; };
inline Removed dropDeadStores(llvm::Function &function, const Program &program) {
  Removed result;
  for (int round = 0; round < 2; ++round) {
    Liveness liveness(function, program, Liveness::Reads::Possible, Liveness::Scope::Program);
    const auto dead = liveness.deadStores();
    if (!round) result.stores = liveness.stores;
    if (dead.empty()) break;
    result.removed += dead.size();
    for (auto *store : dead) {
      auto *value = llvm::dyn_cast<llvm::Instruction>(store->getValueOperand());
      store->eraseFromParent();
      if (value) llvm::RecursivelyDeleteTriviallyDeadInstructions(value);
    }
  }
  return result;
}

// Address arithmetic left over from inlined semantics, which would count as a use of the State's address.
inline void dropUnusedAddresses(llvm::Function &function) {
  for (auto &block : function)
    for (auto at = block.begin(); at != block.end();)
      if (auto &instruction = *at++; llvm::isa<llvm::PtrToIntInst>(instruction) && instruction.use_empty()) instruction.eraseFromParent();
}

// Tells LLVM that the State and guest memory never overlap. Without it every
// store to one ends what is known about the other. Volatile accesses keep
// their order.
class Separation {
 public:
  explicit Separation(llvm::LLVMContext &context) {
    llvm::MDBuilder builder(context);
    auto *root = builder.createTBAARoot("reincomp access");
    auto tag = [&](const char *name) {
      auto *type = builder.createTBAAScalarTypeNode(name, root);
      return builder.createTBAAStructTagNode(type, type, 0);
    };
    state = tag("State");
    guest = tag("guest");
  }
  void run(llvm::Function &function, bool lifted) {
    const bool plain = !lifted || stateIsPlain(function);
    for (auto &block : function) for (auto &instruction : block) {
      auto *address = const_cast<llvm::Value *>(llvm::getLoadStorePointerOperand(&instruction));
      if (!address) continue;
      int64_t offset;
      const auto memory = address->getType()->getPointerAddressSpace() || !function.arg_size()
          ? Memory::Private : memoryOf(function, address, offset);
      instruction.setMetadata(llvm::LLVMContext::MD_tbaa,
          memory == Memory::State && lifted && plain ? state : memory == Memory::Guest ? guest : nullptr);
    }
  }

 private:
  llvm::MDNode *state, *guest;
};

}  // namespace registers
