"""Read data track 3 of a GD-ROM kept as a .chd (MAME, version 5). Standard library only.

Format: MAME src/lib/util (chd.cpp, chdcodec.cpp, huffman.cpp). A CHD is cut in
hunks of 8 CD frames, each packed by one of its codecs. The parity bytes that
CHD leaves out of a sector stay at zero: the converter reads only its 2048 data
bytes, and checks every course it makes from them.
"""
import lzma
import re
import struct
import zlib

FRAME, SECTOR = 2448, 2352  # a stored frame: the raw sector, then 96 bytes of subcode
SYNC = b"\0" + b"\xff" * 10 + b"\0"
GD_TRACK, CD_TRACK = b"CHGD", (b"CHTR", b"CHT2")


def need(ok, message):
    if not ok:
        raise ValueError("Damaged or unsupported .chd: " + message)


class Bits:
    def __init__(self, data):
        self.text = "".join(format(b, "08b") for b in data)
        self.at = 0

    def read(self, n):
        if not n:
            return 0
        need(self.at + n <= len(self.text), "it ends too early")
        self.at += n
        return int(self.text[self.at - n:self.at], 2)

    def signed(self, n):
        value = self.read(n)
        return value - (1 << n) if n and value >> (n - 1) else value

    def zeros(self):
        """The zeros before the next one, which is passed too."""
        end = self.text.find("1", self.at)
        need(end >= 0, "it ends too early")
        count, self.at = end - self.at, end + 1
        return count


def crc16(data):
    crc = 0xffff
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            crc = (crc << 1 ^ (0x1021 if crc & 0x8000 else 0)) & 0xffff
    return crc


def flac(data, samples):
    """Stereo 16-bit FLAC frames without their file header, as big-endian samples."""
    bits, left, right = Bits(data), [], []
    while len(left) < samples:
        need(bits.read(14) == 0x3ffe, "audio frame")
        bits.read(2)
        size, rate, layout = bits.read(4), bits.read(4), bits.read(4)
        bits.read(4)
        first = bits.read(8)  # frame number, coded as in UTF-8
        while first & 0x40 and first & 0x80:
            bits.read(8)
            first <<= 1
        if size in (6, 7):
            count = bits.read(8 if size == 6 else 16) + 1
        else:
            count = 192 if size == 1 else 576 << (size - 2) if size < 6 else 256 << (size - 8)
        bits.read({12: 8, 13: 16, 14: 16}.get(rate, 0))
        bits.read(8)
        need(layout in (1, 8, 9, 10), "audio layout")
        a = subframe(bits, count, 16 + (layout == 9))
        b = subframe(bits, count, 16 + (layout in (8, 10)))
        if layout == 8:
            b = [x - y for x, y in zip(a, b)]
        elif layout == 9:
            a = [x + y for x, y in zip(a, b)]
        elif layout == 10:
            mid = [x << 1 | y & 1 for x, y in zip(a, b)]
            a, b = [m + y >> 1 for m, y in zip(mid, b)], [m - y >> 1 for m, y in zip(mid, b)]
        left += a
        right += b
        bits.at = (bits.at + 7) // 8 * 8 + 16
    pairs = [v & 0xffff for pair in zip(left, right) for v in pair]
    return struct.pack(">%dH" % (2 * samples), *pairs[:2 * samples])


def subframe(bits, count, width):
    bits.read(1)
    kind, shift = bits.read(6), 0
    if bits.read(1):
        shift = bits.zeros() + 1
    width -= shift
    if kind == 0:
        out = [bits.signed(width)] * count
    elif kind == 1:
        out = [bits.signed(width) for _ in range(count)]
    else:
        need(8 <= kind <= 12 or kind >= 32, "audio coding")
        order = kind - 8 if kind < 32 else kind - 31
        out = [bits.signed(width) for _ in range(order)]
        if kind < 32:
            factors, scale = ((), (1,), (2, -1), (3, -3, 1), (4, -6, 4, -1))[order], 0
        else:
            precision, scale = bits.read(4) + 1, bits.signed(5)
            need(scale >= 0, "audio coding")
            factors = [bits.signed(precision) for _ in range(order)]
        wide = bits.read(2)
        need(wide < 2, "audio coding")
        parts = bits.read(4)
        for part in range(1 << parts):
            rice = bits.read(4 + wide)
            raw = bits.read(5) if rice == (31 if wide else 15) else None
            for _ in range((count >> parts) - (order if part == 0 else 0)):
                if raw is not None:
                    value = bits.signed(raw)
                else:
                    value = bits.zeros() << rice | bits.read(rice)
                    value = value >> 1 ^ -(value & 1)
                guess = sum(f * out[-1 - i] for i, f in enumerate(factors)) >> scale
                out.append(value + guess)
    return [v << shift for v in out] if shift else out


