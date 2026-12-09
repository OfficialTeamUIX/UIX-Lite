"""Prepare a signed, per-file retail 5960 restore release."""
import argparse
import configparser
import hashlib
from pathlib import Path
import re
import stat
import tempfile
import zipfile

from helpers.release_signing import openssl, sign, validate_signing_key


COMPONENT = re.compile(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,41}\Z")
FATX_RESERVED = {"con", "prn", "aux", "nul", *(f"com{i}" for i in range(1, 10)),
                 *(f"lpt{i}" for i in range(1, 10))}


def hash_file(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest().upper()


def ini_bytes(lines):
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


ARCHIVE_HASH = "50FE08DA820BA1A037744AD2F31D1D674652C1AC9ACD9472F7BE4C5C3171795F"
DASH_HASH = "832862490C762A723856350142F49DED92B7AD966741EEB5B89E683006B16A0D"
ROOT_FILES = {"xboxdash.xbe", "xbox.xtf", "xbox book.xtf"}
ROOT_DIRS = {"audio", "fonts", "xboxdashdata.185ead00", "xodash"}
RETAIL_COMPONENT = re.compile(r"[A-Za-z0-9_ -][A-Za-z0-9_. -]{0,41}\Z")
SHA256 = re.compile(r"[0-9a-fA-F]{64}\Z")


def retail_entries(archive):
    entries = {}
    for item in archive.infolist():
        if item.is_dir():
            continue
        parts = item.filename.split("/")
        root = parts[0].casefold()
        if ((len(parts) == 1 and root not in ROOT_FILES) or
                (len(parts) > 1 and root not in ROOT_DIRS) or
                any(not RETAIL_COMPONENT.fullmatch(p) or p.endswith((".", " ")) or
                    p.split(".")[0].casefold() in FATX_RESERVED for p in parts) or
                stat.S_ISLNK(item.external_attr >> 16) or not 0 < item.file_size <= 67108864):
            raise ValueError(f"unsupported retail archive entry: {item.filename}")
        key = item.filename.casefold()
        if key in entries:
            raise ValueError(f"duplicate retail destination: {item.filename}")
        entries[key] = item
    for key in entries:
        if any(key[:i] in entries for i, c in enumerate(key) if c == "/"):
            raise ValueError(f"retail path is both a file and a directory: {key}")
    if not ROOT_FILES <= entries.keys() or not all(
            any(p.startswith(root + "/") for p in entries) for root in ROOT_DIRS):
        raise ValueError("retail archive is missing required dashboard components")
    return sorted(entries.values(), key=lambda item: (
        item.filename.casefold() == "xboxdash.xbe", item.filename.casefold()))


def removal_entries(manifests, retail):
    removals = {}
    for manifest in manifests:
        cfg = configparser.ConfigParser(interpolation=None)
        cfg.read_string(manifest.read_text(encoding="ascii"))
        if cfg.get("Update", "Product") != "UIX-Lite":
            raise ValueError(f"expected a UIX Lite ownership manifest: {manifest}")
        for index in range(cfg.getint("Update", "FileCount")):
            row = cfg[f"File{index}"]
            destination = row["Destination"]
            if len(destination) < 4 or destination[1:3] != ":\\":
                raise ValueError(f"invalid UIX Lite destination: {destination}")
            parts = destination[3:].split("\\")
            key = destination.casefold()
            if key in retail:
                continue
            if any(not COMPONENT.fullmatch(p) or p.endswith(".") or
                   p.split(".")[0].casefold() in FATX_RESERVED for p in parts):
                raise ValueError(f"unsafe UIX Lite destination: {destination}")
            dashboard_asset = (len(parts) == 2 and key.startswith("c:\\xboxdashdata.185ead00\\")
                               and key.endswith(".xip"))
            uix_directory = key.startswith("e:\\tdata\\fffe0000\\uixlite\\")
            if not dashboard_asset and not uix_directory:
                raise ValueError(f"destination is outside the removal allowlist: {destination}")
            if not SHA256.fullmatch(row["SHA256"]):
                raise ValueError(f"invalid ownership digest for {destination}")
            policy = ("OptionalSettings" if uix_directory and
                      key != "e:\\tdata\\fffe0000\\uixlite\\xlate.ini" else "Owned")
            _, _, hashes = removals.setdefault(key, (destination, policy, set()))
            hashes.add(row["SHA256"].upper())
    return [removals[key] for key in sorted(removals)]


def write_offline_archive(release, output, metadata=None):
    metadata = release if metadata is None else metadata
    manifest = metadata / "manifest.ini"
    signature = metadata / "manifest.sig"
    cfg = configparser.ConfigParser(interpolation=None)
    cfg.read_string(manifest.read_text(encoding="ascii"))
    meta = cfg["Restore"]
    count = meta.getint("FileCount")
    if (meta["Product"] != "Retail-5960" or meta["FormatVersion"] != "1" or
            meta["SignatureMode"] != "RSASHA256" or meta["ArchiveSHA256"] != ARCHIVE_HASH or
            not 0 < count <= 256 or signature.stat().st_size != 256):
        raise ValueError("expected a signed retail 5960 manifest")
    expected = {"manifest.ini": (manifest.stat().st_size, hash_file(manifest)),
                "manifest.sig": (256, hash_file(signature))}
    for i in range(count):
        row = cfg[f"File{i}"]
        name = f"payload/file{i:03}.bin"
        size, digest = row.getint("Size"), row["SHA256"]
        if row["Source"] != name or not 0 < size <= 67108864 or not SHA256.fullmatch(digest):
            raise ValueError(f"invalid retail manifest entry: {name}")
        if (release / name).stat().st_size != size:
            raise ValueError(f"retail payload size mismatch: {name}")
        expected[name] = (size, digest.upper())
    with zipfile.ZipFile(output, "x", compression=zipfile.ZIP_DEFLATED, allowZip64=False) as archive:
        for name in expected:
            archive.write((release if name.startswith("payload/") else metadata) / name, name)
    if output.stat().st_size > 268435456:
        raise ValueError("retail offline archive exceeds the installer's 256 MiB limit")
    with zipfile.ZipFile(output) as archive:
        if archive.namelist() != list(expected):
            raise ValueError("retail offline archive has an invalid file list")
        for name, (size, digest) in expected.items():
            with archive.open(name) as stream:
                if (archive.getinfo(name).file_size != size or
                        hashlib.file_digest(stream, "sha256").hexdigest().upper() != digest):
                    raise ValueError(f"retail offline archive verification failed: {name}")


def package_signed_release(release, public_key, output):
    output.mkdir(parents=True, exist_ok=True)
    target = output / "UIX-Lite-Offline-Retail-5960.uixrestore"
    if target.exists():
        raise FileExistsError(target)
    with tempfile.TemporaryDirectory(dir=output) as work:
        # Snapshot the metadata so the verified bytes are the ones archived.
        staging = Path(work)
        for name in ("manifest.ini", "manifest.sig"):
            (staging / name).write_bytes((release / name).read_bytes())
        openssl("dgst", "-sha256", "-verify", public_key, "-signature",
                staging / "manifest.sig", staging / "manifest.ini")
        archive = staging / target.name
        write_offline_archive(release, archive, metadata=staging)
        archive.rename(target)
    print(f"Created {target}")


def build(archive_path, output, key, ownership, offline=False):
    if hash_file(archive_path) != ARCHIVE_HASH:
        raise ValueError("archive SHA-256 does not match the validated retail 5960 ZIP")
    validate_signing_key(key)
    if output.exists():
        raise ValueError(f"output already exists: {output}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive_path) as archive:
        entries = retail_entries(archive)
        retail = {"c:\\" + item.filename.lower().replace("/", "\\") for item in entries}
        removals = removal_entries(ownership, retail)
        with tempfile.TemporaryDirectory(dir=output.parent) as staging:
            tree = Path(staging) / output.name
            release = tree / "uix-lite" / "releases" / "retail-5960"
            (release / "payload").mkdir(parents=True)
            lines = ["[Restore]", "FormatVersion=1", "Product=Retail-5960",
                     "SignatureMode=RSASHA256", f"ArchiveSHA256={ARCHIVE_HASH}",
                     f"FileCount={len(entries)}", f"RemoveCount={len(removals)}",
                     f"PayloadBytes={sum(item.file_size for item in entries)}"]
            for index, item in enumerate(entries):
                src = f"payload/file{index:03}.bin"
                dest = "C:\\" + item.filename.replace("/", "\\")
                path = release / src
                with archive.open(item) as stream, path.open("wb") as target:
                    while chunk := stream.read(1024 * 1024):
                        target.write(chunk)
                digest = hash_file(path)
                dash = item.filename.casefold() == "xboxdash.xbe"
                if path.stat().st_size != item.file_size or (dash and digest != DASH_HASH):
                    raise ValueError(f"retail payload failed verification: {item.filename}")
                lines.extend(("", f"[File{index}]", f"Source={src}", f"Destination={dest}",
                              f"Size={item.file_size}", f"SHA256={digest}",
                              f"InstallOrder={100 if dash else 20}"))
            for index, (dest, policy, hashes) in enumerate(removals):
                lines.extend(("", f"[Remove{index}]", f"Destination={dest}", f"Policy={policy}",
                              "OwnedSHA256=" + ",".join(sorted(hashes))))
            manifest = ini_bytes(lines)
            (release / "manifest.ini").write_bytes(manifest)
            signature_path = release / "manifest.sig"
            signature_path.write_bytes(sign(key, manifest))
            public_key = Path(staging) / "public.pem"
            public_key.write_bytes(openssl("pkey", "-in", key, "-pubout"))
            openssl("dgst", "-sha256", "-verify", public_key, "-signature", signature_path,
                    release / "manifest.ini")
            if offline:
                write_offline_archive(release, tree / "UIX-Lite-Offline-Retail-5960.uixrestore")
            tree.rename(output)
    print(f"Created {output} with {len(entries)} retail payloads and {len(removals)} removal candidates")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--archive", type=Path, help="original verified 5960 ZIP")
    source.add_argument("--signed-release", type=Path, help="package an existing signed retail release directory")
    parser.add_argument("--public-key", type=Path, help="verify --signed-release with this key")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--signing-key", type=Path)
    parser.add_argument("--ownership-manifest", type=Path, action="append")
    parser.add_argument("--offline", action="store_true", help="also create UIX-Lite-Offline-Retail-5960.uixrestore")
    args = parser.parse_args()
    try:
        if args.signed_release:
            if not args.public_key or args.signing_key or args.ownership_manifest or args.offline:
                parser.error("--signed-release requires --public-key and produces only the offline archive")
            package_signed_release(args.signed_release, args.public_key, args.output)
        else:
            if not args.signing_key or not args.ownership_manifest or args.public_key:
                parser.error("--archive requires --signing-key and --ownership-manifest")
            build(args.archive, args.output, args.signing_key, args.ownership_manifest, args.offline)
    except (OSError, ValueError, KeyError, configparser.Error, zipfile.BadZipFile) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
