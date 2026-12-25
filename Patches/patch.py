#!/usr/bin/env python3
"""Patch a retail 5960 xboxdash.xbe into UIX Lite's dashboard.

Only the retail 5960 XBE is accepted (checked by hash), and the input is
never modified. The patches are:

  drives      N: O: for HDD0 partitions 6/7, P: Q: R: for a second drive
  video720    1280x720 progressive on HDTV when 720p + widescreen are enabled
  xipsig      load modified XIPs (skip the signature and digest checks)
  dvdregion   play DVDs from any region
  ram128      clear Limit64Megabytes so upgraded memory is available
  skins       Theseus-style skins, switchable live from the Skins menu
  discimages  boot default.iso / default.cci title folders (Cerbios)
  config      file, title-information, and network-address XAP helpers

The standard features are applied unless you pick with --only or --skip.
The default patch registers the Diagnostics XAP node and enables native
scene reclaim. Use --skip levelreclaim to disable scene reclaim.

  python3 patch.py xboxdash.xbe xboxdash_uixlite.xbe
  python3 patch.py --skip video720,dvdregion xboxdash.xbe out.xbe

The code the patches add is built from src/ by build.sh into bin/; the
in-place edits are listed below with the instructions they write.
"""

import argparse
import hashlib
import os
import struct
import sys

RETAIL_MD5 = "08d3a6f99184679aa13008d6397bacce"
RETAIL_SHA1 = "4d8d6b1d3f7ace05cbaf03565382b0e6e40c706c"

FEATURES = ["drives", "video720", "xipsig", "dvdregion", "ram128", "skins", "discimages", "config", "ftp"]
FEATURES.append("diagnostics")
FEATURES.append("xipregistry")
FEATURES.append("levelreclaim")
DEFAULT_FEATURES = set(FEATURES)

XIP_REGISTRY_BASE = 0x240000
XIP_REGISTRY_REFERENCES = {
    0x3D983: 0, 0x3D9B2: 0, 0x3D9EF: 0x28, 0x3D9F7: 0x128,
    0x3D9FF: 0x11C, 0x3DA09: 0x3C, 0x3DA13: 0, 0x3DA20: 0,
    0x3DAE8: 0x28, 0x3DB4E: 0x24, 0x3DB59: 0x18, 0x3DB71: 0x24,
    0x3DBEA: 0x130, 0x3DBF8: 0x28, 0x3DC7C: 0, 0x3DC84: 0,
    0x3E45E: 0x28, 0x3E590: 0x28, 0xCB7F2: 0, 0xCE60D: 0,
}

HERE = os.path.dirname(os.path.abspath(__file__))
CODE_VA = 0x001FE000         # link address in link.ld
SECTION_NAME = b".uixlite"
SECTION_FLAGS = 0x7          # writable, preload, executable
NEW_HEADERS_VA = 0x00010E00  # free header space in retail (0x10dde..0x11b20 is unused)

# Bits in patch_features (src/uixlite.h): startup work patch_start does per feature
FEATURE_BITS = {"drives": 0x1, "ftp": 0x2, "config": 0x4, "skins": 0x8, "discimages": 0x10, "diagnostics": 0x20}

