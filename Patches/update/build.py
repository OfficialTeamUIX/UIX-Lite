import argparse
import configparser
import hashlib
import json
import pathlib
import re
import struct
import subprocess
import shutil
import tempfile
import sys
import zipfile

HERE = pathlib.Path(__file__).resolve().parent
from helpers.release_signing import openssl, rsa_modulus
from helpers.installer_strings import COMPLETION, KEYS, RECOVERY, REPAIR, STRINGS, UPDATE_CONFIRMATION
from build_retail_5960_release import ARCHIVE_HASH, DASH_HASH, ROOT_DIRS, ROOT_FILES, RETAIL_COMPONENT, SHA256
SOURCE = HERE / "src"
RETAIL = HERE.parent / "update.xbe"
OUTPUT = HERE / "update_uixdownload_xtl.xbe"
CODE_VA = 0x235000
EXPECTED_SHA256 = "7afc6a94ff065f321f50cb40ba7023766cad4f6de46af96fba85170192a79e36"


VXP_MAGIC = b"UXUPVXP1"
VXP_MAX_SIZE = 8 * 1024 * 1024
VXP_RETAIL_HASH = bytes.fromhex(EXPECTED_SHA256)
DEFAULT_VXP = HERE / "bin" / "update-uixlite.vxp"


def align(value, boundary):
    return (value + boundary - 1) & ~(boundary - 1)


