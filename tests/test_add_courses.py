"""The launcher import must never turn a failed selection into a saved source."""
import argparse
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import add_courses as dc
import support_manifest


class DiscImportTests(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = root = Path(work.name)
        self.game = root / "build-daytona/Release"
        self.game.mkdir(parents=True)
        # Never consult or write the developer's real assistant manifest.
        manifest = patch.object(support_manifest, "MANIFEST", root / "installed.sha256")
        manifest.start()
        self.addCleanup(manifest.stop)
        self.rom = root / "roms/daytona.zip"
        self.rom.parent.mkdir()
        with zipfile.ZipFile(self.rom, "w") as archive:
            archive.writestr("test.bin", b"not a disc")
        self.original = self.rom.read_bytes()
        self.choice = root / "roms/dreamcast-source.txt"
        self.choice.write_text("previous", encoding="utf-8")
        self.marker = root / "roms/arcade-only.txt"
        self.marker.write_text("3", encoding="ascii")
        self.args = argparse.Namespace(game=self.game, rom=self.rom, disc=root / "Sélection d'essai.zip",
                                       verify=False, catalogue=True)
        with zipfile.ZipFile(self.args.disc, "w") as archive:
            archive.writestr("a.cue", b"mock")
        for name, value in (("ROOT", root), ("BUILD", self.game.parent)):
            change = patch.object(dc, name, value)
            change.start()
            self.addCleanup(change.stop)
        self.tools = str(Path(__file__).resolve().parents[1] / "tools/dc_course_probe")
        sys.path.insert(0, self.tools)
        self.addCleanup(sys.path.remove, self.tools)

    def tearDown(self):
        self.assertEqual(self.rom.read_bytes(), self.original)

    def preserved(self):
        self.assertEqual(self.choice.read_text(encoding="utf-8"), "previous")
        self.assertTrue(self.marker.exists())

    def test_wrong_archive_and_missing_track(self):
        with patch.object(dc.courses, "prepare") as prepare:
            for name in ("bad.chd", "bad.7z", "bad.cue", "bad.zip", "bad.iso", self.rom):
                self.args.disc = self.root / name
                if name != self.rom:
                    self.args.disc.write_bytes(b"bad input")
                self.assertEqual(dc.run(self.args, io.StringIO()), 13)
                self.preserved()
            prepare.assert_not_called()

    def test_incomplete_files_preserved(self):
        folder = self.game / "courses"
        folder.mkdir()
        (folder / "existing").write_bytes(b"keep")
        self.assertEqual(dc.run(self.args, io.StringIO()), 14)
        self.assertEqual((folder / "existing").read_bytes(), b"keep")
        self.preserved()

    def test_check_only_never_converts(self):
        self.args.verify = True
        with patch.object(dc.courses, "verify") as verify:
            self.assertEqual(dc.run(self.args, io.StringIO()), 15)
            verify.assert_called_once_with(self.game / "courses")
        self.preserved()

    def test_no_record_on_failed_preparation(self):
        for catalog, method in [(True, "add_to_catalogue"), (False, "add_to_arcade")]:
            self.args.catalogue = catalog
            with patch.object(dc, method, return_value=16):
                self.assertEqual(dc.run(self.args, io.StringIO()), 16)
            self.preserved()

    def test_choice_only_after_validation(self):
        with patch.object(dc, "add_to_catalogue", return_value=0):
            with patch.object(dc.courses, "verify", side_effect=ValueError):
                with self.assertRaises(ValueError):
                    dc.run(self.args, io.StringIO())
                self.preserved()
            with patch.object(dc.courses, "verify"):
                self.assertEqual(dc.run(self.args, io.StringIO()), 0)
        self.assertEqual(self.choice.read_text(encoding="utf-8"), str(self.args.disc.resolve()))
        self.assertFalse(self.marker.exists())

    def test_upgrade_keeps_backup_and_rejects_changed_game(self):
        exe = self.game / "daytona.exe"
        exe.write_bytes(b"three")
        staged = self.root / "mock"
        staged.write_bytes(b"eight")
        with self.assertRaises(OSError):
            dc.activate(self.game, staged, b"changed")
        self.assertEqual(exe.read_bytes(), b"three")
        dc.activate(self.game, staged, dc.digest(exe))
        self.assertEqual(exe.read_bytes(), b"eight")
        self.assertEqual((self.game / "daytona-arcade-backup.exe").read_bytes(), b"three")


if __name__ == "__main__":
    unittest.main()
