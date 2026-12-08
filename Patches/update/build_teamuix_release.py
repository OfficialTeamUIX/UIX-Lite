"""Create a fresh, upload-ready UIX Lite testing release from a C/E tree."""
import argparse
import configparser
from datetime import date, datetime
import hashlib
from pathlib import Path
import re
import shutil
import zipfile
from release_signing import sign, validate_signing_key


COMPONENT = re.compile(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,41}\Z")
TOKEN = re.compile(r"[a-z0-9][a-z0-9.-]{0,31}\Z")
FATX_RESERVED = {"con", "prn", "aux", "nul", *(f"com{i}" for i in range(1, 10)),
                 *(f"lpt{i}" for i in range(1, 10))}


def hash_file(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest().upper()


def ini_bytes(lines):
    return ("\r\n".join(lines) + "\r\n").encode("ascii")


def signature_placeholder(data):
    return ini_bytes(["UNSIGNED-TEST", "Algorithm=NONE",
                      "ContentSHA256=" + hashlib.sha256(data).hexdigest().upper()])


def entry_policy(parts):
    lower = tuple(part.lower() for part in parts)
    if lower == ("c", "xboxdash.xbe"):
        return "Dashboard", "Replace", 100
    if lower == ("c", "xodash", "xonlinedash.xbe"):
        return "XOnline", "Replace", 80
    if lower == ("c", "xodash", "update.xbe"):
        return "Updater", "Replace", 90
    if len(parts) == 3 and lower[:2] == ("c", "xboxdashdata.185ead00") and lower[-1].endswith(".xip"):
        return "Dashboard", "Replace", 20
    if lower[:4] == ("e", "tdata", "fffe0000", "uixlite"):
        tail = lower[4:]
        if tail in (("xlate.ini",), ("skins", "stock", "stock.ini")):
            return "Configuration", "Replace", 10
        if tail == ("config.ini",) or (len(tail) >= 3 and tail[0] == "skins"):
            return "Configuration", "IfMissing", 10
    raise ValueError("unsupported release destination: " + "/".join(parts))


def collect(source, preserve_stock_ini=False):
    seen = set()
    entries = []
    for path in sorted(source.rglob("*"), key=lambda p: p.relative_to(source).as_posix().casefold()):
        parts = path.relative_to(source).parts
        if parts[0] not in ("C", "E"):
            continue
        if path.is_symlink() or path.is_junction():
            raise ValueError(f"linked input is not supported: {path}")
        if not path.is_file():
            continue
        if (len(parts) == 3 and
                tuple(part.casefold() for part in parts[:2]) == ("c", "xboxdashdata.185ead00") and
                parts[2].casefold() in {"update.xip", "toolbox.xip"}):
            with path.open("rb") as stream:
                if stream.read(4) == b"XBEH":
                    continue
        if any(not COMPONENT.fullmatch(p) or p.endswith(".") or
               p.split(".")[0].casefold() in FATX_RESERVED for p in parts):
            raise ValueError(f"unsafe or unsupported filename: {path}")
        key = "/".join(parts).casefold()
        if key in seen:
            raise ValueError(f"case-insensitive destination collision: {path}")
        seen.add(key)
        component, policy, order = entry_policy(parts)
        if preserve_stock_ini and key == "e/tdata/fffe0000/uixlite/skins/stock/stock.ini":
            policy = "IfMissing"
        size = path.stat().st_size
        if not 0 < size <= 67108864:
            raise ValueError(f"file size is outside the updater's test limits: {path}")
        entries.append((path, parts, component, policy, order))
    if "c/xboxdash.xbe" not in seen:
        raise ValueError("source must include C/xboxdash.xbe")
    if len(entries) > 61:
        raise ValueError("test package exceeds the updater's archive entry limit")
    return entries


def zip_entry(archive, name, source, timestamp, method):
    info = zipfile.ZipInfo(name, timestamp)
    info.compress_type = method
    info.external_attr = 0o100644 << 16
    if isinstance(source, bytes):
        archive.writestr(info, source)
    else:
        with source.open("rb") as stream, archive.open(info, "w") as member:
            shutil.copyfileobj(stream, member)


def build(args):
    source = args.source.resolve(strict=True)
    if not source.is_dir():
        raise ValueError("source must be a directory")
    output = args.output.resolve()
    if output.exists():
        raise ValueError(f"output already exists; choose a new folder: {output}")
    if output.is_relative_to(source) or source.is_relative_to(output):
        raise ValueError("source and output must be separate trees")
    if not TOKEN.fullmatch(args.version) or ".." in args.version or args.version.endswith("."):
        raise ValueError("version must be a lowercase release token, e.g. 0.7-testing")
    if not TOKEN.fullmatch(args.channel) or ".." in args.channel or args.channel.endswith("."):
        raise ValueError("invalid channel name")
    if args.channel == "stable" and not args.signing_key:
        raise ValueError("stable releases require a signing key")
    scope = "false" if args.channel == "stable" else "true"
    mode = "RSASHA256" if args.signing_key else "UnsignedTest"
    if args.signing_key:
        validate_signing_key(args.signing_key)
    def signature(data):
        return sign(args.signing_key, data) if args.signing_key else signature_placeholder(data)
    release_date = datetime.strptime(args.build_date, "%y%m%d")
    if release_date.strftime("%y%m%d") != args.build_date or release_date.year < 2000:
        raise ValueError("use a YYMMDD build date between 2000 and 2068")
    notes = args.notes.read_bytes() if args.notes else (
        f"UIX Lite {args.version}\r\nChannel: {args.channel}. Signature mode: {mode}.\r\n".encode("ascii")
    )
    entries = collect(source, args.preserve_stock_ini)
    release_rel = f"releases/{args.version}"
    root = output / "uix-lite"
    release = root / release_rel
    channel = root / "channels"
    package_name = f"UIX-Lite-{args.version if args.version.startswith('v') else 'v' + args.version}.uixupdate"
    output.mkdir(parents=True, exist_ok=False)
    release.mkdir(parents=True)
    channel.mkdir()
    lines = ["[Update]", "FormatVersion=1", "Product=UIX-Lite", f"Version={args.version}",
             f"BuildDate={args.build_date}", f"MinimumUpdaterVersion={args.minimum_updater}",
             f"TestOnly={scope}", f"SignatureMode={mode}", f"FileCount={len(entries)}"]
    if args.channel in ("stable", "testing"):
        lines.append(f"Channel={args.channel}")
    files = []
    for index, (src, parts, component, policy, order) in enumerate(entries):
        name = "/".join(("payload", *parts))
        target = release.joinpath("payload", *parts)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, target)
        size, digest = target.stat().st_size, hash_file(target)
        if not 0 < size <= 67108864:
            raise ValueError(f"input changed size during build: {src}")
        destination = parts[0] + ":\\" + "\\".join(parts[1:])
        lines.extend(("", f"[File{index}]", "Source=" + name.replace("/", "\\"),
                      f"Destination={destination}", f"Size={size}", f"SHA256={digest}",
                      f"Component={component}", f"Policy={policy}", f"InstallOrder={order}",
                      "Required=true"))
        files.append((name, target, size, digest))
    manifest = ini_bytes(lines)
    if len(manifest) >= 12288 or sum(row[2] for row in files) + len(manifest) + len(notes) > 67108864:
        raise ValueError("release exceeds the updater's test size limits")
    sig = signature(manifest)
    (release / "manifest.ini").write_bytes(manifest)
    (release / "manifest.sig").write_bytes(sig)
    (release / "release-notes.txt").write_bytes(notes)
    timestamp = (release_date.year, release_date.month, release_date.day, 0, 0, 0)
    offline_only = getattr(args, "offline_only", False)
    package = (output if offline_only else release) / package_name
    with zipfile.ZipFile(package, "w", allowZip64=False) as archive:
        zip_entry(archive, "manifest.ini", manifest, timestamp, zipfile.ZIP_DEFLATED)
        zip_entry(archive, "manifest.sig", sig, timestamp, zipfile.ZIP_DEFLATED)
        for name, path, _, _ in files:
            method = zipfile.ZIP_STORED if path.suffix.lower() == ".xip" else zipfile.ZIP_DEFLATED
            zip_entry(archive, name, path, timestamp, method)
    with zipfile.ZipFile(package) as archive:
        if archive.read("manifest.ini") != manifest or archive.testzip() is not None:
            raise ValueError("generated package failed ZIP verification")
        for name, _, size, digest in files:
            with archive.open(name) as stream:
                if archive.getinfo(name).file_size != size or hashlib.file_digest(stream, "sha256").hexdigest().upper() != digest:
                    raise ValueError(f"package verification failed: {name}")
        if package.stat().st_size - archive.start_dir > 8192 or package.stat().st_size > 67108864:
            raise ValueError("package exceeds the updater's test ZIP limits")
    descriptor = ini_bytes([
        "[Channel]", "FormatVersion=1", f"Channel={args.channel}", f"Version={args.version}",
        f"BuildDate={args.build_date}", f"MinimumUpdaterVersion={args.minimum_updater}",
        f"TestOnly={scope}", f"SignatureMode={mode}",
        *([] if offline_only else [f"PackageURL={release_rel}/{package_name}",
                                   f"PackageSize={package.stat().st_size}", f"PackageSHA256={hash_file(package)}"]),
        f"ManifestURL={release_rel}/manifest.ini", f"ManifestSignatureURL={release_rel}/manifest.sig",
        f"ManifestSize={len(manifest)}", f"ManifestSHA256={hashlib.sha256(manifest).hexdigest().upper()}",
        f"ReleaseNotesURL={release_rel}/release-notes.txt",
    ])
    (channel / f"{args.channel}.ini").write_bytes(descriptor)
    (channel / f"{args.channel}.sig").write_bytes(signature(descriptor))
    (output / "README-UPLOAD.txt").write_bytes(ini_bytes([
        f"UIX Lite {args.channel} release. Signature mode: {mode}.", "",
        f"Upload uix-lite/{release_rel}/ first, including payload/.",
        f"Upload uix-lite/channels/{args.channel}.ini and {args.channel}.sig last.",
        "Keep the signing key off the server." if args.signing_key else
        "The unsigned updater test binary must pin the manifest digest below.",
        f"ManifestSize={len(manifest)}", f"ManifestSHA256={hashlib.sha256(manifest).hexdigest().upper()}",
    ]))
    print(f"Created {release}")
    print(f"{len(files)} payload files; {package.stat().st_size:,} package bytes")
    print(f"Manifest SHA-256: {hashlib.sha256(manifest).hexdigest().upper()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path, help="directory containing C and E")
    parser.add_argument("--output", required=True, type=Path, help="new upload-tree directory")
    parser.add_argument("--version", required=True)
    parser.add_argument("--build-date", default=date.today().strftime("%y%m%d"))
    parser.add_argument("--notes", type=Path)
    parser.add_argument("--minimum-updater", type=int, default=1)
    parser.add_argument("--channel", default="testing")
    parser.add_argument("--preserve-stock-ini", action="store_true",
                        help="keep existing Stock.ini while distributing a compatible updater")
    parser.add_argument("--signing-key", type=Path, help="private RSA-2048 key for a signed test release")
    args = parser.parse_args()
    if not 1 <= args.minimum_updater <= 65535:
        parser.error("--minimum-updater must be between 1 and 65535")
    try:
        build(args)
    except (OSError, ValueError, configparser.Error) as exc:
        parser.exit(1, f"{exc}\n")


if __name__ == "__main__":
    main()
