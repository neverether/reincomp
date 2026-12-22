import base64
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import local_compiler
import web_launch


class FirstLaunch(unittest.TestCase):
    @unittest.skipUnless(sys.platform == "linux", "requires a private process group")
    def test_launcher_disappears(self):
        with subprocess.Popen(
            [sys.executable, "-B", "-c",
             "import local_compiler; print('ready',flush=True); local_compiler.watch_launcher()"],
            cwd=Path(local_compiler.__file__).parent, start_new_session=True,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
        ) as compiler:
            self.assertEqual(compiler.stdout.readline(), b"ready\n")
            compiler.stdin.close()
            self.assertEqual(compiler.wait(timeout=3), -signal.SIGKILL)

    def test_profile_preserves_exit_without_cold_neighbours(self):
        heads = list(range(64*7))
        tiers = bytearray([6]*len(heads))
        tiers[65] = 3
        profile = dict(tiers=base64.b64encode(zlib.compress(tiers)),
                       shutdown=[191], login=[192], savedTitle=[256], savedCage=[320])
        self.assertEqual(local_compiler.startup_entries(heads, profile, [400]), {65, 191, 192, 256, 320, 400})
        with self.assertRaises(ValueError):
            local_compiler.startup_entries(heads, profile, [600])

    def test_mixed_objects_partition_every_entry_once(self):
        heads = list(range(1031))
        hot = {0, 1, 17, 511, 512, 1024, 1030} | set(range(64, 280))
        jobs = [(i//64, heads[i:i+64], "all", None) for i in range(0, len(heads), 64)]
        startup, deferred = local_compiler.partition(jobs, heads, hot)
        self.assertEqual([pc for i in startup for pc in jobs[i][1]], sorted(hot))
        self.assertTrue(all(0 < len(jobs[i][1]) <= 128 for i in startup))
        self.assertEqual([pc for i in sorted(deferred) for pc in jobs[i][1]], sorted(set(heads)-hot))
        for i in deferred:
            self.assertTrue(all(pc//512 == i//8 for pc in jobs[i][1]))
        self.assertNotIn(1, deferred)
        self.assertTrue(all(job[2] == "all" for job in jobs))

    @patch.object(local_compiler, "SAVE_MODULES", {1})
    def test_save_module_resident_without_repacking_profile(self):
        heads = list(range(1031))
        jobs = [(i//64, heads[i:i+64], "all", None) for i in range(0, len(heads), 64)]
        hot = {1, 512, 1024}
        startup, deferred = local_compiler.partition(jobs, heads, hot)
        self.assertEqual(jobs[startup[0]][1], [1, 512, 1024])
        self.assertEqual(hot, {1, 1024} | set(range(512, 1024)))
        self.assertEqual(sorted(pc for i in startup for pc in jobs[i][1]), sorted(hot))
        self.assertEqual(deferred, set(range(8)) | {16})

    def test_global_schedule_covers_linux_and_shutdown(self):
        linux = Path(local_compiler.__file__).parent
        repo = linux.parents[1]
        profile = json.loads((repo/"recompiler/native/profile-global.json").read_bytes())
        heads = [int(s, 16) for s in (repo/"game/heads-il2cpp.txt").read_bytes().split()]
        extra = [int(s, 16) for s in json.loads((linux/"linux-startup.json").read_bytes())]
        self.assertEqual(extra, sorted(set(extra)))
        hot = local_compiler.startup_entries(heads, profile, extra)
        for key in ("shutdown", "login", "savedTitle", "savedCage"):
            self.assertTrue(hot.issuperset(profile[key]))
        self.assertTrue(hot.issuperset(extra))
        self.assertFalse(set(local_compiler.CUTS).intersection(heads))
        start = heads.index(0x826abb34)
        self.assertTrue(all(heads[start] < pc < heads[start+1] for pc in local_compiler.CUTS))
        hot.update(local_compiler.CUTS)
        heads = sorted([*heads, *local_compiler.CUTS])
        batches = list(local_compiler.startup_batches(heads, hot))
        self.assertEqual([pc for batch in batches for pc in batch], sorted(hot))
        for pc in local_compiler.CUTS:
            self.assertIn([pc], batches)
        jobs = [(i//64, heads[i:i+64], "all", None) for i in range(0, len(heads), 64)]
        startup, deferred = local_compiler.partition(jobs, heads, hot)
        for module in local_compiler.SAVE_MODULES:
            block = heads[module*512:(module+1)*512]
            self.assertEqual(len(block), 512)
            self.assertTrue(hot.issuperset(block))
        self.assertEqual(sorted(pc for i in startup for pc in jobs[i][1]), sorted(hot))
        self.assertEqual([pc for i in sorted(deferred) for pc in jobs[i][1]],
                         [pc for pc in heads if pc not in hot])
        self.assertLess(len(hot), len(heads)//10)

    def test_explicit_choice(self):
        for choice in ("all", "background"):
            with patch.dict(os.environ, REINCOMP_COMPILE=choice):
                self.assertEqual(web_launch.compilation_mode(), choice)
        with patch.dict(os.environ, REINCOMP_COMPILE="other"), self.assertRaises(ValueError):
            web_launch.compilation_mode()

    @patch.dict(os.environ, {"DISPLAY": ":1", "REINCOMP_COMPILE": ""})
    def test_native_choice_and_cancel(self):
        with patch.object(web_launch, "launch_dialog") as open_dialog:
            for code, choice in [(10, "background"), (11, "all")]:
                open_dialog.return_value.wait.return_value = code
                self.assertEqual(web_launch.compilation_mode(), choice)
                open_dialog.assert_called_with("choice")
            open_dialog.return_value.wait.return_value = 2
            with self.assertRaisesRegex(ValueError, "cancelled"):
                web_launch.compilation_mode()

    def test_job_progress_and_link(self):
        parse = web_launch.compiler_progress
        self.assertEqual(parse(b"2.3s Compiling game code 400/800\n"),
                         (52, "Compiling game code 400/800"))
        self.assertEqual(parse(b"Compiling game code 8383/8383")[0], 94)
        self.assertEqual(parse(b"Linking Linux game code...")[0], 95)
        for line in [b"Compiling game code 1/0", b"Compiling game code 3/2", b"unrelated"]:
            self.assertIsNone(parse(line))

    def test_progress_is_optional_and_closes_on_error(self):
        with patch.object(web_launch, "launch_dialog") as start:
            with web_launch.setup_progress(False) as report:
                report(10, "Compiling game code")
            start.assert_not_called()
            ui = start.return_value
            ui.poll.return_value = None
            with self.assertRaisesRegex(RuntimeError, "test failure"):
                with web_launch.setup_progress(True) as report:
                    report(25, "Compiling game code")
                    ui.stdin.write.assert_called_with(b"25 Compiling game code\n")
                    ui.stdin.write.side_effect = BrokenPipeError
                    report(26, "Compiling game code")
                    raise RuntimeError("test failure")
            ui.stdin.close.assert_called_once()
            ui.wait.assert_called_once()

    def test_prepared_runtime_never_prompts_or_compiles(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            state = root/".reincomp"
            state.mkdir()
            runtime = root/"runtime"
            runtime.mkdir()
            (root/"global-metadata.dat").touch()
            for name in ("GameAssembly.so", "Reincarnation.x86_64", "UnityPlayer.so"):
                (runtime/name).write_bytes(b"prebuilt")

            def stage(apk, work, metadata, **kwargs):
                (work/"data").mkdir()

            with patch.object(web_launch, "RUNTIME", runtime), \
                    patch.dict(sys.modules, package_assets=SimpleNamespace(stage=stage)), \
                    patch.object(web_launch, "compilation_mode") as prompt, \
                    patch.object(web_launch.subprocess, "Popen") as start:
                player = web_launch.prepare_player(root, state)
                self.assertTrue((player/"GameAssembly.so").samefile(runtime/"GameAssembly.so"))
                self.assertEqual(web_launch.prepare_player(root, state), player)
                prompt.assert_not_called()
                start.assert_not_called()

    def test_ambiguous_or_missing_kit_fails_closed(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            with patch.object(web_launch, "RUNTIME", root):
                with self.assertRaises(ValueError):
                    web_launch.prepare_player(root, root/".reincomp")
                (root/"compiler").mkdir()
                (root/"compiler/plan.json").touch()
                (root/"GameAssembly.so").touch()
                with self.assertRaises(ValueError):
                    web_launch.prepare_player(root, root/".reincomp")

    def test_resume_prioritizes_requests_skips_done_and_marks_completion(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root/"generation").write_text("test")
            (root/"1.so").touch()
            (root/"need-2").touch()
            def build(i):
                (root/f"shard-{i:05d}.done").touch()
            with patch.object(local_compiler, "link_module") as link:
                local_compiler.resume(root, root, [], {0, 1, 8, 16}, build, 2, "test", [])
                self.assertEqual([call.args[0] for call in link.call_args_list], [2, 0])
            self.assertEqual((root/"complete").read_text(), "test")
            self.assertFalse((root/"need-2").exists())

    @patch.object(local_compiler, "SAVE_PREFETCH", (4, 3))
    def test_save_prefetch_precedes_speculation_but_yields_to_requests(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root/"generation").write_text("test")
            (root/"need-2").touch()
            batches = []
            def run_batch(fn, indices):
                indices = list(indices)
                batches.append(indices)
                return map(fn, indices)
            def build(i):
                (root/f"shard-{i:05d}.done").touch()
            with patch.object(local_compiler, "link_module") as link, \
                    patch.object(local_compiler, "ThreadPoolExecutor") as pool:
                pool.return_value.__enter__.return_value.map.side_effect = run_batch
                local_compiler.resume(root, root, [], {0, 1, 16, 17, 24, 25, 32, 33},
                                      build, 2, "test", [])
                self.assertEqual([call.args[0] for call in link.call_args_list], [2, 4, 3, 0])
                # The final map per module rechecks the cached objects before linking.
                self.assertEqual(batches, [[16, 17]]*2 + [[32, 33]]*2 +
                                 [[24, 25]]*2 + [[0], [1], [0, 1]])


if __name__ == "__main__":
    unittest.main()