class Chd:
    def __init__(self, stream):
        self.stream = stream
        self.length = stream.seek(0, 2)
        head = self.part(0, 124)
        need(head[:8] == b"MComprHD", "not a .chd")
        need(struct.unpack_from(">I", head, 12)[0] == 5, "made by an old chdman")
        self.codecs = [head[i:i + 4] for i in range(16, 32, 4)]
        size, map_at, self.meta = struct.unpack_from(">QQQ", head, 32)
        self.hunk, unit = struct.unpack_from(">II", head, 56)
        need(unit == FRAME and 0 < self.hunk <= 1 << 20 and self.hunk % FRAME == 0, "not a CD or GD-ROM")
        need(not any(head[104:124]), "it depends on another .chd")
        need(self.codecs[0] != b"\0" * 4, "not compressed")
        self.frames = self.hunk // FRAME
        self.map = self.read_map(map_at, (size + self.hunk - 1) // self.hunk)

    def part(self, at, size):
        need(at + size <= self.length, "it ends too early")
        self.stream.seek(at)
        return self.stream.read(size)

    def read_map(self, at, count):
        size, first, check, *widths = struct.unpack(">I6sHBBBx", self.part(at, 16))
        need(count <= 1 << 20 and size <= 1 << 26, "map")
        bits = Bits(self.part(at + 16, size))
        lengths = []
        while len(lengths) < 16:
            n = bits.read(4)
            if n != 1:
                lengths.append(n)
            elif (n := bits.read(4)) == 1:
                lengths.append(1)
            else:
                lengths += [n] * (bits.read(4) + 3)
        need(len(lengths) == 16 and max(lengths) <= 8, "map")
        codes, start = {}, 0
        for width in range(32, 0, -1):
            here = [i for i, n in enumerate(lengths) if n == width]
            codes.update({(width, start + k): symbol for k, symbol in enumerate(here)})
            start = start + len(here) >> 1

        def symbol():
            value = 0
            for width in range(1, 9):
                value = value << 1 | bits.read(1)
                if (width, value) in codes:
                    return codes[width, value]
            need(False, "map")

        kinds, last = [], 0
        while len(kinds) < count:
            kind = symbol()
            if kind == 7:
                kinds += [last] * (3 + symbol())
            elif kind == 8:
                high = symbol()
                kinds += [last] * (19 + (high << 4) + symbol())
            else:
                kinds.append(kind)
                last = kind
        need(len(kinds) == count, "map")
        hunks, raw, offset, same = [], bytearray(), int.from_bytes(first, "big"), 0
        for kind in kinds:
            size = crc = 0
            place = offset
            if kind <= 4:
                size = self.hunk if kind == 4 else bits.read(widths[0])
                crc = bits.read(16)
                offset += size
            elif kind in (5, 9, 10):
                same = bits.read(widths[1]) if kind == 5 else same + (kind == 10)
                kind, place = 5, same
            else:
                need(False, "it depends on another .chd")
            hunks.append((kind, place, size))
            raw += struct.pack(">B", kind) + size.to_bytes(3, "big") + place.to_bytes(6, "big") + struct.pack(">H", crc)
        need(crc16(raw) == check, "map")
        return hunks

    def sectors(self, number):
        """The raw sectors of one hunk, without the subcode."""
        kind, place, size = self.map[number]
        if kind == 5:
            need(place < number, "map")
            return self.sectors(place)
        data = self.part(place, size)
        if kind == 4:
            return b"".join(data[i:i + SECTOR] for i in range(0, self.hunk, FRAME))
        codec, total = self.codecs[kind], self.frames * SECTOR
        if codec == b"cdfl":
            return flac(data, total // 4)
        flags = (self.frames + 7) // 8
        head = flags + (2 if self.hunk < 65536 else 3)
        end = head + int.from_bytes(data[flags:head], "big")
        packed = data[head:end]
        if codec == b"cdlz":
            out = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[
                {"id": lzma.FILTER_LZMA1, "dict_size": 1 << 21, "lc": 3, "lp": 0, "pb": 2}]).decompress(packed, total)
        elif codec == b"cdzl":
            out = zlib.decompressobj(-15).decompress(packed, total)
        elif codec == b"cdzs":
            try:
                from compression import zstd
            except ImportError:
                raise ValueError("This .chd uses zstd: Python 3.14 is required") from None
            out = zstd.decompress(packed)
        else:
            need(False, "unknown codec")
        need(len(out) == total, "a part is incomplete")
        if any(data[:flags]):
            out = bytearray(out)
            for i in range(self.frames):
                if data[i // 8] >> i % 8 & 1:
                    out[i * SECTOR:i * SECTOR + 12] = SYNC
        return out

    def track(self, number):
        """First frame, frame count and type of a track."""
        at, start = self.meta, 0
        for _ in range(100):
            if not at:
                break
            tag, size, following = struct.unpack(">4sIQ", self.part(at, 16))
            if tag == GD_TRACK or tag in CD_TRACK:
                fields = dict(re.findall(r"(\w+):(\S+)", self.part(at + 16, size & 0xffffff).rstrip(b"\0").decode("ascii")))
                frames = int(fields["FRAMES"])
                if int(fields["TRACK"]) == number:
                    return start, frames - int(fields.get("PAD", 0)), fields["TYPE"]
                start += (frames + 3) // 4 * 4  # each track starts on a multiple of 4
            at = following
        need(False, "no track %d: it is not a GD-ROM" % number)


def extract_track3(source, out):
    """Write the raw 2352-byte sectors of data track 3."""
    with source.open("rb") as stream:
        try:
            disc = Chd(stream)
            start, count, kind = disc.track(3)
            need(kind in ("MODE1_RAW", "MODE1"), "track 3 holds no data")
            need(0 < count <= 510000, "track 3")
            at, end = start, start + count
            while at < end:
                skip = at % disc.frames
                take = min(disc.frames - skip, end - at)
                raw = disc.sectors(at // disc.frames)[skip * SECTOR:(skip + take) * SECTOR]
                if kind == "MODE1":  # only the 2048 data bytes were kept
                    raw = b"".join(SYNC + b"\0\0\0\1" + raw[i:i + 2048] + bytes(288) for i in range(0, len(raw), SECTOR))
                out.write(raw)
                at += take
        except (lzma.LZMAError, zlib.error, struct.error, KeyError, IndexError, UnicodeDecodeError) as exc:
            raise ValueError(f"Damaged or unsupported .chd: {exc}") from exc
