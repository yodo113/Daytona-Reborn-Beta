"""Regression checks for selecting a consistent Visual Studio toolchain."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

# setup.py imports its neighbour setup_progress.py
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
SPEC = importlib.util.spec_from_file_location("setup", Path(__file__).resolve().parents[1] / "scripts/setup.py")
SETUP = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(SETUP)


class PinnedDependencyTests(unittest.TestCase):
    def test_windows_sdl_crlf_patch_on_lf_checkout(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(SETUP, "ROOT", tmp), \
             patch.object(SETUP, "EXTERN", tmp), patch.object(SETUP, "WINDOWS", True):
            dest = Path(tmp, "sdl3")
            dest.mkdir()
            # Model the LF checkout (core.autocrlf=false) even on a PC with core.autocrlf=true.
            subprocess.run(["git", "init", "-q", str(dest)], check=True)
            subprocess.run(["git", "-C", str(dest), "config", "--local", "core.autocrlf", "false"], check=True)
            source = dest / "file.c"
            source.write_bytes(b"old\n")
            patches = Path(tmp, "patches", "sdl3")
            patches.mkdir(parents=True)
            data = b"--- a/file.c\r\n+++ b/file.c\r\n@@ -1 +1 @@\r\n-old\r\n+new\r\n"
            (patches / "test.patch").write_bytes(data)
            with patch("builtins.print") as warning:
                SETUP.apply_patches("sdl3", "sdl3")
                self.assertEqual(source.read_bytes(), b"new\n")
                SETUP.apply_patches("sdl3", "sdl3")
                warning.assert_not_called()
                source.write_bytes(b"unrelated\n")
                SETUP.apply_patches("sdl3", "sdl3")
                warning.assert_called_once()
                self.assertEqual(source.read_bytes(), b"unrelated\n")
                self.assertEqual((patches / "test.patch").read_bytes(), data)

    def test_shallow_retry_and_cached_restart(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(SETUP, "EXTERN", tmp):
            origin = Path(tmp) / "upstream"
            subprocess.run(["git", "init", "-q", str(origin)], check=True)
            git = ["git", "-C", str(origin)]
            for name in ("one", "two"):
                subprocess.run(git + ["-c", "user.name=test", "-c", "user.email=test@example.invalid",
                                      "commit", "-q", "--allow-empty", "-m", name], check=True)
            pin = subprocess.check_output(git + ["rev-parse", "HEAD"], text=True).strip()
            real_run = SETUP.run
            attempts = []

            def interrupt_once(cmd, **kwargs):
                if "fetch" in cmd:
                    attempts.append(cmd)
                    if len(attempts) == 1:
                        return subprocess.CompletedProcess(cmd, 128)
                return real_run(cmd, **kwargs)

            with patch.object(SETUP, "run", side_effect=interrupt_once), patch.object(SETUP.time, "sleep"):
                SETUP.fetch(origin.as_uri(), pin, "local")
                SETUP.fetch("unused-if-already-cached", pin, "local")
            self.assertEqual(len(attempts), 2)
            local = ["git", "-C", str(Path(tmp) / "local")]
            self.assertEqual(subprocess.check_output(local + ["rev-parse", "HEAD"], text=True).strip(), pin)
            self.assertEqual(subprocess.check_output(local + ["rev-list", "--count", "HEAD"], text=True).strip(), "1")

    def test_three_failures_report_download_error_without_checkout(self):
        with tempfile.TemporaryDirectory() as tmp, patch.object(SETUP, "EXTERN", tmp), \
             patch.object(SETUP, "WINDOWS", True), patch.object(SETUP.time, "sleep"), \
             patch.object(SETUP, "run") as run:
            run.return_value.returncode = 128
            with self.assertRaises(SystemExit) as err:
                SETUP.fetch("unreachable", "a" * 40, "local")
            self.assertEqual(11, err.exception.code)
            commands = [args.args[0] for args in run.call_args_list]
            self.assertEqual(3, sum("fetch" in cmd for cmd in commands))
            self.assertFalse(any("checkout" in cmd for cmd in commands))


class VisualStudioSelectionTests(unittest.TestCase):
    def test_clang_selection_replaces_mismatched_cache_and_preserves_outputs(self):
        instance = "C:/Program Files/VS/2022/BuildTools"
        generator = "Visual Studio 17 2022"
        for old_generator, old_instance in (
            ("Visual Studio 18 2026", "C:/Program Files/VS/18/BuildTools"),
            (generator, "C:/Program Files/VS/2022/Other"),
            (generator, instance),
        ):
            with self.subTest(old_generator=old_generator, old_instance=old_instance), tempfile.TemporaryDirectory() as temp:
                build = Path(temp)
                cache = build / "CMakeCache.txt"
                cache.write_text(f"CMAKE_GENERATOR:INTERNAL={old_generator}\n"
                                 f"CMAKE_GENERATOR_INSTANCE:INTERNAL={old_instance}\n"
                                 "CMAKE_GENERATOR_TOOLSET:INTERNAL=ClangCL\n")
                (build / "CMakeFiles").mkdir()
                (build / "gen").mkdir()
                generated = build / "gen/game.cpp"
                generated.write_text("// preserved game code\n")
                with patch.object(SETUP, "WINDOWS", True), \
                     patch.object(SETUP.shutil, "which", return_value=None), \
                     patch.dict(os.environ, {"M2_COMPILER": "clang"}), \
                     patch.object(SETUP, "vs_with_clang", return_value={
                         "installationVersion": "17.14.1", "installationPath": instance.replace("/", "\\")}), \
                     patch.object(SETUP.subprocess, "run") as query, \
                     patch.object(SETUP, "run") as run:
                    query.return_value.stdout = json.dumps({"generators": [
                        {"name": "Visual Studio 18 2026"}, {"name": generator}]})
                    SETUP.configure_and_build(str(build))
                configure = run.call_args_list[0].args[0]
                if (old_generator, old_instance) == (generator, instance):
                    self.assertTrue(cache.exists())
                    self.assertNotIn("-G", configure)
                else:
                    self.assertFalse(cache.exists())
                    self.assertFalse((build / "CMakeFiles").exists())
                    self.assertEqual(configure[configure.index("-G") + 1], generator)
                    self.assertIn("-DCMAKE_GENERATOR_INSTANCE=" + instance, configure)
                    self.assertEqual(configure[configure.index("-T") + 1], "ClangCL")
                self.assertEqual(generated.read_text(), "// preserved game code\n")

    def test_discovery_requires_vs2022_compiler_and_msbuild_integration(self):
        with patch.object(SETUP.os.path, "exists", return_value=True), \
             patch.object(SETUP.subprocess, "run") as query:
            query.return_value.stdout = "[]"
            self.assertIsNone(SETUP.vs_with_clang())
        command = query.call_args.args[0]
        self.assertEqual(command[command.index("-version") + 1], "[17,18)")
        self.assertIn("Microsoft.VisualStudio.Component.VC.Llvm.Clang", command)
        self.assertIn("Microsoft.VisualStudio.Component.VC.Llvm.ClangToolset", command)

    def test_forced_clang_stops_when_vs2022_clang_is_missing(self):
        with patch.object(SETUP, "WINDOWS", True), \
             patch.object(SETUP.shutil, "which", return_value=None), \
             patch.dict(os.environ, {"M2_COMPILER": "clang"}), \
             patch.object(SETUP, "vs_with_clang", return_value=None), \
             patch.object(SETUP, "run") as run:
            with self.assertRaisesRegex(SystemExit, "Visual Studio 2022 has no Clang tools"):
                SETUP.configure_and_build("unused-build-directory")
        run.assert_not_called()


if __name__ == "__main__":
    unittest.main()
