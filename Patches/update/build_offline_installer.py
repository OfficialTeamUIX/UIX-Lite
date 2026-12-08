"""Bundle a UIX Lite installer and a signed release for local setup."""
import argparse
import configparser
import hashlib
import re
from pathlib import Path
import zipfile
import tempfile

from build_teamuix_release import collect, hash_file
from release_signing import openssl, rsa_modulus


def build(installer, release, public_key, output, archive_path=None):
    manifest = release / "manifest.ini"
    signature = release / "manifest.sig"
    openssl("dgst", "-sha256", "-verify", public_key, "-signature", signature, manifest)
    if signature.stat().st_size != 256:
        raise ValueError("Expected an RSA-2048 manifest signature")
    xbe = installer.read_bytes()
    accepts_release = (b"UIX Lite apply preparation v2" in xbe or
                       hash_file(manifest).lower().encode() in xbe)
    if (not xbe.startswith(b"XBEH") or not accepts_release or
            rsa_modulus(public_key) not in xbe or b".uixupdate\0" not in xbe or
            "The local UIX Lite package could not be verified.".encode("utf-16le") not in xbe):
        raise ValueError("The installer must support local setup for this signed release")

    config = configparser.ConfigParser(interpolation=None)
    config.read_string(manifest.read_text(encoding="ascii"))
    header = config["Update"]
    if header["Product"] != "UIX-Lite" or header["SignatureMode"] != "RSASHA256":
        raise ValueError("Expected a signed UIX Lite manifest")
    version = header["Version"]
    if not re.fullmatch(r"v?[0-9]+(?:\.[0-9]+)+(?:-stable|-testing)?", version):
        raise ValueError("Expected a supported release version for the offline archive filename")
    archive_name = "v" + version.removeprefix("v") + ".uixupdate"
    entries = collect(release / "payload")
    count = header.getint("FileCount")
    if count != len(entries):
        raise ValueError("Payload file count differs from the signed manifest")
    indexed = {row["Source"].replace("\\", "/"): row
               for row in (config[f"File{i}"] for i in range(count))}
    files = []
    for path, parts, _, _, _ in entries:
        name = "payload/" + "/".join(parts)
        row = indexed.get(name)
        if row is None or path.stat().st_size != row.getint("Size") or hash_file(path) != row["SHA256"].upper():
            raise ValueError(f"Payload differs from the signed manifest: {name}")
        files.append((path, name))

    with tempfile.TemporaryDirectory() as work:
        if archive_path is None:
            archive_path = Path(work) / "release.uixupdate"
            with zipfile.ZipFile(archive_path, "x", allowZip64=False) as package:
                package.write(manifest, "manifest.ini", zipfile.ZIP_DEFLATED)
                package.write(signature, "manifest.sig", zipfile.ZIP_DEFLATED)
                for path, name in files:
                    method = zipfile.ZIP_STORED if path.suffix.lower() == ".xip" else zipfile.ZIP_DEFLATED
                    package.write(path, name, method)
        with zipfile.ZipFile(archive_path) as package:
            if (package.read("manifest.ini") != manifest.read_bytes() or
                    package.read("manifest.sig") != signature.read_bytes() or
                    sorted(package.namelist()) != sorted(["manifest.ini", "manifest.sig", *(name for _, name in files)])):
                raise ValueError("Offline archive differs from the signed release")
            for _, name in files:
                with package.open(name) as stream:
                    if hashlib.file_digest(stream, "sha256").hexdigest().upper() != indexed[name]["SHA256"].upper():
                        raise ValueError(f"Offline archive payload differs: {name}")
        with zipfile.ZipFile(output, "x", compression=zipfile.ZIP_DEFLATED) as bundle:
            bundle.write(installer, "default.xbe")
            bundle.write(archive_path, archive_name, zipfile.ZIP_STORED)
    print(f"Created {output} with {len(files)} verified payload files")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("installer", "release", "public-key", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    try:
        build(args.installer, args.release, args.public_key, args.output)
    except (OSError, ValueError, KeyError, configparser.Error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
