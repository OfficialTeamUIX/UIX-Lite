/* Recognized dashboard images and the supported softmod boot layout. */
static const char primary_dashboard[] = "\\Device\\Harddisk0\\Partition2\\xboxdash.xbe";
static const char alternate_dashboard[] = "\\Device\\Harddisk0\\Partition2\\xb0xdash.xbe";

static DWORD installer_word(const BYTE* bytes)
{
    return bytes[0] | (DWORD)bytes[1] << 8 | (DWORD)bytes[2] << 16 | (DWORD)bytes[3] << 24;
}

static int classify_dashboard(const char* target)
{
    static const char retail_digest[] = "832862490c762a723856350142f49ded92b7ad966741eeb5b89e683006b16a0d";
    if (digest_file(target, 1, 1961984, retail_digest)) return INSTALLER_RETAIL;

    HANDLE file;
    if (open_live(&file, target, 0) < 0) return INSTALLER_UNKNOWN;
    DWORD got = 0;
    int ok = ReadFile_(file, transfer, sizeof(transfer), &got, 0);
    if (NtClose_(file) != 0 || !ok || got < 0x178 ||
        installer_word((const BYTE*)transfer) != 0x48454258u) return INSTALLER_UNKNOWN;
    const BYTE* header = (const BYTE*)transfer;
    DWORD base = installer_word(header + 0x104), size = installer_word(header + 0x108);
    DWORD cert = installer_word(header + 0x118), count = installer_word(header + 0x11c);
    DWORD table = installer_word(header + 0x120);
    if (base != 0x10000 || size > got || size < 0x178 || cert < base || table < base ||
        cert - base > size - 12 || !count || count > 128 || table - base > size ||
        count > (size - (table - base)) / 0x38 ||
        installer_word(header + cert - base + 8) != 0xfffe0000u)
        return INSTALLER_UNKNOWN;
    int legacy_section = 0;
    for (DWORD i = 0; i < count; ++i) {
        const BYTE* section = header + table - base + i * 0x38;
        DWORD name = installer_word(section + 20);
        if (!(installer_word(section) & 4) || name < base || name - base >= size) continue;
        DWORD offset = name - base;
        if (size - offset >= sizeof(".uixlite") &&
            zip_same_name(header + offset, (const BYTE*)".uixlite", sizeof(".uixlite"))) return INSTALLER_UIX;
        if (size - offset >= sizeof(".hacks") &&
            zip_same_name(header + offset, (const BYTE*)".hacks", sizeof(".hacks"))) legacy_section = 1;
    }

    if (legacy_section) {
        char ini[256], version[32];
        DWORD used;
        HANDLE version_file;
        if (open_live(&version_file, "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\version", 0) < 0)
            return INSTALLER_UNKNOWN;
        int read = ReadFile_(version_file, ini, sizeof(ini), &used, 0);
        if (NtClose_(version_file) == 0 && read && used > 0 && used < sizeof(ini) &&
            (descriptor_line(ini, used, "[default]") || descriptor_line(ini, used, "[version]")) &&
            field(ini, used, "version=", version, sizeof(version)) &&
            !memcmp(version, "0.5.", 4) && version[4]) return INSTALLER_LEGACY;
    }
    return INSTALLER_UNKNOWN;
}

static int dashboard_layout(BYTE* alternate)
{
    *alternate = 0;
    int mode = classify_dashboard(primary_dashboard);
    if (mode != INSTALLER_UNKNOWN || native_exists(primary_dashboard) != 1) return mode;

    mode = classify_dashboard(alternate_dashboard);
    *alternate = mode != INSTALLER_UNKNOWN;
    return mode;
}

#ifdef UIX_COMBINED_INSTALLER
enum { RESTORE_STANDARD = 1, RESTORE_ALTERNATE, RESTORE_UNRECOGNIZED, RESTORE_INACCESSIBLE };

static int dashboard_restore_target(void)
{
    int present = native_exists(primary_dashboard);
    if (present < 0) return RESTORE_INACCESSIBLE;
    if (!present || classify_dashboard(primary_dashboard) != INSTALLER_UNKNOWN)
        return RESTORE_STANDARD;
    if (classify_dashboard(alternate_dashboard) != INSTALLER_UNKNOWN)
        return RESTORE_ALTERNATE;
    return RESTORE_UNRECOGNIZED;
}
#endif
