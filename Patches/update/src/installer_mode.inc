/* Standalone setup and recovery use the same verified signed plan. */
#include "installer_migration.inc"

#define TRANSACTION_ROOT "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\"

/* Only remove known updater diagnostics, never journal records. */
static int remove_updater_logs(void)
{
    static const char* const logs[] = {
        TRANSACTION_ROOT "uix5960.log", TRANSACTION_ROOT "uixdelta.log",
        TRANSACTION_ROOT "uixhttp.log", TRANSACTION_ROOT "uixapply_error.log",
        TRANSACTION_ROOT "uixupdate.log", TRANSACTION_ROOT "uixplan.log",
        TRANSACTION_ROOT "uixrepair.log",
        "\\Device\\Harddisk0\\Partition2\\uix5960.log",
        "\\Device\\Harddisk0\\Partition2\\uixdelta.log",
        "\\Device\\Harddisk0\\Partition2\\uixhttp.log",
        "\\Device\\Harddisk0\\Partition2\\uixapply_error.log",
        "\\Device\\Harddisk0\\Partition2\\uixupdate.log",
        "\\Device\\Harddisk0\\Partition2\\uixplan.log"
    };
    int ok = 1;
    for (DWORD i = 0; i < sizeof(logs) / sizeof(logs[0]); ++i)
        if (!remove_legacy_path(logs[i], 0, 0)) ok = 0;
    return ok;
}

static int archive_transaction_directory(const char* source, char* archive, int optional)
{
    AnsiString name = native_name(source);
    ObjectAttributes oa = {0, &name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    HANDLE directory;
    int status = NtOpenFile_(&directory, 0x110000, &oa, &io, 7, 0x4021);
    if (status < 0) return optional && absent(status);
    unsigned digits = native_name(archive).length - 2;
    int moved = 0;
    for (unsigned slot = 0; slot < 100; ++slot) {
        archive[digits] = '0' + slot / 10;
        archive[digits + 1] = '0' + slot % 10;
        NativeRename rename = {0};
        rename.destination = native_name(archive);
        status = NtSetInfo_(directory, &io, &rename, sizeof(rename), 10);
        if (!status) { moved = 1; break; }
        if ((DWORD)status != 0xc0000035u) break;
    }
    return NtClose_(directory) == 0 && moved;
}

static int archive_installer_transaction(void)
{
    char marker[66];
    DWORD used;
    if (!read_record("T:\\uixbackup\\planactive.ok", marker, sizeof(marker), &used) || used != 64)
        return 0;
    for (DWORD i = 0; i < used; ++i)
        if (hex_digit(marker[i]) < 0) return 0;
    int committed = dos_exists("T:\\uixbackup\\plancommit.ok");
    int restored = dos_exists("T:\\uixbackup\\planrestore.ok");
    if ((committed == 1 && restored != 0) || (restored == 1 && committed != 0) ||
        (committed != 1 && restored != 1)) return 0;
    const char* record = committed ? "T:\\uixbackup\\plancommit.ok" : "T:\\uixbackup\\planrestore.ok";
    const char* expected = committed ? "COMMITTED\r\n" : "RESTORED\r\n";
    if (!read_record(record, marker, sizeof(marker), &used) ||
        used != (committed ? 11u : 10u) || !same_text(marker, expected)) return 0;

    /* Archive staging first so an interruption leaves the closed journal discoverable. */
    char stage_archive[] = TRANSACTION_ROOT "uixdelta-00";
    char backup_archive[] = TRANSACTION_ROOT "uixbackup-00";
    return archive_transaction_directory(TRANSACTION_ROOT "uixdelta", stage_archive, 1) &&
           archive_transaction_directory(TRANSACTION_ROOT "uixbackup", backup_archive, 0);
}

/* Move the verified journal out of the recovery path before deleting it.
   If power is lost during deletion, the remaining files are cleanup only. */
static const char committed_cleanup_path[] = TRANSACTION_ROOT "uixbackup-committed";

static DWORD finish_committed_transaction(void)
{
    char record[66];
    DWORD used;
    if (dos_exists("T:\\uixbackup\\planrestore.ok") != 0 ||
        !read_record("T:\\uixbackup\\planactive.ok", record, sizeof(record), &used) ||
        used != 64 || !same_text(record, UIX_MANIFEST_SHA256) ||
        !read_record("T:\\uixbackup\\plancommit.ok", record, sizeof(record), &used) ||
        used != 11 || !same_text(record, "COMMITTED\r\n")) return 34;
    if (!finish_installer_migration()) return 35;

    /* Delete staging while the committed journal still identifies its owner. */
    if (!remove_legacy_path(TRANSACTION_ROOT "uixdelta", 1, 0) ||
        !remove_updater_logs()) return 38;

    AnsiString name = native_name(TRANSACTION_ROOT "uixbackup");
    ObjectAttributes oa = {0, &name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    HANDLE directory;
    if (NtOpenFile_(&directory, 0x110000, &oa, &io, 7, 0x4021) < 0) return 38;
    NativeRename rename = {0};
    rename.destination = native_name(committed_cleanup_path);
    int status = NtSetInfo_(directory, &io, &rename, sizeof(rename), 10);
    if (NtClose_(directory) != 0 || status < 0) return 38;
    return remove_legacy_path(committed_cleanup_path, 1, 0) ? 18 : 38;
}

static DWORD run_installer(void)
{
    // A live journal always takes precedence over a new install.
    if (legacy_apply_pending() != 0) return 34;
    int active = dos_exists("T:\\uixbackup\\planactive.ok");
    int commit = dos_exists("T:\\uixbackup\\plancommit.ok");
    int restored = dos_exists("T:\\uixbackup\\planrestore.ok");
    if (active < 0 || commit < 0 || restored < 0 || (commit && restored) ||
        (!active && (commit || restored))) {
        installer_mode = INSTALLER_BLOCKED;
        return 34;
    }
    if (active && !commit && !restored) {
        installer_mode = INSTALLER_RESUME;
#ifdef UIX_TRUSTED_INSTALLER
        if (!load_saved_manifest()) return 34;
#endif
        DWORD result = apply_manifest_plan();
        return result == 17 ? 34 : result;
    }
    if (!remove_legacy_path(committed_cleanup_path, 1, 0)) return 38;
    if (active && commit) {
#ifdef UIX_TRUSTED_INSTALLER
        if (!load_saved_manifest()) return 34;
#endif
        DWORD cleanup = finish_committed_transaction();
        if (cleanup != 18) return cleanup;
#ifdef UIX_TRUSTED_INSTALLER
        /* Loading the closed journal replaced the preflight's selected manifest. */
        trusted_entry_count = 0;
#endif
    }
    installer_archive_pending = active && restored;

    installer_mode = dashboard_layout(&installer_alternate_dashboard);
    if (installer_mode == INSTALLER_UNKNOWN ||
        (!installer_standalone && installer_mode != INSTALLER_UIX)) return 32;

    int migrate_legacy = legacy_migration_needed();
    if (migrate_legacy < 0) return 16;
    DWORD result = selective_download(migrate_legacy);
    if (result != 1) return result;
    if ((installer_standalone || migrate_legacy) &&
        !prepare_installer_migration(migrate_legacy)) return 16;
    result = apply_manifest_plan();
    if (result != 18) return result;
    result = finish_committed_transaction();
    return result == 18 && installer_mode == INSTALLER_RETAIL ? 33 : result;
}
