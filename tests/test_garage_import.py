"""Synthetic Saturn media and transactional imports. No game data needed."""
from pathlib import Path
import os
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from garage_disc import cue_file, read_disc
from import_garage import GROUPS, publish


def sample(region, stride):
    data = bytearray(18 * 2048)
    data[:15] = b"SEGA SEGASATURN"
    data[64:65] = region
    data[96:103] = b"DAYTONA"
    data[32768:32774] = b"\x01CD001"
    return b"".join(bytes(stride - 2048) + data[n:n+2048]
                    for n in range(0, len(data), 2048))


class GarageTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)

    def test_region_independent_of_sector_layout(self):
        disc = self.root / "file without extension"
        for region in (b"E", b"U", b"J"):
            for stride in (2048, 2336, 2352, 2448):
                with self.subTest(region=region, stride=stride):
                    disc.write_bytes(sample(region, stride))
                    self.assertEqual(read_disc(disc), sample(region, 2048))

    def test_zip_track_by_cue(self):
        disc = self.root / "arbitrary.zip"
        with ZipFile(disc, "w") as z:
            z.writestr("dir/game.cue", 'FILE "data.bin" BINARY\n TRACK 01 MODE1/2352')
            z.writestr("dir/DATA.BIN", sample(b"J", 2352))
            z.writestr("dir/other.bin", b"ignored")
        self.assertEqual(read_disc(disc), sample(b"J", 2048))

    def test_ambiguous_archive(self):
        disc = self.root / "both.zip"
        with ZipFile(disc, "w") as z:
            z.writestr("game.chd", b"ignored")
            z.writestr("other.bin", sample(b"J", 2352))
        with self.assertRaisesRegex(ValueError, "single Saturn disc"):
            read_disc(disc)

    def test_invalid_input(self):
        for name in ("../outside.bin", r"C:\outside.bin", "bad:stream.bin"):
            with self.assertRaises(ValueError):
                cue_file(f'FILE "{name}" BINARY\n TRACK 01 MODE1/2352'.encode())
        disc = self.root / "daytona.iso"
        disc.write_bytes(sample(b"E", 2048).replace(b"DAYTONA", b"ANOTHER"))
        with self.assertRaises(ValueError):
            read_disc(disc)

    def test_restore_when_replacement_fails(self):
        stage = self.root / "stage"
        target = self.root / "garage"
        stage.mkdir()
        target.mkdir()
        for i in GROUPS["championship"]:
            body = i.to_bytes(4, "little") + bytes(12)
            (stage / f"{i}.car").write_bytes(b"RUC1" + zlib.crc32(body).to_bytes(4,"little") + body)
        old = target / "16.car"
        old.write_bytes(b"old")
        replace = os.replace

        def fail_one(src, dst):
            if src == stage / "19.car":
                raise PermissionError("in use")
            replace(src, dst)

        with patch("import_garage.os.replace", side_effect=fail_one):
            with self.assertRaises(PermissionError):
                publish(stage, self.root, "championship")
        self.assertEqual(list(target.iterdir()), [old])
        self.assertEqual(old.read_bytes(), b"old")


if __name__ == "__main__":
    unittest.main()