# 5-byte call / jmp redirects into the patch code:
# (address, retail bytes, symbol, opcode, features that need it)
HOOKS = [
    (0x3D9AB, "69c0500100", "patch_xip_registry_guard", 0xE9, {"xipregistry"}),
    (0x136D7E, "f7c1000001", "patch_net_receive", 0xE9, {"diagnostics"}),
    (0x136F36, "6a01508bce", "patch_net_transmit", 0xE9, {"diagnostics"}),
    (0x00037667, "c686b40100", "patch_diagnostics_xap_error", 0xE9, {"diagnostics"}),
    (0x0002DBA8, "e833f5ffff", "patch_diagnostics_frame", 0xE8, {"diagnostics"}),
    (0x0002D830, "e8eb040000", "patch_drive_init",          0xE8, {"skins", "config", "ftp", "diagnostics"}),
    (0x0002DCA1, "e85afdffff", "patch_start",                 0xE8, {"drives", "ftp", "discimages"}),
    (0x0002CE6F, "e85cb41100", "patch_create_device",         0xE8, {"video720"}),            # D3D setup: create the device
    (0x0002D89D, "e80ea40200", "patch_material_init",         0xE8, {"skins"}),
    (0x0006172F, "e85cf5ffff", "patch_texture_from_xip",      0xE8, {"skins"}),
    (0x0005C221, "e82a000000", "patch_mesh_load",             0xE8, {"skins"}),               # Mesh update: resolve/reload URL
    (0x00050E1A, "e831b40000", "patch_mesh_load",             0xE8, {"skins"}),               # render path: initial/dirty Mesh load
    (0x0005C297, "e80419feff", "patch_mesh_cache_lookup",     0xE8, {"skins"}),               # resolved Mesh path: cache lookup/substitution
    (0x0005C0C4, "e817000000", "patch_mesh_destroy",          0xE8, {"skins"}),               # Mesh destructor: remove tracked node
    (0x0011713D, "e89bfcffff", "patch_launch_update_marker", 0xE8, {"config"}),
    (0x0003A490, "b8f0fd1700", "patch_config_getfunctionmap", 0xE9, {"skins", "discimages", "config"}),
]

# In-place edits: (address, retail bytes, new bytes, feature, what)
INPLACE = [
    # Append NtSetSystemTime (kernel ordinal 228) in the reserved zero space
    # immediately after the retail thunk table. 0x12284 remains its terminator.
    (0x00012280, "00000000", "e4000080", "config",
     "kernel thunk: import NtSetSystemTime for SNTP clock synchronization"),

    # XIP loader. A retail XIP carries a signed table of chunk digests; any
    # mismatch reboots the box (push 4 / call HalReturnToFirmware).
    # The retail failure path reboots when the signature section is absent.
    # Return from the table lookup instead; jumping only over the reboot would
    # fall into a dereference of the null section pointer at 0x3D4D2.
    (0x0003D4C8, "75086a04ff1518200100", "7505e95b000000eb0190", "xipsig",
     "return safely when the signature section is missing"),
    (0x0003D520, "75", "eb", "xipsig", "jmp: don't reboot when the digest table is empty"),
    (0x0003D5BA, "6a04ff1518200100", "9090909090909090", "xipsig", "nop: don't reboot when the table's signature fails"),
    # If this chunk has no digest entry, accept it without comparing past the
    # digest array.  EDX must also be cleared because the success path stores it
    # as the new buffer offset.  Layout: jb compare; xor edx,edx; jmp success.
    (0x0003D863, "0f8385000000", "720433d2eb19", "xipsig",
     "accept unlisted chunks safely and reset the chunk-buffer offset"),
    # A completely absent digest table leaves EDX null. Route it to the same
    # unsigned-chunk path above instead of the retail reboot. The four NOPs
    # replace the unused tail of the original six-byte near JE.
    (0x0003D854, "0f84940000008b4314", "8b431485d2740a9090", "xipsig",
     "accept chunks safely when no digest table exists"),
    (0x0003D880, "756c", "9090", "xipsig", "nop: ignore a chunk digest mismatch"),
    # The second XIP reader, same three checks
    # Preserve the non-null fall-through to 0x3EB1D. On the null path, create
    # the same ESI/EDI/EBX save frame expected by the common epilogue before
    # returning false. Jumping over only the reboot both dereferences NULL+0x80
    # and leaves the epilogue's register pops unbalanced.
    (0x0003EB13, "75086a04ff1518200100", "7508565753e953010000", "xipsig",
     "return safely with a balanced frame when the global signature section is missing"),
    # No matching digest entry means this file is unsigned. Set the success
    # result and use the common epilogue directly; no read buffer exists yet.
    (0x0003EBE7, "0f84830000006a04ff1518200100", "c744241001000000eb7f90909090", "xipsig",
     "accept a file with no digest entry without entering buffer cleanup"),
    (0x0003EC54, "74", "eb", "xipsig", "jmp: ignore a digest mismatch"),

    # DVD player setup. Retail refuses a disc whose region doesn't match the
    # console's; instead, try regions 1..6 until the player opens.
    (0x000667F7, "74", "eb", "dvdregion", "jmp: skip the console region check"),
    (0x00066833,
     "8b874401000033c98a4c241233d2b20149d2e2f6d2526a4450e807fc12008b8f440100008db748010000566a4451e85cfb12"
     "008bd081e20000008081fa0000008089442418752c3d008083870f8510010000be05000000e851f20d006a006a00687cab02"
     "0057e80209fdff5f5e5d5b83c47cc3",
     "c64424120133c98b87440100008a4c241233d2b20149d2e2f6d2526a4450e802fc12008b8f440100008db748010000566a44"
     "51e857fb12008bd081e20000008081fa00000080894424187527fe442412807c24120676b090909090909090909090909090"
     "909090909090909090909090909090",
     "dvdregion",
     """region loop:
        mov  byte [esp+0x12], 1          ; region = 1
        xor  ecx, ecx
    try:
        mov  eax, [edi+0x144]            ; player
        mov  cl, [esp+0x12]
        xor  edx, edx
        mov  dl, 1
        dec  ecx
        shl  dl, cl
        not  dl                          ; region mask
        push edx
        push 0x44
        push eax
        call 0x196458                    ; set the system region
        mov  ecx, [edi+0x144]
        lea  esi, [edi+0x148]
        push esi
        push 0x44
        push ecx
        call 0x1963c2                    ; open the player
        mov  edx, eax
        and  edx, 0x80000000
        cmp  edx, 0x80000000
        mov  [esp+0x18], eax
        jne  0x668a6                     ; opened
        inc  byte [esp+0x12]
        cmp  byte [esp+0x12], 6
        jbe  try
        nop x28                          ; all six failed: carry on as retail's success path"""),
]

