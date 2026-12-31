"""Import checks that need no disc, game binary or third-party converter."""
from pathlib import Path
import random
import shutil
import struct
import subprocess
import tempfile
import unittest
from zipfile import ZIP_DEFLATED, ZipFile

from chd import SYNC
from pack_courses import CREW_BASE, CREW_POSE, PIT_OFFSET, PIT_SIZE, with_pit_crew, with_pit_stalls
from pack_courses import TRACKS, check_cue, disc_kind, staged_output, unpack_chd, unpack_zip


class PitRoutes(unittest.TestCase):
    def setUp(self):
        self.source = bytearray(CREW_POSE + 6 * 32)
        struct.pack_into("<I", self.source, 0xE758, 0x230E50)
        struct.pack_into("<I", self.source, 0x30E50, 0x230E60)
        struct.pack_into("<8I", self.source, 0x30E60, *(0x230EC0 + 112*k for k in range(8)))
        struct.pack_into("<I", self.source, 0x36F58, 0x200000 + CREW_BASE)
        struct.pack_into("<I", self.source, 0x370E8, 0x200000 + CREW_POSE)
        struct.pack_into("<3fh", self.source, CREW_POSE + 12, 1, 0, 2, -16384)
        self.paths = [[(k + (j == 2), j*10, 20 if j < 5 else 0) for j in range(7)] for k in range(8)]

    def test_all_stalls_and_slot_zero_bounds(self):
        raw = with_pit_stalls(self.source, self.paths, -64)
        self.assertEqual(raw[:PIT_OFFSET], self.source[:PIT_OFFSET])
        self.assertEqual(raw[PIT_OFFSET + PIT_SIZE:], self.source[PIT_OFFSET + PIT_SIZE:])
        for k, path in enumerate(self.paths):
            for j, (x, z, speed) in enumerate(path):
                self.assertEqual(struct.unpack_from("<3fI", raw, PIT_OFFSET + 16*(7*k+j)),
                                 (x-64, z, speed, 0))

    def test_crew_on_slope_and_opposite_side(self):
        for side in (1, -1):
            self.paths[0][2] = (side, 20, 20)
            raw = with_pit_stalls(self.source, self.paths, 0)
            result = with_pit_crew(raw, lambda x, z: 3 + .1*x)
            x, y, z = struct.unpack_from("<3f", result, CREW_BASE)
            self.assertEqual((x, y), (0, 3))
            self.assertAlmostEqual(z, 40.7, places=4)
            ox, lift, oz, yaw = struct.unpack_from("<3fh", result, CREW_POSE + 12)
            self.assertEqual((ox, oz, yaw), (-2*side, 1, 0 if side > 0 else -32768))
            self.assertAlmostEqual(lift, -.2*side)
            for j in range(6):
                p = CREW_POSE + 32*j
                self.assertEqual(result[p:p+12], raw[p:p+12])
                self.assertEqual(result[p+26:p+32], raw[p+26:p+32])

    def test_reject_bad_data(self):
        with self.assertRaises(ValueError):
            with_pit_stalls(self.source, self.paths[:-1], 0)
        raw = with_pit_stalls(self.source, self.paths, 0)
        with self.assertRaises(ValueError):
            with_pit_crew(raw, lambda x, z: x)
        self.paths[0][4] = (float("nan"), 40, 0)
        with self.assertRaises(ValueError):
            with_pit_stalls(self.source, self.paths, 0)
        self.source[0x30E60] = 0
        with self.assertRaises(ValueError):
            with_pit_stalls(self.source, self.paths, 0)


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

    def test_zip_disc(self):
        sheet = 'FILE "Track 3 (USA).bin" BINARY\n  TRACK 03 MODE1/2352\n'
        archive = self.root / "disc.zip"
        for number, folder in enumerate(("", "Daytona (USA)/")):
            with ZipFile(archive, "w", ZIP_DEFLATED) as disc:
                disc.writestr(folder + "Daytona.cue", sheet)
                disc.writestr(folder + "Track 1.bin", b"audio")
                disc.writestr(folder + "track 3 (USA).bin", b"data" * 999)
            temp = self.root / str(number)
            temp.mkdir()
            self.assertEqual(unpack_zip(archive, temp).read_text(), sheet)
            self.assertEqual((temp / "Track 3 (USA).bin").read_bytes(), b"data" * 999)
            self.assertEqual(len(list(temp.iterdir())), 2)

    def test_kind_by_contents(self):
        for name, start, kind in (("a.zip", b"7z\xbc\xaf\x27\x1c\0\4", ".7z"), ("b.7z", b"PK\3\4\0\0", ".zip"),
                                  ("c.cue", b'FILE "3.bin"', ".cue"), ("d.zip", b"", ".zip"), ("e.zip", b"MComprHD\0", ".chd")):
            (self.root / name).write_bytes(start)
            self.assertEqual(disc_kind(self.root / name), kind)

    def test_damaged_chd_refused(self):
        archive = self.root / "disc.chd"
        for contents in (b"MComprHD", b"MComprHD" + bytes(200)):
            archive.write_bytes(contents)
            temp = Path(tempfile.mkdtemp(dir=self.root))
            with self.assertRaisesRegex(ValueError, "Damaged or unsupported .chd"):
                unpack_chd(archive, temp)

    @unittest.skipUnless(shutil.which("chdman"), "chdman makes the test disc")
    def test_chd_disc(self):
        """Every codec, on a small GD-ROM: text, noise, silence and big-endian audio."""
        noise, sectors = random.Random(1), []
        for i in range(403):
            wave = b"".join(struct.pack(">hh", (i + n) % 200 * 90, n % 170 * 80) for n in range(588))
            body = (b"sector %d " % i * 300)[:2048], noise.randbytes(2048), bytes(2048)
            sectors.append(wave if i // 40 % 4 == 3 else SYNC + b"\0\2\0\1" + body[i // 40 % 4] + bytes(288))
        track = b"".join(sectors)
        (self.root / "1.bin").write_bytes(sectors[0] * 301)
        (self.root / "2.raw").write_bytes(bytes(2352 * 450))
        (self.root / "3.bin").write_bytes(track)
        (self.root / "disc.gdi").write_text("3\n1 0 4 2352 1.bin 0\n2 450 0 2352 2.raw 0\n3 45000 4 2352 3.bin 0\n")
        for codec in ("cdlz,cdzl,cdfl", "cdlz", "cdzl", "cdfl"):
            image, temp = self.root / "disc.chd", Path(tempfile.mkdtemp(dir=self.root))
            subprocess.run(["chdman", "createcd", "-f", "-i", self.root / "disc.gdi", "-o", image, "-c", codec],
                           check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            unpack_chd(image, temp)
            got = (temp / "track03.bin").read_bytes()
            self.assertEqual(len(got), len(track))
            for at in range(0, len(track), 2352):  # all but the parity bytes
                self.assertEqual(got[at:at + 2064], track[at:at + 2064], (codec, at // 2352))

    def test_zip_refused(self):
        archive = self.root / "other.zip"
        temp = self.root / "refused"
        temp.mkdir()
        cases = {"it is not the Dreamcast disc": {"epr-16722a.12": "chip"},
                 "Missing in this .zip": {"a.cue": 'FILE "3.bin" BINARY\nTRACK 03 MODE1/2352'},
                 "Expected local BIN": {"a.cue": 'FILE "../3.bin" BINARY\nTRACK 03 MODE1/2352', "3.bin": "x"}}
        for reason, members in cases.items():
            with ZipFile(archive, "w") as disc:
                for name, data in members.items():
                    disc.writestr(name, data)
            with self.assertRaisesRegex(ValueError, reason):
                unpack_zip(archive, temp)
        archive.write_bytes(b"not a zip")
        with self.assertRaisesRegex(ValueError, "Cannot read"):
            unpack_zip(archive, temp)
        self.assertEqual(list(temp.iterdir()), [])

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
