"""Prepare the native lifter's main file from the browser tool's.

The browser lifter (prepare_web_io.py) reads the game image a page at a time
and binary trace heads. The native lifter is that same file with one change:
the lifted traces are kept in trace-map.h's map, which lists them in the
browser tool's order, so both emit the same module.
"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'web'))
from prepare_web_io import prepare as prepare_web_io, replace_once

OPTIMIZE = '  remill::OptimizeModule(arch, module, manager.traces, guide);'
ORDERED_OPTIMIZE = '''  {
    auto trace = manager.traces.begin();
    remill::OptimizeModule(arch.get(), module.get(), std::function<llvm::Function *(void)>(
        [&]() -> llvm::Function * { return trace == manager.traces.end() ? nullptr : (trace++)->second; }), guide);
  }'''


def native_source(browser_source):
    text = replace_once(browser_source, '  std::unordered_map<uint64_t, llvm::Function *> traces;',
                        '  reincomp::LibcxxHashMap<llvm::Function *> traces;')
    text = replace_once(text, OPTIMIZE, ORDERED_OPTIMIZE)
    return '#include "trace-map.h"\n' + text


def prepare(source, output):
    prepare_web_io(source, output)
    output.write_text(native_source(output.read_text()))


def prepare_worker(output):
    """Keep CLI initialization outside the Windows worker's per-job LLVM context."""
    text = replace_once(output.read_text(), '''int main(int argc, char *argv[]) {
  SetVersion();
  google::ParseCommandLineFlags(&argc, &argv, true);
  google::InitGoogleLogging(argv[0]);''', 'static int LiftOnce() {')
    # Each worker sees the same sorted .u32 file for a whole library round.
    # Avoid rebuilding a half-million-element hash set for each 128 entries.
    text = replace_once(text, 'std::unordered_set<uint64_t> trace_heads;',
                        'const std::vector<uint64_t> &trace_heads;')
    text = replace_once(text, 'trace_heads(known_heads.begin(), known_heads.end())', 'trace_heads(known_heads)')
    text = replace_once(text, 'trace_heads.count(addr)',
                        'std::binary_search(trace_heads.begin(), trace_heads.end(), addr)')
    text = replace_once(text, '  std::vector<uint64_t> trace_heads;',
                        '  static std::vector<uint64_t> trace_heads;\n  static std::string previous_heads;')
    text = replace_once(text, 'try { trace_heads = ReadAddresses(FLAGS_trace_heads_file); }',
                        '''try {
      if (previous_heads != FLAGS_trace_heads_file) {
        trace_heads = ReadAddresses(FLAGS_trace_heads_file);
        if (!std::is_sorted(trace_heads.begin(), trace_heads.end()))
          std::sort(trace_heads.begin(), trace_heads.end());
        previous_heads = FLAGS_trace_heads_file;
      }
    }''')
    output.write_text(text + '\n#include "windows-worker.h"\n')


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