XIP_REGISTRY_EDITS = [
    (address, struct.pack("<I", 0x1804E0 + field).hex(),
     struct.pack("<I", XIP_REGISTRY_BASE + field).hex(), "xipregistry",
     "relocate archive registry operand")
    for address, field in XIP_REGISTRY_REFERENCES.items()
] + [
    (0xCB7EB, "14", "40", "xipregistry", "construct 64 archive entries"),
    (0xCE606, "14", "40", "xipregistry", "destroy 64 archive entries"),
    (0x3D9B0, "00", "90", "xipregistry", "pad archive registry hook"),
]
INPLACE.extend(XIP_REGISTRY_EDITS)

# Raw XBE header edits: (file offset, retail bytes, new bytes, feature, what).
# Initialization Flags is a DWORD at 0x124. Retail is 0x0000000c; clearing
# bit 2 (Limit64Megabytes) leaves the unrelated bit 3 set.
HEADER_INPLACE = [
    (0x124, "0c000000", "08000000", "ram128",
     "clear Initialization Flags bit 2 (Limit64Megabytes)"),
]


def die(msg):
    sys.exit(f"patch.py: {msg}")


class Xbe:
    def __init__(self, buf):
        self.buf = buf
        self.base, = struct.unpack_from("<I", buf, 0x104)
        self.nsec, self.sec_va = struct.unpack_from("<II", buf, 0x11C)

    def u32(self, va):
        return struct.unpack_from("<I", self.buf, va - self.base)[0]

    def sections(self):
        out = []
        for i in range(self.nsec):
            o = self.sec_va - self.base + i * 0x38
            flags, va, vsize, raw, rawsize = struct.unpack_from("<5I", self.buf, o)
            out.append({"flags": flags, "va": va, "vsize": vsize, "raw": raw, "rawsize": rawsize})
        return out

    def file_offset(self, va):
        for s in self.sections():
            if s["va"] <= va < s["va"] + s["rawsize"]:
                return s["raw"] + va - s["va"]
        die(f"{va:08x} is not in any section")