def brand_updater_messages(data, table_off, recovery=False, retail_prompt=None):
    keys = ("AUTOUPDATE", "UPDATE_ASK_PERMISSION", "UPDATE_COPY", "UPDATE_DONE",
            "UPDATE_ERROR", "UPDATE_REQUIRED_REBOOT", "ERR_NOT_CONNECTED")
    entries = []
    for index in range(11, 20):
        entry = table_off + index * 0x38
        raw, size = struct.unpack_from("<II", data, entry + 12)
        # Keep section sizes and every resource's file offset unchanged.
        for key in keys:
            prefix = (key + '="').encode("utf-16le")
            start = data.find(prefix, raw, raw + size)
            if start < 0:
                continue
            start += len(prefix)
            end = start
            while end + 2 <= raw + size and data[end:end+2] != b'"\0':
                end += 2
            if end + 2 > raw + size:
                raise SystemExit(f"unterminated updater message: {key}")
            original = data[start:end].decode("utf-16le")
            branded = re.sub(r"xbox live", "TeamUIX", original, flags=re.IGNORECASE)
            branded = branded.replace("www.xbox.com/dashupdate", "TeamUIX.net")
            if index == 11 and key == "UPDATE_ASK_PERMISSION":
                branded = retail_prompt or ("Restore the previous UIX Lite dashboard from the verified backup?"
                           if recovery else "Do you want to install or update the UIX Lite dashboard?")
            if branded != original:
                encoded = branded.encode("utf-16le")
                if len(encoded) > end - start:
                    raise SystemExit(f"updated message exceeds its slot: {key}")
                data[start:end] = encoded + b" \0" * ((end - start - len(encoded)) // 2)
                entries.append(entry)
    return set(entries)


def prepare_selective_release(release, build_dir, apply_plan=False, signed=False):
    manifest = (release / "manifest.ini").read_bytes()
    config = configparser.ConfigParser(interpolation=None)
    config.read_string(manifest.decode("ascii"))
    info = config["Update"]
    version = info["Version"]
    count = info.getint("FileCount")
    if (not re.fullmatch(r"[a-z0-9][a-z0-9.-]{0,31}", version) or ".." in version or
        version.endswith(".") or release.name != version or
        info["Product"] != "UIX-Lite" or info["FormatVersion"] != "1" or
        info["TestOnly"] != "true" or info["SignatureMode"] != ("RSASHA256" if signed else "UnsignedTest") or
        not 1 <= count <= 61 or not 0 < len(manifest) <= 12288):
        raise SystemExit("unsupported testing release manifest")
    if any(f"File{i}" not in config for i in range(count)):
        raise SystemExit("release manifest has missing file entries")
    prefix = f"releases/{version}/"
    digest = hashlib.sha256(manifest).hexdigest()
    (build_dir / "selective_release.h").write_text(
        f'#define UIX_RELEASE_PREFIX "{prefix}"\n'
        f'#define UIX_MANIFEST_SIZE {len(manifest)}u\n'
        f'#define UIX_MANIFEST_SHA256 "{digest}"\n'
        f'#define UIX_MANIFEST_COUNT {count}u\n',
        encoding="ascii")
    if apply_plan:
        rows, seen = [], set()
        for index in range(count):
            item = config[f"File{index}"]
            destination, file_digest = item["Destination"], item["SHA256"]
            policy, order, size = item["Policy"], item.getint("InstallOrder"), item.getint("Size")
            if not re.fullmatch(r"[CE]:\\[A-Za-z0-9_.\\-]+", destination):
                raise SystemExit(f"unsupported apply destination: {destination}")
            parts = destination[3:].split("\\")
            if any(not part or part.endswith(".") or len(part) > 42 for part in parts):
                raise SystemExit(f"invalid apply destination: {destination}")
            lower = destination.lower()
            if lower in seen or not re.fullmatch(r"[0-9a-fA-F]{64}", file_digest) or not 0 < size <= 67108864:
                raise SystemExit(f"invalid manifest entry: {destination}")
            expected = (
                ("Replace", 100) if lower == "c:\\xboxdash.xbe" else
                ("Replace", 80) if lower == "c:\\xodash\\xonlinedash.xbe" else
                ("Replace", 90) if lower == "c:\\xodash\\update.xbe" else
                ("Replace", 20) if re.fullmatch(r"c:\\xboxdashdata\.185ead00\\[^\\]+\.xip", lower) else
                ("Replace", 10) if lower == "e:\\tdata\\fffe0000\\uixlite\\xlate.ini" or
                (policy == "Replace" and
                 lower == "e:\\tdata\\fffe0000\\uixlite\\skins\\stock\\stock.ini") else
                ("IfMissing", 10) if lower == "e:\\tdata\\fffe0000\\uixlite\\config.ini" or
                lower.startswith("e:\\tdata\\fffe0000\\uixlite\\skins\\") else None
            )
            if expected != (policy, order):
                raise SystemExit(f"unsupported apply policy: {destination}")
            seen.add(lower)
            escaped = destination.replace("\\", "\\\\")
            rows.append(f'    {{"{escaped}", "{file_digest.lower()}", {size}u, {order}u, {int(policy == "IfMissing")}}},')
        (build_dir / "apply_release.h").write_text("\n".join(rows) + "\n", encoding="ascii")
    print(f"Selective release: {version}, {count} files, manifest SHA-256 {digest}")


def prepare_retail_restore(release, key, port):
    manifest = release / "manifest.ini"
    raw = manifest.read_bytes()
    signature = release / "manifest.sig"
    openssl("dgst", "-sha256", "-verify", key, "-signature", signature, manifest)
    signature_bytes = signature.read_bytes()
    if len(signature_bytes) != 256:
        raise ValueError("expected an RSA-2048 retail manifest signature")
    signature_digest = hashlib.sha256(signature_bytes).hexdigest()
    cfg = configparser.ConfigParser(interpolation=None)
    cfg.read_string(raw.decode("ascii"))
    meta = cfg["Restore"]
    if (len(raw) > 65536 or meta["Product"] != "Retail-5960" or
            meta["FormatVersion"] != "1" or meta["SignatureMode"] != "RSASHA256" or
            meta["ArchiveSHA256"] != ARCHIVE_HASH):
        raise ValueError("unsupported retail restore manifest")
    count, removals = meta.getint("FileCount"), meta.getint("RemoveCount")
    if not 0 < count <= 256 or not 0 <= removals <= 100:
        raise ValueError("retail restore manifest exceeds transaction slot capacity")
    writes, deletes, seen = [], [], set()
    for index in range(count + removals):
        remove = index >= count
        row = cfg[f"Remove{index-count}" if remove else f"File{index}"]
        dest = row["Destination"]
        path = dest[3:].lower().split("\\")
        d = dest.lower()
        if dest[:3] not in ("C:\\", "E:\\") or d in seen or len(dest) > 150 or any(
                not RETAIL_COMPONENT.fullmatch(p) or p.endswith((".", " ")) for p in path):
            raise ValueError(f"unsafe or duplicate restore destination: {dest}")
        seen.add(d)
        if remove:
            if not ((len(path) == 2 and d.startswith("c:\\xboxdashdata.185ead00\\") and d.endswith(".xip")) or
                    d.startswith("e:\\tdata\\fffe0000\\uixlite\\")):
                raise ValueError(f"unsupported removal: {dest}")
            policy, hashes = row["Policy"], row["OwnedSHA256"].lower().split(",")
            if policy not in ("Owned", "OptionalSettings") or not all(SHA256.fullmatch(h) for h in hashes):
                raise ValueError(f"invalid ownership record: {dest}")
            deletes.append((dest, ",".join(hashes), 0, 2 if policy == "OptionalSettings" else 1))
        else:
            size, digest = row.getint("Size"), row["SHA256"]
            dash = d == "c:\\xboxdash.xbe"
            if (dest[0] != "C" or not (path[0] in ROOT_FILES if len(path) == 1 else path[0] in ROOT_DIRS) or
                    row["Source"] != f"payload/file{index:03}.bin" or not 0 < size <= 67108864 or
                    not SHA256.fullmatch(digest) or dash != (index == count - 1) or
                    row.getint("InstallOrder") != (100 if dash else 20) or (dash and digest != DASH_HASH)):
                raise ValueError(f"unsupported retail payload: {dest}")
            writes.append((dest, digest.lower(), size, 0))
    # Deletions are first, and xboxdash.xbe is last. The download index is
    # the transaction index minus the number of removal candidates.
    digest = hashlib.sha256(raw).hexdigest()
    rows = [f'    {{{json.dumps(dest)}, {json.dumps(hashes)}, {size}u, {policy}}},'
            for dest, hashes, size, policy in deletes + writes]
    (port / "retail_restore_release.h").write_text(
        f'#define RETAIL_MANIFEST_SIZE {len(raw)}u\n#define RETAIL_MANIFEST_HASH "{digest}"\n'
        f'#define RETAIL_MANIFEST_SIG_HASH "{signature_digest}"\n'
        f'#define RETAIL_REMOVE_COUNT {removals}u\n'
        "static const RetailSpec retail_specs[] = {\n" +
        "\n".join(rows) + "\n};\n", encoding="ascii")


def add_installer_translations(data, table_off, base):
    """Use space from comments while keeping section offsets and sizes fixed."""
    changed = set()
    for index, (language, (menu, install, restore, question, buttons)) in enumerate(STRINGS.items(), 11):
        entry = table_off + index * 0x38
        raw, size, name = struct.unpack_from("<III", data, entry + 12)
        name_start = name - base
        expected_name = (language + "Xlate\0").encode("ascii")
        if data[name_start:name_start + len(expected_name)] != expected_name:
            raise SystemExit(f"unexpected Xlate section: {language}")
        top = data[raw:raw + size].decode("utf-16")
        header, remainder = top.split("\r\n", 1)
        comments, strings = remainder.split('; Global Strings', 1)
        if not header.startswith("[Strings]") or any(
                line.strip() and not line.lstrip().startswith(";") for line in comments.splitlines()):
            raise SystemExit(f"unexpected Xlate preamble: {language}")

        title, first, second, instruction = menu
        menu_value = f"{title}||1. {first}|2. {second}|||{instruction}"
        paragraph = "||"
        values = (menu_value, install + paragraph + question, restore + paragraph + question,
                  *buttons, *COMPLETION[language], *RECOVERY[language], *REPAIR[language],
                  UPDATE_CONFIRMATION[language] + paragraph + question)
        if len(values) != len(KEYS):
            raise SystemExit(f"missing installer translation: {language}")
        added = "".join(f'{key}="{value}"\r\n' for key, value in zip(KEYS, values)).encode("utf-16le")
        spare = len(comments.encode("utf-16le"))
        retained = []
        for line in ('; Global Strings' + strings).splitlines(keepends=True):
            encoded = line.encode("utf-16le")
            if spare < len(added) + 6 and line.lstrip().startswith(";"):
                spare += len(encoded)
            else:
                retained.append(encoded)
        start = raw + 2 + len((header + "\r\n").encode("utf-16le"))
        if len(added) + 6 > spare:
            raise SystemExit(f"installer messages exceed Xlate comment space: {language}")
        padding = b";\0" + b" \0" * ((spare - len(added) - 6) // 2) + b"\r\0\n\0"
        payload = added + padding + b"".join(retained)
        if len(payload) != raw + size - start:
            raise SystemExit(f"installer messages changed Xlate section size: {language}")
        data[start:raw + size] = payload
        changed.add(entry)
    return changed


def build(argv=None, prog=None):
    parser = argparse.ArgumentParser(prog=prog, description="Patch a retail 5960 updater into the UIX Lite Installer.")
    parser.add_argument("--input", type=pathlib.Path, default=RETAIL, help="retail update.xbe (default: ../update.xbe)")
    parser.add_argument("--diagnostic", action="store_true",
                        help="use explicit build switches for a diagnostic fixture")
    parser.add_argument("--separate-section", action="store_true")
    parser.add_argument("--selective", action="store_true")
    parser.add_argument("--release-dir", type=pathlib.Path, help="generated versioned release directory")
    parser.add_argument("--signed-key", type=pathlib.Path, help="trusted RSA-2048 public key (PEM)")
    parser.add_argument("--signed-channel", help="override config.ini for a signed diagnostic fixture")
    parser.add_argument("--signed-apply", type=pathlib.Path, help="pin a signed release and enable transactional apply")
    parser.add_argument("--signed-recovery", action="store_true", help="direct-launch recovery for the pinned signed release")
    parser.add_argument("--signed-apply-disc", action="store_true", help="allow a direct disc launch for the signed apply diagnostic")
    parser.add_argument("--installer", "--installer-test", dest="installer_test", action="store_true",
                        help="standalone install and interrupted-update recovery (default in release builds)")
    parser.add_argument("--trusted-installer", action="store_true",
                        help="standalone installer trusts the signing key, with no embedded release manifest")
    parser.add_argument("--recovery-ftp-probe", action="store_true", help="enable the standalone recovery FTP test server")
    parser.add_argument("--output", type=pathlib.Path, help="output XBE path")
    parser.add_argument("--ambient", action="store_true")
    parser.add_argument("--shell-waver", action="store_true", help="animate the cellwall shell")
    video = parser.add_mutually_exclusive_group()
    video.add_argument("--video720p", dest="video720p", action="store_true",
                       help="enable 720p when the console supports it (default)")
    video.add_argument("--no-video720p", dest="video720p", action="store_false",
                       help="omit the 720p patch")
    parser.set_defaults(video720p=True)
    parser.add_argument("--prepare-apply", action="store_true")
    parser.add_argument("--apply-test", action="store_true")
    parser.add_argument("--apply-plan", action="store_true")
    parser.add_argument("--self-replace-test", action="store_true",
                        help="disposable-disk test: replace the running updater with retail")
    parser.add_argument("--self-replace-interrupt", action="store_true",
                        help="stop after verified replacement, before commit")
    parser.add_argument("--self-replace-recovery", action="store_true",
                        help="build a directly launched rollback diagnostic")
    parser.add_argument("--retail-restore", type=pathlib.Path, help="signed retail-5960 release directory")
    parser.add_argument("--with-retail-restore", type=pathlib.Path, help="signed 5960 manifest directory (release default: retail-5960 beside build.py)")
    parser.add_argument("--retail-key", type=pathlib.Path, help="public key for the signed retail 5960 manifest")
    parser.add_argument("--retail-recovery", action="store_true")
    parser.add_argument("--retail-interrupt-after-updater", action="store_true")
    parser.add_argument("--interrupt-after-files", type=int, help="pause after this many verified replacements")
    parser.add_argument("--interrupt-after", choices=("skin", "dashboard"))
    parser.add_argument("--recovery", action="store_true")
    parser.add_argument("--rescue-missing-dashboard", action="store_true")
    args = parser.parse_args(argv)
    diagnostic = any((
        args.diagnostic, args.release_dir, args.signed_channel, args.signed_apply,
        args.signed_recovery, args.signed_apply_disc, args.recovery_ftp_probe,
        args.prepare_apply, args.apply_test, args.apply_plan, args.self_replace_test,
        args.self_replace_interrupt, args.self_replace_recovery, args.retail_restore,
        args.retail_recovery, args.retail_interrupt_after_updater,
        args.interrupt_after_files is not None, args.interrupt_after, args.recovery,
        args.rescue_missing_dashboard,
    ))
    if not diagnostic:
        if not args.signed_key or not args.retail_key:
            parser.error("release builds require --signed-key and --retail-key")
        args.installer_test = args.trusted_installer = True
        args.selective = args.separate_section = True
        args.ambient = args.shell_waver = True
        args.with_retail_restore = args.with_retail_restore or HERE / "retail-5960"
        args.output = args.output or pathlib.Path("update-patched.xbe")
        if not all((args.with_retail_restore / name).is_file()
                   for name in ("manifest.ini", "manifest.sig")):
            parser.error(f"signed retail manifest missing in {args.with_retail_restore}; "
                         "use --with-retail-restore to select its directory")
    retail = args.input
    separate = args.separate_section
    output = HERE / "update_uixplan.xbe" if separate else OUTPUT
    if args.selective:
        output = HERE / "update_uixdelta.xbe"
    if args.ambient:
        output = output.with_name(output.stem + "_audio.xbe")
    if args.output:
        output = args.output
    if args.release_dir and not args.selective:
        parser.error("--release-dir requires --selective")
    if args.signed_key and not args.retail_restore and (
            not args.selective or args.release_dir or args.prepare_apply or args.apply_test):
        parser.error("--signed-key requires the staging-only --selective build without --release-dir")
    if args.signed_channel and (not args.signed_key or
                            not re.fullmatch(r"[a-z0-9][a-z0-9.-]{0,31}", args.signed_channel) or
                            ".." in args.signed_channel or args.signed_channel.endswith(".")):
        parser.error("invalid signed channel")
    if args.signed_apply and (not args.signed_key or not args.selective or not separate or
                             not args.output or args.signed_channel or args.retail_restore):
        parser.error("--signed-apply requires --signed-key, --selective, --separate-section and --output")
    if args.trusted_installer and (not args.installer_test or not args.signed_key or not args.selective or
                                   not separate or not args.output or args.signed_apply or args.retail_restore):
        parser.error("--trusted-installer requires --installer-test, --signed-key, --selective, --separate-section and --output")
    if args.signed_recovery and not args.signed_apply:
        parser.error("--signed-recovery requires --signed-apply")
    if args.signed_apply_disc and (not args.signed_apply or args.signed_recovery):
        parser.error("--signed-apply-disc requires --signed-apply without --signed-recovery")
    if args.installer_test and (not (args.signed_apply or args.trusted_installer) or args.signed_apply_disc or args.signed_recovery or
                                args.interrupt_after_files is not None):
        parser.error("--installer-test requires a normal --signed-apply build")
    if args.recovery_ftp_probe and not args.installer_test:
        parser.error("--recovery-ftp-probe requires --installer-test")
    if bool(args.with_retail_restore) != bool(args.retail_key) or (
            args.with_retail_restore and not args.installer_test):
        parser.error("--with-retail-restore and --retail-key require --installer-test and each other")
    if args.prepare_apply and not args.selective:
        parser.error("--prepare-apply requires --selective")
    if args.apply_test and (not args.selective or args.prepare_apply or not args.output or not args.release_dir):
        parser.error("--apply-test requires --selective, --output and --release-dir, without --prepare-apply")
    if args.interrupt_after and not args.apply_test:
        parser.error("--interrupt-after requires --apply-test")
    if args.recovery and (not args.apply_test or args.interrupt_after):
        parser.error("--recovery requires --apply-test without --interrupt-after")
    if args.rescue_missing_dashboard and (not args.recovery or not args.apply_plan):
        parser.error("--rescue-missing-dashboard requires --recovery and --apply-plan")
    if args.apply_plan and (not args.apply_test or args.interrupt_after):
        parser.error("--apply-plan requires --apply-test without --interrupt-after")
    if args.self_replace_test and (not separate or not args.output or args.selective or
                                  args.apply_test or args.prepare_apply or args.signed_key):
        parser.error("--self-replace-test requires --separate-section and --output")
    if (args.self_replace_interrupt or args.self_replace_recovery) and (
            not args.self_replace_test or
            (args.self_replace_interrupt and args.self_replace_recovery)):
        parser.error("select one self-replacement variant with --self-replace-test")
    if args.retail_restore and (not separate or not args.output or not args.signed_key or
                                args.selective or args.apply_test or args.self_replace_test or
                                args.prepare_apply or args.release_dir or args.signed_channel):
        parser.error("--retail-restore requires --separate-section, --output and --signed-key")
    if (args.retail_recovery or args.retail_interrupt_after_updater) and not args.retail_restore:
        parser.error("retail recovery and interruption options require --retail-restore")
    if args.retail_recovery and args.retail_interrupt_after_updater:
        parser.error("retail recovery determines its actions from the saved transaction")
    recovery_ui = args.recovery or args.self_replace_recovery or bool(args.retail_restore) or args.signed_recovery
    if args.interrupt_after_files is not None and (
            not (args.apply_plan or args.signed_apply) or recovery_ui or not 1 <= args.interrupt_after_files <= 60):
        parser.error("--interrupt-after-files requires a non-recovery --apply-plan build and a count from 1 to 60")
    if output.resolve() == retail.resolve():
        parser.error("output must not overwrite the retail input")
    if hashlib.sha256(retail.read_bytes()).hexdigest() != EXPECTED_SHA256:
        raise SystemExit(f"{retail} is not the supported retail updater")
    llvm = pathlib.Path(r"C:\Program Files\LLVM\bin")
    clang = str(llvm / "clang.exe")
    lld = str(llvm / "ld.lld.exe")
    objcopy = str(llvm / "llvm-objcopy.exe")
    nm = str(llvm / "llvm-nm.exe")
    cflags = ["--target=i386-unknown-none-elf", "-ffreestanding", "-fno-pic", "-fno-pie",
                    "-O2", "-fno-builtin", "-fno-stack-protector", "-mno-sse", "-mno-mmx",
                    "-fno-zero-initialized-in-bss", "-fno-asynchronous-unwind-tables", "-c"]
    objects = []
    if args.shell_waver:
        cflags.append("-DUIX_SHELL_WAVER")
    if args.video720p:
        cflags.append("-DUIX_VIDEO_720P")
    if args.selective:
        cflags.append("-DUIX_SELECTIVE")
    if args.signed_key and not args.retail_restore:
        cflags.append("-DUIX_SIGNED")
    if args.prepare_apply or args.apply_test:
        cflags.append("-DUIX_PREPARE")
    if args.apply_test:
        cflags.append("-DUIX_APPLY")
    if args.signed_apply or args.trusted_installer:
        cflags.extend(("-DUIX_SIGNED_APPLY", "-DUIX_PREPARE", "-DUIX_APPLY", "-DUIX_APPLY_PLAN"))
    if args.trusted_installer:
        cflags.append("-DUIX_TRUSTED_INSTALLER")
    if args.signed_apply_disc:
        cflags.append("-DUIX_SIGNED_APPLY_DISC")
    if args.installer_test:
        cflags.append("-DUIX_INSTALLER_TEST")
    if args.with_retail_restore:
        cflags.extend(("-DUIX_COMBINED_INSTALLER", "-DUIX_RETAIL_RESTORE"))
    if args.recovery_ftp_probe or args.with_retail_restore:
        cflags.append("-DUIX_RECOVERY_FTP_PROBE")
    if args.self_replace_test:
        cflags.extend(("-DUIX_SELECTIVE", "-DUIX_APPLY", "-DUIX_SELF_REPLACE"))
    if args.self_replace_interrupt:
        cflags.append("-DUIX_SELF_INTERRUPT")
    if args.self_replace_recovery:
        cflags.append("-DUIX_SELF_RECOVERY")
    if args.retail_restore:
        cflags.extend(("-DUIX_SELECTIVE", "-DUIX_APPLY", "-DUIX_RETAIL_RESTORE"))
    if args.retail_recovery:
        cflags.append("-DUIX_RETAIL_RECOVERY")
    if args.retail_interrupt_after_updater:
        cflags.append("-DUIX_RETAIL_INTERRUPT")
    if args.apply_plan:
        cflags.append("-DUIX_APPLY_PLAN")
    if args.interrupt_after_files is not None:
        cflags.append(f"-DUIX_INTERRUPT_FILES={args.interrupt_after_files}")
    if recovery_ui:
        cflags.append("-DUIX_RECOVERY")
    if args.rescue_missing_dashboard:
        cflags.append("-DUIX_RESCUE_MISSING_DASH")
    if args.interrupt_after:
        cflags.append("-DUIX_INTERRUPT=" + ("1" if args.interrupt_after == "skin" else "2"))
    temporary = tempfile.TemporaryDirectory(prefix="uix-update-")
    work = pathlib.Path(temporary.name)
    port = work / "xunzip"
    shutil.copytree(SOURCE / "xunzip", port)
    sources = [SOURCE / (name + ".c") for name in ("probe", "sha256", "xunzip_runtime")]
    sources.extend(port / (name + ".c") for name in
                   ("unzip", "inflate", "inffast", "inftrees", "zutil", "crc32", "adler32"))
    if args.retail_restore:
        prepare_retail_restore(args.retail_restore, args.signed_key, port)
        prepare_selective_release(HERE.parent / "TeamUIX.net-upload/uix-lite/releases/0.6-testing", port, False)
    elif args.signed_key:
        if args.with_retail_restore:
            prepare_retail_restore(args.with_retail_restore, args.retail_key, port)
        if args.signed_apply:
            openssl("dgst", "-sha256", "-verify", args.signed_key, "-signature",
                    args.signed_apply / "manifest.sig", args.signed_apply / "manifest.ini")
            prepare_selective_release(args.signed_apply, port, apply_plan=True, signed=True)
        modulus = rsa_modulus(args.signed_key)
        (port / "signed_release.h").write_text(
            (f'#define UIX_SIGNED_CHANNEL "{args.signed_channel}"\n' if args.signed_channel else "") +
            "static const unsigned char signed_modulus[256] = {\n" +
            "".join("    " + ",".join(f"0x{b:02x}" for b in modulus[i:i+16]) + ",\n"
                    for i in range(0, 256, 16)) + "};\n", encoding="ascii")
        sources.append(SOURCE / "rsa_verify.c")
    elif args.selective or args.self_replace_test:
        release = args.release_dir or HERE.parent / "TeamUIX.net-upload/uix-lite/releases/0.6-testing"
        if args.apply_test and not args.apply_plan and hashlib.sha256((release / "manifest.ini").read_bytes()).hexdigest() != (
                "cde1183c6ec1de14541e5149463b73e0b48fb53606998ddddb857fc8630215f8"):
            parser.error("--apply-test is restricted to the verified 0.6-builder-test manifest")
        prepare_selective_release(release, port, args.apply_plan)
    for source in sources:
        obj = str(work / source.with_suffix(".o").name)
        subprocess.run([clang, *cflags, "-I", str(port), "-I", str(port / "shim"),
                        "-Wno-deprecated-non-prototype", str(source), "-o", obj], check=True)
        objects.append(obj)
    subprocess.run([lld, "-m", "elf_i386", "-T", str(HERE / "link.ld"), "-o",
                    str(work / "probe.elf"), *objects], check=True)
    subprocess.run([objcopy, "-O", "binary", str(work / "probe.elf"), str(work / "probe.bin")], check=True)
    symbols = subprocess.check_output([nm, str(work / "probe.elf")], text=True)
    entries = {}
    for line in symbols.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[2].startswith("patch_"):
            entries[fields[2]] = int(fields[0], 16)

    blob = (work / "probe.bin").read_bytes()
    data = bytearray(retail.read_bytes())
    base, = struct.unpack_from("<I", data, 0x104)
    if args.installer_test:
        certificate_va, = struct.unpack_from("<I", data, 0x118)
        certificate = certificate_va - base
        header_size, = struct.unpack_from("<I", data, 0x108)
        if not 0 <= certificate <= min(header_size, len(data)) - 0x5C:
            raise SystemExit("invalid updater certificate location")
        certificate_size, = struct.unpack_from("<I", data, certificate)
        if not 0x5C <= certificate_size <= min(header_size, len(data)) - certificate:
            raise SystemExit("invalid updater certificate size")
        title = "UIX Lite Installer".encode("utf-16le").ljust(80, b"\0")
        data[certificate + 0xC:certificate + 0x5C] = title
    nsec, table_va = struct.unpack_from("<II", data, 0x11C)
    table_off = table_va - base
    last_off = table_off + (nsec - 1) * 0x38
    flags, last_va, last_vsize, last_raw, last_rawsize = struct.unpack_from("<5I", data, last_off)
    if align(last_va + last_vsize, 0x1000) != CODE_VA:
        raise SystemExit("unexpected updater section layout")

    raw = last_raw + CODE_VA - last_va
    size = align(len(blob), 0x10)
    if flags != 0x28 or any(data[last_raw + last_rawsize:raw]):
        raise SystemExit("unexpected data after the final retail section")
    if separate:
        raw = align(len(data), 0x1000)
        relocated_table = 0xF00
        new_entry = relocated_table + nsec * 0x38
        refs = new_entry + 0x38
        name = b".uixupd\0"
        if any(data[relocated_table:refs+4+len(name)]):
            raise SystemExit("relocated section-table space is occupied")
        data[relocated_table:new_entry] = data[table_off:table_off+nsec*0x38]
        struct.pack_into("<9I", data, new_entry, 7, CODE_VA, size, raw, size,
                         base+refs+4, 0, base+refs, base+refs+2)
        data[refs+4:refs+4+len(name)] = name
        struct.pack_into("<II", data, 0x11C, nsec+1, base+relocated_table)
        table_off = relocated_table
        payload_entry = new_entry
    else:
        # Keep the retail section table and the original payload prefix.
        expanded_size = raw + size - last_raw
        struct.pack_into("<5I", data, last_off,
                         (flags & ~0x20) | 7, last_va, expanded_size, last_raw, expanded_size)
        payload_entry = last_off
    struct.pack_into("<I", data, 0x10C, CODE_VA + size - base)
    if len(data) < raw:
        data.extend(bytes(raw - len(data)))
    data.extend(blob)
    data.extend(bytes(align(size, 0x1000) - len(blob)))

    hooks = [
        (0x7CE0, 0x17CE0, 0x61557, "patch_poll"),
        (0x75E5, 0x175E5, 0x27F49, "patch_error_text"),
        (0x856E, 0x1856E, 0x19E35, "patch_return_to_dashboard"),
        (0x50042, 0x61D02, 0x19E35, "patch_return_to_dashboard"),
        (0x1AC71, 0x2AC71, 0x281C2, "patch_update_materials"),
    ]
    if args.shell_waver:
        hooks.append((0x15331, 0x25331, 0x2BC7E, "patch_shell_waver"))
    if args.video720p:
        hooks.append((0x7831, 0x17831, 0x3C8C0, "patch_video_device"))
    if recovery_ui or args.signed_apply_disc or args.installer_test:
        hooks.append((0x7BBA, 0x17BBA, 0x17345, "patch_recovery_launch"))
    if args.installer_test or args.retail_restore:
        hooks.append((0x7B8C, 0x17B8C, 0x17379, "patch_dashboard_pair_check"))
    if args.installer_test:
        hooks.append((0x7CC6, 0x17CC6, 0x6156d, "patch_begin_update"))
    if args.with_retail_restore:
        hooks.extend((
            (0x1CB56, 0x2CB56, 0x2D942, "patch_setup_button_text"),
            (0x14676, 0x24676, 0x2CCBA, "patch_setup_button_sound"),
            (0x14694, 0x24694, 0x2CCBA, "patch_setup_button_sound"),
            (0x15B9F, 0x25B9F, 0x26AE4, "patch_setup_input"),
            (0x15C37, 0x25C37, 0x2587B, "patch_setup_move"),
        ))
    for call_off, call_va, old_target, symbol in hooks:
        if data[call_off] != 0xE8 or call_va + 5 + struct.unpack_from("<i", data, call_off + 1)[0] != old_target:
            raise SystemExit(f"call site at {call_va:#x} did not match")
        struct.pack_into("<i", data, call_off + 1, entries[symbol] - (call_va + 5))
    if args.installer_test:
        offset, va = 0x7CD6, 0x17CD6
        if data[offset:offset + 7] != bytes.fromhex("a1e07f09003bc3"):
            raise SystemExit(f"installer task check at {va:#x} did not match")
        data[offset:offset + 7] = (
            struct.pack("<Bi", 0xE8, entries["patch_update_task"] - (va + 5)) + b"\x90\x90"
        )
    if args.with_retail_restore:
        offset, va = 0x746D, 0x1746D
        expected = bytes.fromhex("8b0de47f0900d9465c8b0151d91c2453ff500c")
        if data[offset:offset + len(expected)] != expected:
            raise SystemExit("unexpected retail updater dialog update")
        setup_update = bytes.fromhex("ff765c538b0de47f0900")
        setup_update += struct.pack("<Bi", 0xE8, entries["patch_setup_update"] - (va + len(setup_update) + 5))
        data[offset:offset + len(expected)] = setup_update.ljust(len(expected), b"\x90")

        offset, va = 0x74EC, 0x174EC
        expected = bytes.fromhex("8b0de47f09008b0157ff5008")
        if data[offset:offset + len(expected)] != expected:
            raise SystemExit("unexpected retail updater dialog draw")
        data[offset:offset + len(expected)] = (
            struct.pack("<Bi", 0xE8, entries["patch_setup_draw"] - (va + 5)) +
            b"\x90" * (len(expected) - 5)
        )
        for offset, va, expected, symbol in (
            (0x76B2, 0x176B2, bytes.fromhex("ff50408b45fc"), "patch_setup_dialog"),
            (0x7C77, 0x17C77, bytes.fromhex("a1e87f0900"), "patch_setup_reply"),
            (0x145D7, 0x245D7, bytes.fromhex("395f507550668b474ca8107548"), "patch_setup_accept"),
            (0x14715, 0x24715, bytes.fromhex("395f507523"), "patch_setup_check_buttons"),
        ):
            if data[offset:offset + len(expected)] != expected:
                raise SystemExit(f"installer dialog site at {va:#x} did not match")
            data[offset:offset + len(expected)] = (
                struct.pack("<Bi", 0xE8, entries[symbol] - (va + 5)) +
                b"\x90" * (len(expected) - 5)
            )
    if data[0x7300:0x7306] != bytes.fromhex("55 8b ec 56 d9 ee"):
        raise SystemExit("unexpected retail progress callback")
    struct.pack_into("<BiB", data, 0x7300, 0xE9, entries["patch_progress"]-0x17305, 0x90)
    if args.ambient:
        if data[0x7E72:0x7E78] != bytes.fromhex("89 3d cc 8e 09 00"):
            raise SystemExit("unexpected stock updater ambient flag write")
        struct.pack_into("<BiB", data, 0x7E72, 0xE8, entries["patch_ambient"]-0x17E77, 0x90)
    retail_prompt = None
    if args.installer_test:
        retail_prompt = "Continue with UIX Lite setup or recovery?"
    if args.retail_restore:
        retail_prompt = ("Roll back the interrupted retail 5960 restore?" if args.retail_recovery else
                         "Restore retail 5960 and remove UIX Lite dashboard files?")
    changed = brand_updater_messages(data, table_off, args.recovery or args.self_replace_recovery or args.signed_recovery, retail_prompt)
    if args.with_retail_restore:
        changed.update(add_installer_translations(data, table_off, base))
    entry_key = 0xa8fc57ab
    if struct.unpack_from("<I", data, 0x128)[0] ^ entry_key != 0x18b48:
        raise SystemExit("unexpected retail entry point")
    struct.pack_into("<I", data, 0x128, entries["patch_entry"] ^ entry_key)
    for entry in changed | {table_off, table_off + 4 * 0x38, payload_entry}:
        offset, length = struct.unpack_from("<II", data, entry + 12)
        digest = hashlib.sha1(struct.pack("<I", length) + data[offset:offset+length])
        data[entry+36:entry+56] = digest.digest()
    output.write_bytes(data)
    print(f"created {output} ({len(data)} bytes)")
    print("sha256", hashlib.sha256(data).hexdigest().upper())


def apply_delta(retail, delta):
    if len(delta) < 76 or len(delta) > VXP_MAX_SIZE or delta[:8] != VXP_MAGIC:
        raise ValueError("Invalid updater patch payload")
    if delta[8:40] != VXP_RETAIL_HASH or hashlib.sha256(retail).digest() != VXP_RETAIL_HASH:
        raise ValueError("Unsupported retail update.xbe")
    size, = struct.unpack_from("<I", delta, 72)
    if not len(retail) <= size <= VXP_MAX_SIZE:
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
    if hashlib.sha256(patched).digest() != delta[40:72]:
        raise ValueError("Patched updater SHA-256 mismatch")
    return patched


def apply_package(argv=None, prog=None):
    parser = argparse.ArgumentParser(prog=prog, description="Apply the prebuilt UIX Lite updater patch package.")
    parser.add_argument("input", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    parser.add_argument("--package", type=pathlib.Path, default=DEFAULT_VXP)
    args = parser.parse_args(argv)
    try:
        if args.input.resolve() == args.output.resolve() or (
                args.output.exists() and args.input.samefile(args.output)):
            raise ValueError("Input and output must differ")
        with zipfile.ZipFile(args.package) as archive:
            entries = archive.infolist()
            if len(entries) != 1 or entries[0].filename != "updater.delta" or entries[0].file_size > VXP_MAX_SIZE:
                raise ValueError("Invalid updater patch package")
            output = apply_delta(args.input.read_bytes(), archive.read(entries[0]))
        args.output.write_bytes(output)
    except (ValueError, OSError, zipfile.BadZipFile) as error:
        parser.exit(1, f"{error}\n")
    print(f"{args.output}: {hashlib.sha256(output).hexdigest()}")


def make_package(argv=None, prog=None):
    parser = argparse.ArgumentParser(prog=prog, description="Create an updater VXP from retail and compiled updater XBEs.")
    parser.add_argument("retail", type=pathlib.Path)
    parser.add_argument("patched", type=pathlib.Path)
    parser.add_argument("output", type=pathlib.Path)
    args = parser.parse_args(argv)
    retail, patched = args.retail.read_bytes(), args.patched.read_bytes()
    if not len(retail) <= len(patched) <= VXP_MAX_SIZE or not patched.startswith(b"XBEH"):
        parser.error("invalid patched updater")
    delta = bytearray(VXP_MAGIC + VXP_RETAIL_HASH + hashlib.sha256(patched).digest() + struct.pack("<I", len(patched)))
    for offset in range(0, len(patched), 4096):
        block = patched[offset:offset + 4096]
        if block != retail[offset:offset + len(block)].ljust(len(block), bytes(1)):
            delta.extend(struct.pack("<II", offset, len(block)))
            delta.extend(block)
    if apply_delta(retail, delta) != patched:
        parser.error("package verification failed")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(args.output, "w") as archive:
        entry = zipfile.ZipInfo("updater.delta")
        entry.compress_type = zipfile.ZIP_DEFLATED
        archive.writestr(entry, delta)


def main(argv=None):
    args = list(sys.argv[1:] if argv is None else argv)
    commands = {
        "build": "build the installer XBE from retail update.xbe",
        "apply": "apply the bundled VXP or an override package",
        "package": "create a VXP from the retail and patched XBEs",
    }
    parser = argparse.ArgumentParser(description="Build, apply, or package the UIX Lite updater.")
    subparsers = parser.add_subparsers(dest="command")
    for name, description in commands.items():
        subparsers.add_parser(name, help=description)

    if not args or args[0] in ("-h", "--help"):
        parser.print_help()
        return
    command, *options = args
    prog = f"{parser.prog} {command}"
    if command == "build":
        build(options, prog=prog)
    elif command == "apply":
        apply_package(options, prog=prog)
    elif command == "package":
        make_package(options, prog=prog)
    elif command.startswith("-"):
        build(args)
    else:
        parser.error(f"unknown command {command!r}; choose build, apply, or package")


if __name__ == "__main__":
    main()
