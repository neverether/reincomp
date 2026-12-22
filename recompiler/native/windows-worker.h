// Included after the generated lifter. Each worker owns one job at a time.
// LLVM contexts stay local to the stages, even when the process is reused.
#include <llvm/IRReader/IRReader.h>
#include <llvm/Support/SourceMgr.h>

int worker_poll(int argc, char **argv);
int worker_coff(int argc, char **argv);

static int runTool(int (*tool)(int, char **), std::vector<std::string> args) {
  std::vector<char *> argv;
  for (auto &arg : args) argv.push_back(arg.data());
  argv.push_back(nullptr);
  return tool(static_cast<int>(args.size()), argv.data());
}

// Large groups can be lifted independently at existing trace boundaries.
// Rebuild the unsplit trace map and transfer functions in the same order as
// NativeLift. Poll insertion, optimization and code generation still see the
// original 128-entry module, including calls between the parts.
static int joinLifts(const std::string &dir, unsigned parts) {
  llvm::LLVMContext context;
  llvm::Module dest("lifted_code", context);
  std::vector<std::unique_ptr<llvm::Module>> modules;
  reincomp::LibcxxHashMap<llvm::Function *> traces;
  for (unsigned i = 0; i < parts; ++i) {
    const auto sub = dir + "/part" + std::to_string(i);
    llvm::SMDiagnostic diagnostic;
    auto module = llvm::parseIRFile(sub + "/lifted.bc", diagnostic, context);
    if (!module) {
      diagnostic.print("join", llvm::errs());
      return 1;
    }
    if (!i) {
      dest.setDataLayout(module->getDataLayout());
      dest.setTargetTriple(module->getTargetTriple());
    }
    for (auto pc : ReadAddresses(sub + "/entries")) {
      auto *fn = module->getFunction("sub_" + llvm::utohexstr(pc, true));
      if (!fn || fn->isDeclaration() || traces.find(pc) != traces.end()) return 1;
      traces[pc] = fn;
    }
    modules.push_back(std::move(module));
  }
  for (auto &trace : traces) remill::MoveFunctionIntoModule(trace.second, &dest);
  for (auto &module : modules) {
    if (auto *origins = module->getNamedMetadata("bunker.guest.call.lowering")) {
      auto *copy = dest.getOrInsertNamedMetadata("bunker.guest.call.lowering");
      for (auto *row : origins->operands()) copy->addOperand(row);
    }
  }
  return remill::StoreModuleToFile(&dest, dir + "/lifted.bc", true) ? 0 : 1;
}

static int compileJob(const std::vector<std::string> &fields) {
  if (fields.size() != 8) return 2;
  const auto &action = fields[0], &dir = fields[1], &level = fields[6];
  const auto lifted = dir + "/lifted.bc", instrumented = dir + "/instrumented.bc";
  if (level != "-O1" && level != "-O2" && level != "-O1-dll" && level != "-O2-dll") return 2;
  if (action == "join") {
    const unsigned parts = std::stoul(fields[7]);
    if (parts < 2 || parts > 128 || joinLifts(dir, parts)) return 1;
  } else {
    if (action != "lift" && action != "shard") return 2;
    FLAGS_arch = "aarch64";
    FLAGS_os = "linux";
    FLAGS_semantics_dir = fields[2];
    FLAGS_bytes_file = fields[3];
    FLAGS_address = std::stoull(fields[4]);
    FLAGS_entry_addresses_file = dir + "/entries";
    FLAGS_trace_heads_file = fields[5];
    FLAGS_guest_call_transfer = true;
    FLAGS_bc_out = lifted;
    const int status = LiftOnce();
    if (status || action == "lift") return status;
  }
  if (runTool(worker_poll, {"poll", "--speed", "--inline-poll=teb", "--direct-calls", lifted, instrumented})) return 1;
  return runTool(worker_coff, {"coff", level, instrumented, dir + "/shard.o", dir + "/targets.txt"});
}

int main(int argc, char **argv) {
  SetVersion();
  const bool worker = argc == 2 && std::string(argv[1]) == "--worker";
  if (!worker) google::ParseCommandLineFlags(&argc, &argv, true);
  google::InitGoogleLogging(argv[0]);
  if (!worker) return LiftOnce();
  // Tab and newline cannot occur in a Windows path. No shell parsing.
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream input(line);
    std::vector<std::string> fields;
    for (std::string part; std::getline(input, part, '\t');) fields.push_back(part);
    int status = 1;
    try {
      status = compileJob(fields);
    } catch (const std::exception &error) {
      llvm::errs() << error.what() << '\n';
    }
    llvm::outs() << "worker-result " << status << '\n';
    llvm::outs().flush();
    if (status) return status;
  }
  return 0;
}
