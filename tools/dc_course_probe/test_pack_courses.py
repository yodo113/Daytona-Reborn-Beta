"""Import checks that need no disc, game binary or third-party converter."""
from pathlib import Path
import tempfile
import unittest

from pack_courses import TRACKS, check_cue, staged_output


class LocalImport(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.output = self.root / "courses"
        self.index = self.root / "expected.inc"
        self.index.write_text("".join(f"track {n}\n" for n in TRACKS), encoding="ascii")
        self.cue = self.root / "disc.cue"

    def test_install_only_when_complete(self):
        with staged_output(self.output, self.index) as stage:
            self.assertFalse(self.output.exists())
            (stage / "reborn_courses.inc").write_bytes(self.index.read_bytes())
        self.assertEqual((self.output / "reborn_courses.inc").read_bytes(), self.index.read_bytes())

    def test_rollback_and_retry(self):
        with self.assertRaisesRegex(RuntimeError, "interrupted"):
            with staged_output(self.output, self.index) as stage:
                (stage / "cs3").mkdir()
                raise RuntimeError("interrupted")
        self.assertFalse(self.output.exists())
        self.assertFalse(stage.parent.exists())
        self.test_install_only_when_complete()

    def test_bad_catalog(self):
        for text in ("incomplete\n", "different\n" * len(TRACKS)):
            with self.assertRaises(ValueError):
                with staged_output(self.output, self.index) as stage:
                    (stage / "reborn_courses.inc").write_text(text)
            self.assertFalse(self.output.exists())

    def test_never_overwrite(self):
        self.output.mkdir()
        marker = self.output / "saved"
        marker.write_bytes(b"mine")
        with self.assertRaisesRegex(ValueError, "fresh"):
            with staged_output(self.output):
                self.fail("Should never start conversion")
        self.assertEqual(marker.read_bytes(), b"mine")

    def test_concurrent_destination(self):
        with self.assertRaisesRegex(ValueError, "during conversion"):
            with staged_output(self.output) as stage:
                (stage / "reborn_courses.inc").write_bytes(self.index.read_bytes())
                self.output.mkdir()
        self.assertEqual(list(self.output.iterdir()), [])

    def test_invalid_cues(self):
        for cue in ('FILE "../bad.bin" BINARY\nTRACK 03 MODE1/2352',
                    'FILE "C:\\bad.bin" BINARY\nTRACK 03 MODE1/2352',
                    'FILE "bad.bin" BINARY\nTRACK 03 AUDIO',
                    'FILE "bad.bin" BINARY\nTRACK 03 MODE1/2352\nTRACK 03 MODE1/2352',
                    'FILE "missing.bin" BINARY\nTRACK 03 MODE1/2352'):
            self.cue.write_text(cue)
            with self.assertRaises(ValueError):
                check_cue(self.cue)

    def test_invalid_disc(self):
        self.cue.write_text('FILE "bad.bin" BINARY\nTRACK 03 MODE1/2352')
        (self.root / "bad.bin").write_bytes(b"not a disc")
        with self.assertRaisesRegex(ValueError, "2352"):
            check_cue(self.cue)


if __name__ == "__main__":
    unittest.main()
