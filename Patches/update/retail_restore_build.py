"""Compile an authenticated retail manifest into a diagnostic restore plan."""
import configparser
import hashlib
import json

from build_teamuix_retail import ARCHIVE_HASH, DASH_HASH, ROOT_DIRS, ROOT_FILES, RETAIL_COMPONENT, SHA256
from release_signing import openssl


def prepare_retail_restore(release, key, port):
    manifest = release / "manifest.ini"
    raw = manifest.read_bytes()
    openssl("dgst", "-sha256", "-verify", key, "-signature", release / "manifest.sig", manifest)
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
        f'#define RETAIL_REMOVE_COUNT {removals}u\n'
        "static const RetailSpec retail_specs[] = {\n" +
        "\n".join(rows) + "\n};\n", encoding="ascii")
