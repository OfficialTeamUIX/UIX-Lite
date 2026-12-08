"""Stage and verify signed TeamUIX releases from an already built C/E tree."""
from argparse import Namespace
from datetime import datetime
from pathlib import Path
import re
import shutil
import struct
from tempfile import TemporaryDirectory

from build_offline_installer import build as build_offline
from build_teamuix_release import build, collect
from release_signing import openssl

DEFAULT_XIP = Path("C/xboxdashdata.185ead00/default.xip")
UPDATER = Path("C/xodash/update.xbe")


def stamp_default_xip(path, date, channel):
    """Update only the embedded build markers, preserving all archive offsets."""
    archive = bytearray(path.read_bytes())
    magic, data, count, names, size = struct.unpack_from("<IIHHI", archive)
    names_base = 16 + 16 * count + 4 * names
    if magic != 0x30504958 or not names_base <= data or data + size != len(archive):
        raise ValueError("Invalid default.xip archive")
    for i in range(names):
        index, offset = struct.unpack_from("<HH", archive, 16 + 16 * count + 4 * i)
        start = names_base + offset
        end = archive.index(0, start, data)
        if archive[start:end].lower() == b"default.xap":
            break
    else:
        raise ValueError("default.xip does not contain default.xap")
    if index >= count:
        raise ValueError("Invalid default.xap archive entry")
    offset, length = struct.unpack_from("<II", archive, 16 + 16 * index)
    if offset + length > size:
        raise ValueError("Invalid default.xap length")
    script = bytes(archive[data + offset:data + offset + length])
    versions = re.findall(rb'version\.SetValue\("version",\s*"([0-9]+\.[0-9]+)\."\s*\+\s*sBuildDate\)', script)
    if len(versions) != 1:
        raise ValueError("Could not determine the release version from default.xap.")
    edits = (
        (rb'(?m)^[ \t]*sBuildDate[ \t]*=[ \t]*"([0-9]{6})"[ \t]*;', date.encode("ascii")),
        (rb'(?m)^[ \t]*sBuildChannel[ \t]*=[ \t]*("stable"[ \t]*|"testing"[ \t]*);',
         b'"' + channel.encode("ascii") + b'"'),
    )
    updated = bytearray(script)
    for pattern, value in edits:
        matches = list(re.finditer(pattern, script))
        if len(matches) != 1:
            raise ValueError("Expected one date and one channel assignment in default.xap.")
        start, end = matches[0].span(1)
        if len(value) > end - start:
            # A Stable assignment from source may have one space before the equals sign.
            # Rewrite the whole assignment at the same length to reuse that space.
            start, end = matches[0].span()
            indent = len(script[start:end]) - len(script[start:end].lstrip(b" \t"))
            replacement = script[start:start + indent] + b"sBuildChannel=" + value + b";"
            if len(replacement) > end - start:
                raise ValueError("The build channel assignment has no room for Testing.")
            updated[start:end] = replacement.ljust(end - start)
        else:
            updated[start:end] = value.ljust(end - start)
    archive[data + offset:data + offset + length] = updated
    path.write_bytes(archive)
    return versions[0].decode("ascii")


def build_releases(source, destination, signing_key, public_key, build_date, channels,
                   notes=None, progress=lambda message: None):
    """Publish no files remotely. Expose local output only after verification."""
    if datetime.strptime(build_date, "%y%m%d").strftime("%y%m%d") != build_date:
        raise ValueError("Enter the build date as YYMMDD.")
    channels = tuple(channels)
    if not channels or len(set(channels)) != len(channels) or set(channels) - {"stable", "testing"}:
        raise ValueError("Choose Stable, Testing, or both.")
    source, destination = Path(source).resolve(strict=True), Path(destination).resolve()
    signing_key = Path(signing_key).resolve(strict=True)
    public_key = Path(public_key).resolve(strict=True)
    notes = Path(notes).resolve(strict=True) if notes else None
    if not source.is_dir() or not (source / "C").is_dir() or not (source / "E").is_dir():
        raise ValueError("Choose a built payload folder containing C and E.")
    if destination.exists() or destination.is_relative_to(source):
        raise ValueError("Choose a new output folder outside the source folder.")
    if openssl("pkey", "-in", signing_key, "-pubout", "-outform", "DER") != openssl(
            "pkey", "-pubin", "-in", public_key, "-outform", "DER"):
        raise ValueError("The signing key and verification key do not match.")
    for key in (signing_key, public_key):
        if key.is_relative_to(source):
            raise ValueError("Keep signing and verification keys outside the payload folder.")
    entries = collect(source)
    paths = {Path(*parts) for _, parts, _, _, _ in entries}
    if not {DEFAULT_XIP, UPDATER, Path("C/xodash/xonlinedash.xbe")} <= paths:
        raise ValueError("The payload requires default.xip, update.xbe, and xonlinedash.xbe.")
    entries = [row for row in entries if row[0].name.lower() != "config.ini"]

    destination.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix=".uix-release-", dir=destination.parent) as temp:
        work = Path(temp)
        stage = work / "result"
        stage.mkdir()
        releases = []
        for channel in channels:
            progress(f"Building and signing {channel.capitalize()}...")
            payload = work / (channel + "-input")
            for path, parts, _, _, _ in entries:
                target = payload.joinpath(*parts)
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(path, target)
            version = f"v{stamp_default_xip(payload / DEFAULT_XIP, build_date, channel)}.{build_date}-{channel}"
            out = stage / channel
            upload = out / "upload"
            build(Namespace(source=payload, output=upload, version=version, channel=channel,
                            signing_key=signing_key, build_date=build_date, notes=notes,
                            minimum_updater=1, preserve_stock_ini=False, offline_only=True))
            base = upload / "uix-lite"
            descriptor = base / "channels" / (channel + ".ini")
            openssl("dgst", "-sha256", "-verify", public_key, "-signature",
                    descriptor.with_suffix(".sig"), descriptor)
            package = upload / f"UIX-Lite-{version}.uixupdate"
            build_offline(payload / UPDATER, base / "releases" / version, public_key,
                          out / f"UIX-Lite-Offline-{version}.zip", archive_path=package)
            package.unlink()
            releases.append(version)
        if destination.exists():
            raise FileExistsError(f"Output already exists: {destination}")
        stage.rename(destination)
    return releases
