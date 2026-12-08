"""Create a deterministic updater VXP from retail and compiled updater XBEs."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import zipfile
from patch import apply, MAGIC, MAX_SIZE, RETAIL_HASH


def main(argv=None, prog=None):
    parser = argparse.ArgumentParser(prog=prog, description=__doc__)
    parser.add_argument("retail", type=Path)
    parser.add_argument("patched", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args(argv)
    retail, patched = args.retail.read_bytes(), args.patched.read_bytes()
    if not len(retail) <= len(patched) <= MAX_SIZE or not patched.startswith(b"XBEH"):
        parser.error("invalid patched updater")
    delta = bytearray(MAGIC + RETAIL_HASH + sha256(patched).digest() + struct.pack("<I", len(patched)))
    for offset in range(0, len(patched), 4096):
        block = patched[offset:offset + 4096]
        if block != retail[offset:offset + len(block)].ljust(len(block), bytes(1)):
            delta.extend(struct.pack("<II", offset, len(block)))
            delta.extend(block)
    if apply(retail, delta) != patched:
        parser.error("package verification failed")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(args.output, "w") as archive:
        entry = zipfile.ZipInfo("updater.delta")
        entry.compress_type = zipfile.ZIP_DEFLATED
        archive.writestr(entry, delta)


if __name__ == "__main__":
    main()
