"""Expand the original billboard artwork beside the game executable."""
import hashlib
from pathlib import Path
import sys
import zlib

source, destination = map(Path, sys.argv[1:])
data = zlib.decompress(source.read_bytes())
if hashlib.sha256(data).hexdigest() != "34211dfee342ebe8eebda24d113fd0d2b47ced272b65db4c220d683a8866bed1":
    raise ValueError("Invalid billboard artwork")
temporary = destination.with_suffix(".tmp")
temporary.write_bytes(data)
temporary.replace(destination)