def add_section(buf, blob):
    """Append a section for the patch code.

    The section header table is copied to free header space with the new
    entry on the end, so nothing else in the header moves: only the section
    count, the table pointer and the image size change.
    """
    x = Xbe(buf)
    last = x.sections()[-1]
    va = (last["va"] + last["vsize"] + 0xFFF) & ~0xFFF
    if va != CODE_VA:
        die(f"patch code is linked at {CODE_VA:08x} but the section would start at {va:08x}")
    raw = (len(buf) + 0xFFF) & ~0xFFF
    size = (len(blob) + 0xF) & ~0xF

    table = bytes(buf[x.sec_va - x.base:x.sec_va - x.base + x.nsec * 0x38])
    new_table = NEW_HEADERS_VA
    refcounts = new_table + (x.nsec + 1) * 0x38      # head / tail shared page counts (WORD each)
    name = refcounts + 4
    end = name + len(SECTION_NAME) + 1
    header_end = struct.unpack_from("<I", buf, 0x108)[0] + x.base
    if any(buf[new_table - x.base:end - x.base]) or end > 0x11B20 or end > header_end:
        die("header space for the new section table isn't free")

    hdr = struct.pack("<9I", SECTION_FLAGS, va, size, raw, size, name, 0, refcounts, refcounts + 2) + bytes(20)
    o = new_table - x.base
    buf[o:o + len(table)] = table
    buf[o + len(table):o + len(table) + 0x38] = hdr
    buf[name - x.base:name - x.base + len(SECTION_NAME)] = SECTION_NAME

    struct.pack_into("<II", buf, 0x11C, x.nsec + 1, new_table)
    struct.pack_into("<I", buf, 0x10C, va + size - x.base)   # size of image

    if len(buf) < raw:
        buf += bytes(raw - len(buf))
    buf += blob + bytes(((size + 0xFFF) & ~0xFFF) - len(blob))
    return va


