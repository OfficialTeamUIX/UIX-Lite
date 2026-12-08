"""Prepare a signed, per-file retail 5960 restore release."""
import argparse
import configparser
from pathlib import Path
import re
import stat
import tempfile
import zipfile

from build_teamuix_release import COMPONENT, FATX_RESERVED, hash_file, ini_bytes
from release_signing import openssl, sign, validate_signing_key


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


def build(archive_path, output, key, ownership):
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
            tree.rename(output)
    print(f"Created {output} with {len(entries)} retail payloads and {len(removals)} removal candidates")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--signing-key", type=Path, required=True)
    parser.add_argument("--ownership-manifest", type=Path, action="append", required=True)
    args = parser.parse_args()
    try:
        build(args.archive, args.output, args.signing_key, args.ownership_manifest)
    except (OSError, ValueError, KeyError, configparser.Error, zipfile.BadZipFile) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
