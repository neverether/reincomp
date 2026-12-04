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


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
