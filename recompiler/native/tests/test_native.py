"""Tests for the native builder's source preparation (no compiler, no network)."""
from pathlib import Path
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import build_tools  # noqa: E402
import prepare_lift  # noqa: E402

# The parts of Remill's bin/lift/Lift.cpp that the browser and native lifters change.
LIFT = '''#include <vector>
struct Memory {
  std::vector<uint8_t> bytes;
};
Memory ReadInputBytes() {
  if (!FLAGS_bytes_file.empty()) {
    std::ifstream input(FLAGS_bytes_file, std::ios::binary);
    read(input);
  } else {
    hex();
  }
}
std::vector<uint64_t> ReadAddresses(const std::string &path) {
  std::ifstream input(path);
}
struct SimpleTraceManager : remill::TraceManager {
  std::unordered_map<uint64_t, llvm::Function *> traces;
};
int main() {
  remill::OptimizeModule(arch, module, manager.traces, guide);
  for (auto &lifted_entry : manager.traces) {}
}
'''


class NativeLifter(unittest.TestCase):
    def prepared(self, text):
        with tempfile.TemporaryDirectory() as tmp:
            source, output = Path(tmp, 'Lift.cpp'), Path(tmp, 'NativeLift.cpp')
            source.write_text(text)
            prepare_lift.prepare(source, output)
            return output.read_text()

    def test_the_browser_lifter_with_the_browser_trace_order(self):
        text = self.prepared(LIFT)
        self.assertTrue(text.startswith('#include "trace-map.h"\n#include "browser-image.h"\n'))
        self.assertIn('BrowserImage bytes;', text)
        self.assertIn('path.ends_with(".u32")', text)
        self.assertIn('reincomp::LibcxxHashMap<llvm::Function *> traces;', text)
        self.assertNotIn('std::unordered_map<uint64_t, llvm::Function *> traces;', text)
        # Optimized and moved in the map's own order.
        self.assertNotIn('OptimizeModule(arch, module, manager.traces, guide)', text)
        self.assertIn('auto trace = manager.traces.begin();', text)
        self.assertIn('for (auto &lifted_entry : manager.traces)', text)

    def test_a_changed_lifter_stops_the_build(self):
        with self.assertRaises(ValueError):
            self.prepared(LIFT.replace('  std::unordered_map<uint64_t, llvm::Function *> traces;\n', ''))
        with self.assertRaises(ValueError):
            self.prepared(LIFT.replace('manager.traces, guide', 'manager.traces, other'))


class WindowsCompilers(unittest.TestCase):
    def test_tools_are_not_built_with_the_microsoft_abi(self):
        with tempfile.TemporaryDirectory() as tmp:
            argv, windows = sys.argv, build_tools.WINDOWS
            sys.argv = ['build_tools.py', '--llvm', tmp, '--ld', __file__, '--out', str(Path(tmp, 'out'))]
            build_tools.WINDOWS = True
            try:
                with self.assertRaises(SystemExit) as stop:
                    build_tools.main()
            finally:
                sys.argv, build_tools.WINDOWS = argv, windows
            self.assertEqual(stop.exception.code, build_tools.WINDOWS_ABI)


class Linker(unittest.TestCase):
    def test_bfd_hashes_names_in_32_bits(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp, 'hash.c')
            source.write_text('static inline unsigned long\n' + build_tools.WIDE_HASH + '\n  unsigned int len;\n')
            build_tools.patch_bfd_hash(source)
            text = source.read_text()
            self.assertIn('  unsigned int hash;\n  unsigned int len;', text)
            self.assertNotIn('unsigned long hash;', text)
            build_tools.patch_bfd_hash(source)  # a second build finds it patched
            self.assertEqual(source.read_text(), text)
            source.write_text('bfd_hash_hash (const char *string)\n')
            with self.assertRaises(SystemExit):
                build_tools.patch_bfd_hash(source)

    def test_configuration_is_the_browser_linker_s(self):
        script = (HERE.parents[1] / 'web/build-gnu-linker.sh').read_text()
        for option in build_tools.LD_CONFIGURE:
            self.assertIn(option, script)
        self.assertIn(build_tools.BINUTILS[1], script)


if __name__ == '__main__':
    unittest.main()
