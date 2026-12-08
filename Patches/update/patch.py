"""Apply the prebuilt UIX Lite updater patch package."""
import argparse
from hashlib import sha256
from pathlib import Path
import struct
import zipfile

MAGIC = b"UXUPVXP1"
MAX_SIZE = 8 * 1024 * 1024
RETAIL_HASH = bytes.fromhex("7afc6a94ff065f321f50cb40ba7023766cad4f6de46af96fba85170192a79e36")
PACKAGE = Path(__file__).resolve().parent / "bin/update-uixlite.vxp"


def apply(retail, delta):
    if len(delta) < 76 or len(delta) > MAX_SIZE or delta[:8] != MAGIC:
        raise ValueError("Invalid updater patch payload")
    if delta[8:40] != RETAIL_HASH or sha256(retail).digest() != RETAIL_HASH:
        raise ValueError("Unsupported retail update.xbe")
    size, = struct.unpack_from("<I", delta, 72)
    if not len(retail) <= size <= MAX_SIZE:
        raise ValueError("Invalid updater output size")
    patched = bytearray(retail)
    patched.extend(bytes(size - len(retail)))
    cursor = 76
    end = 0
    while cursor < len(delta):
        if len(delta) - cursor < 8:
            raise ValueError("Truncated updater patch record")
        offset, count = struct.unpack_from("<II", delta, cursor)
        cursor += 8
        if not count or offset < end or offset + count > size or count > len(delta) - cursor:
            raise ValueError("Invalid updater patch record")
        end = offset + count
        patched[offset:end] = delta[cursor:cursor + count]
        cursor += count
    if sha256(patched).digest() != delta[40:72]:
        raise ValueError("Patched updater SHA-256 mismatch")
    return patched


def main(argv=None, prog=None):
    parser = argparse.ArgumentParser(prog=prog, description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--package", type=Path, default=PACKAGE)
    args = parser.parse_args(argv)
    try:
        if args.input.resolve() == args.output.resolve() or (
                args.output.exists() and args.input.samefile(args.output)):
            raise ValueError("Input and output must differ")
        with zipfile.ZipFile(args.package) as archive:
            entries = archive.infolist()
            if len(entries) != 1 or entries[0].filename != "updater.delta" or entries[0].file_size > MAX_SIZE:
                raise ValueError("Invalid updater patch package")
            output = apply(args.input.read_bytes(), archive.read(entries[0]))
        args.output.write_bytes(output)
    except (ValueError, OSError, zipfile.BadZipFile) as error:
        parser.exit(1, f"{error}\n")
    print(f"{args.output}: {sha256(output).hexdigest()}")


if __name__ == "__main__":
    main()
