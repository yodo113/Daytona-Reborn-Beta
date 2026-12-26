"""Prepare a disposable slot-0 layout for the native Revision A test runner.

Requires the player's disc, arcade ROM set, matching m2import output and the
pinned, external MIT data tools. Do not use these images for a release.
"""
import argparse
import os
from pathlib import Path
import struct
import tempfile

from probe import check

REGIONS = {"program": "program", "main_data": "data", "copro_data": "copro_data",
           "polygons": "polygons", "textures": "textures"}
UNCHANGED = ("sound_program", "pcm1", "pcm2", "copro_tables", "tgp_program")


def verify_program(original, converted):
    # Rendering only. The two statically compiled object list readers must
    # allow scenery at the new address. Reject any other instruction changes.
    expected = bytearray(original[:0x20000])
    for offset in (0x17ad0, 0x17cfc):
        check(struct.unpack_from("<I", expected, offset)[0] == 0x0283fbb4, "Wrong arcade revision")
        struct.pack_into("<I", expected, offset, 0x0265d120)
    check(converted[:0x20000] == expected, "Unexpected change to native program inputs")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    for key in ("rom", "cue", "chips", "output"):
        cli.add_argument(key, type=Path)
    args = cli.parse_args()
    check(args.cue.suffix.lower() == ".cue", "Use the local, already extracted US cue sheet")
    check(not args.output.exists(), "Use a fresh output directory")
    from dtools.convert import build
    from dtools.dc.disc import DcDisc

    stock = build.RomSet.from_zip(args.rom)
    # Isolate the external tool's intermediate mesh cache on every run.
    with tempfile.TemporaryDirectory() as cache, DcDisc.open(args.cue) as disc:
        os.environ["DAYTONA_OUT"] = cache
        data = build.decode_data(disc.read("CS_DATA5.BIN"))
        check((len(data.road), len(data.steps)) == (130, 214), "Unexpected CS5 tables")
        layout = build.converted_set(stock, disc, 5, slot=0, scenery="model", road_copy=True)
    verify_program(stock.program, layout.program)
    images = {}
    for name, field in REGIONS.items():
        buf = (args.chips / (name+".bin")).read_bytes()
        old, new = getattr(stock, field), getattr(layout, field)
        check(len(old) == len(new) and buf.startswith(old), "Mismatched arcade data in "+name)
        images[name] = new + buf[len(old):]
    for name in UNCHANGED:
        images[name] = (args.chips / (name+".bin")).read_bytes()
    args.output.mkdir()
    for name, buf in images.items():
        with (args.output / (name+".bin")).open("xb") as out:
            out.write(buf)


if __name__ == "__main__":
    main()