def main():
    ap = argparse.ArgumentParser(description="Patch a retail 5960 xboxdash.xbe into UIX Lite's dashboard.")
    ap.add_argument("input", help="retail 5960 xboxdash.xbe")
    ap.add_argument("output", help="where to write the patched XBE")
    ap.add_argument("--enable", help="comma-separated features to enable")
    ap.add_argument("--only", help="comma-separated features to apply")
    ap.add_argument("--skip", help="comma-separated features to leave out")
    ap.add_argument("--level-reclaim", action="store_true")
    ap.add_argument("--test-ram-trace", action="store_true")
    ap.add_argument("--idle-unload", action="store_true")
    ap.add_argument("--idle-automatic", action="store_true")
    ap.add_argument("--idle-worker-shutdown", action="store_true")
    ap.add_argument("--idle-reusable-scripts", action="store_true")
    ap.add_argument("--test-render-coverage", action="store_true")
    args = ap.parse_args()

    want = set(DEFAULT_FEATURES)
    if args.only:
        want = set(args.only.split(","))
    if args.enable:
        want.update(args.enable.split(","))
    if args.skip:
        want -= set(args.skip.split(","))
    bad = want - set(FEATURES)
    if bad:
        die(f"unknown feature(s) {', '.join(sorted(bad))}; pick from {', '.join(FEATURES)}")
    reclaim_dependencies = {"diagnostics", "xipregistry"}
    if "levelreclaim" in want and not reclaim_dependencies <= want:
        explicit_features = (args.only or "").split(",") + (args.enable or "").split(",")
        if "levelreclaim" in explicit_features:
            die("levelreclaim requires diagnostics and xipregistry")
        want.discard("levelreclaim")
    if "levelreclaim" in want:
        args.level_reclaim = True
        args.idle_unload = True
        args.idle_automatic = True
        args.idle_worker_shutdown = True
        args.idle_reusable_scripts = True
    if os.path.abspath(args.input) == os.path.abspath(args.output):
        die("write to a new file; the input is left alone")

    buf = bytearray(open(args.input, "rb").read())
    if hashlib.md5(buf).hexdigest() != RETAIL_MD5 or hashlib.sha1(buf).hexdigest() != RETAIL_SHA1:
        die("that isn't the retail 5960 xboxdash.xbe")

    hooks = [h for h in HOOKS if h[4] & want]
    if hooks:
        blob = open(os.path.join(HERE, "bin", "uixlite.bin"), "rb").read()
        syms = {}
        for line in open(os.path.join(HERE, "bin", "symbols.txt")):
            addr, _, sym = line.split()
            syms[sym] = int(addr, 16)
        va = add_section(buf, blob)
        bits = sum(b for f, b in FEATURE_BITS.items() if f in want)
        o = Xbe(buf).file_offset(syms["patch_features"])
        struct.pack_into("<I", buf, o, bits)

    x = Xbe(buf)
    if "xipregistry" in want:
        if syms.get("patch_xip_registry") != XIP_REGISTRY_BASE:
            die("XIP registry is missing or at the wrong address")
        if buf[x.file_offset(0x3D9B0)] != 0:
            die("XIP registry insertion instruction tail mismatch")
    for va, orig, sym, op, _ in hooks:
        o = x.file_offset(va)
        if bytes(buf[o:o + 5]) != bytes.fromhex(orig):
            die(f"hook site {va:08x} doesn't hold the retail bytes")
        rel = (syms[sym] - (va + 5)) & 0xFFFFFFFF
        buf[o:o + 5] = bytes([op]) + struct.pack("<I", rel)

    if args.idle_unload:
        if not args.level_reclaim:
            die("idle unload requires the level reclaim hooks")
        va = 0x4E4D0
        offset = x.file_offset(va)
        if buf[offset:offset + 6] != bytes.fromhex("81ec0c020000"):
            die("Inline load entry mismatch")
        buf[offset:offset + 6] = b"\xe9" + struct.pack("<i", syms["patch_idle_inline_load"] - va - 5) + b"\x90"

    if args.idle_automatic:
        if not (args.idle_unload and args.idle_worker_shutdown and args.idle_reusable_scripts):
            die("automatic idle reclaim requires the scene lifecycle hooks")
        offset = x.file_offset(0x278C8)
        if struct.unpack_from("<I", buf, offset)[0] != 0x4D340:
            die("Inline property callback mismatch")
        struct.pack_into("<I", buf, offset, syms["patch_idle_inline_property"])
        struct.pack_into("<I", buf, x.file_offset(syms["patch_idle_automatic"]), 1)

    if args.idle_reusable_scripts:
        if not args.idle_unload:
            die("reusable scripts require idle unloading")
        va = 0x3DB76
        offset = x.file_offset(va)
        if buf[offset:offset + 7] != bytes.fromhex("c7048100000000"):
            die("XIP script ownership transfer mismatch")
        buf[offset:offset + 7] = b"\xe9" + struct.pack("<i", syms["patch_idle_script_transfer"] - va - 5) + b"\x90\x90"

    if args.idle_worker_shutdown:
        if not args.idle_unload:
            die("worker shutdown requires the idle unload hooks")
        offset = x.file_offset(0x4767C)
        if buf[offset:offset + 2] != bytes.fromhex("7413"):
            die("SavedGameGrid worker shutdown branch mismatch")
        # Always request exit and wake the worker before the destructor joins it.
        buf[offset:offset + 2] = b"\x90\x90"
        va = 0x4768C
        offset = x.file_offset(va)
        if buf[offset:offset + 5] != b"\xe8" + struct.pack("<i", 0x6D4F0 - va - 5):
            die("SavedGameGrid cancellation event call mismatch")
        buf[offset:offset + 5] = b"\xe8" + struct.pack("<i", syms["patch_idle_grid_wake"] - va - 5)

    if args.test_ram_trace:
        text = x.sections()[0]
        start, end = text["raw"], text["raw"] + text["rawsize"]
        for slot, symbol in (
            (0x1215C, "patch_ram_virtual"),
            (0x120E0, "patch_ram_contiguous"),
            (0x1218C, "patch_ram_contiguous_ex"),
            (0x12088, "patch_ram_system"),
            (0x121B8, "patch_ram_pool"),
            (0x12004, "patch_ram_contiguous_free"),
        ):
            original = b"\xff\x15" + struct.pack("<I", slot)
            offset = buf.find(original, start, end)
            while offset >= 0:
                va = text["va"] + offset - start
                buf[offset:offset + 6] = b"\xe8" + struct.pack("<i", syms[symbol] - va - 5) + b"\x90"
                offset = buf.find(original, offset + 6, end)
        original = bytes.fromhex("ff2504200100")
        offset = buf.find(original, start, end)
        while offset >= 0:
            va = text["va"] + offset - start
            buf[offset:offset + 6] = b"\xe9" + struct.pack("<i", syms["patch_ram_contiguous_free"] - va - 5) + b"\x90"
            offset = buf.find(original, offset + 6, end)
        va = 0x3D130
        offset = x.file_offset(va)
        if buf[offset:offset + 5] != bytes.fromhex("a128c01700"):
            die("retail allocation recovery site mismatch")
        buf[offset:offset + 5] = b"\xe9" + struct.pack("<i", syms["patch_ram_oom"] - va - 5)

    if args.test_render_coverage:
        if not {"diagnostics", "xipregistry"} <= want:
            die("render coverage test requires diagnostics and xipregistry")
        for va, original, symbol in (
            (0x5CE67, "8bcee87209ffff", "patch_coverage_level"),
            (0x5A4CA, "8b455485c0", "patch_coverage_layer"),
        ):
            offset = x.file_offset(va)
            expected = bytes.fromhex(original)
            if buf[offset:offset + len(expected)] != expected:
                die(f"render coverage site {va:#x} doesn't hold the retail bytes")
            redirect = b"\xe9" + struct.pack("<i", syms[symbol] - va - 5)
            buf[offset:offset + len(expected)] = redirect + bytes([0x90]) * (len(expected) - 5)

    if args.level_reclaim:
        if not {"diagnostics", "xipregistry"} <= want:
            die("level reclaim requires diagnostics and xipregistry")
        sites = (
            (0x5D21A, "8b46608a883001000084c97505e96411feff", "patch_reclaim_deactivate", 0xE9),
            (0x5CF01, "e88a14feff", "patch_reclaim_interrupted", 0xE8),
            (0x5CF3A, "e85114feff", "patch_reclaim_interrupted", 0xE8),
            (0x3E379, "8b57248b048a", "patch_reclaim_lookup", 0xE9),
        )
        for va, original, symbol, opcode in sites:
            offset = x.file_offset(va)
            expected = bytes.fromhex(original)
            if buf[offset:offset + len(expected)] != expected:
                die(f"level reclaim site {va:#x} doesn't hold the retail bytes")
            redirect = bytes([opcode]) + struct.pack("<i", syms[symbol] - va - 5)
            buf[offset:offset + len(expected)] = redirect + bytes([0x90]) * (len(expected) - 5)
        va = 0x2DBA8
        offset = x.file_offset(va)
        expected = b"\xe8" + struct.pack("<i", syms["patch_diagnostics_frame"] - va - 5)
        if buf[offset:offset + 5] != expected:
            die("diagnostic draw hook does not match")
        buf[offset:offset + 5] = b"\xe8" + struct.pack("<i", syms["patch_reclaim_frame"] - va - 5)

    for va, orig, new, feature, _ in INPLACE:
        if feature not in want:
            continue
        orig, new = bytes.fromhex(orig), bytes.fromhex(new)
        if len(orig) != len(new):
            die(f"in-place edit at {va:08x} changes length")
        o = x.file_offset(va)
        if bytes(buf[o:o + len(orig)]) != orig:
            die(f"{va:08x} doesn't hold the retail bytes")
        buf[o:o + len(new)] = new

    for offset, orig, new, feature, _ in HEADER_INPLACE:
        if feature not in want:
            continue
        orig, new = bytes.fromhex(orig), bytes.fromhex(new)
        if len(orig) != len(new):
            die(f"header edit at {offset:#x} changes length")
        if bytes(buf[offset:offset + len(orig)]) != orig:
            die(f"header offset {offset:#x} doesn't hold the retail bytes")
        buf[offset:offset + len(new)] = new

    open(args.output, "wb").write(buf)
    print(f"{args.output}: {', '.join(f for f in FEATURES if f in want)}")


if __name__ == "__main__":
    main()
