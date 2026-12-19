/* Diagnostic Retail 5960 restore. The builder verifies the manifest signature
   and embeds its digest and allowlisted plan. No network input supplies paths. */
typedef struct {
    const char *destination, *digest;
    DWORD size, policy;
} RetailSpec;
#include "retail_restore_release.h"
#define RETAIL_COUNT (sizeof(retail_specs) / sizeof(retail_specs[0]))
#define RETAIL_STORE "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXRestore"

enum { RETAIL_KEEP, RETAIL_CREATE, RETAIL_REPLACE, RETAIL_REMOVE };
typedef struct {
    DWORD action, size;
    char hash[65];
} RetailChange;
static struct {
    char manifest[65];
    BYTE alternate_dashboard;
    BYTE repair; /* Uses a previously zeroed padding byte in the on-disk plan. */
    RetailChange change[RETAIL_COUNT];
} retail_plan;
_Static_assert(__builtin_offsetof(__typeof__(retail_plan), change) == 68,
               "Retail recovery plan layout must remain compatible");

static void retail_digits(char* path, DWORD index)
{
    path[0] = (char)('0' + index / 100);
    path[1] = (char)('0' + index / 10 % 10);
    path[2] = (char)('0' + index % 10);
}

static void retail_copy(char* target, const char* text)
{
    while ((*target++ = *text++)) {}
}

static void retail_paths(DWORD index, char target[200], char temp[80], int recovery)
{
    const char* dos = retail_specs[index].destination;
    if (retail_plan.alternate_dashboard && same_text(dos, "C:\\xboxdash.xbe"))
        dos = "C:\\xb0xdash.xbe";
    const char* root = partition(dos[0] == 'E');
    DWORD n = 0;
    while (root[n]) { target[n] = temp[n] = root[n]; ++n; }
    retail_copy(target + n, dos + 3);
    retail_copy(temp + n, recovery ? "uixrt000.old" : "uixrt000.new");
    retail_digits(temp + n + 5, index);
}

#ifdef UIX_COMBINED_INSTALLER
static BYTE retained_retail_candidates[RETAIL_COUNT];
static DWORD setup_check_total, setup_check_done;

static int same_retail_destination(const char* left, const char* right)
{
    while (*left && *right) {
        int a = *left++, b = *right++;
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return *left == *right;
}

static int release_manages_retail_path(const char* destination)
{
    for (DWORD i = 0; i < UIX_APPLY_COUNT; ++i)
        if (same_retail_destination(destination, apply_specs[i].target)) return 1;
    return 0;
}

static int check_retained_retail_file(const RetailSpec* spec)
{
    return !spec->policy &&
           !same_retail_destination(spec->destination, "C:\\xodash\\update.xbe") &&
           !same_retail_destination(spec->destination, "C:\\xboxdash.xbe") &&
           !release_manages_retail_path(spec->destination);
}

static int verify_retained_retail_files(void)
{
    DWORD total = 0, done = 0;
    for (DWORD i = 0; i < RETAIL_COUNT; ++i)
        if (check_retained_retail_file(retail_specs+i)) ++total;
    __atomic_store_n(&setup_check_total, total, __ATOMIC_RELEASE);

    DWORD log = plan_text(0, "Original Xbox Dashboard (5960) file verification\r\n");
    int damaged = 0;
    for (DWORD i = 0; i < RETAIL_COUNT; ++i) {
        const RetailSpec* spec = &retail_specs[i];
        if (!check_retained_retail_file(spec)) continue;

        char path[200], temp[80];
        retail_paths(i, path, temp, 0);
        int valid = digest_file(path, 1, spec->size, spec->digest);
        __atomic_store_n(&setup_check_done, ++done, __ATOMIC_RELEASE);
        if (valid) continue;
        retained_retail_candidates[i] = 1;
        damaged = 1;
        log = plan_text(log, "Missing, unreadable, or mismatched: ");
        log = plan_text(log, spec->destination);
        log = plan_text(log, "\r\n");
    }
    if (!damaged) log = plan_text(log, "All retained files verified.\r\n");
    write_trace("T:\\uix5960.log", plan_log, log);
    return damaged;
}
#endif

static int retail_record(const char* path, void* bytes, DWORD size, int write)
{
    HANDLE file;
    apply_step(write ? "write retail record" : "read retail record", path);
    if (write) {
        IO_STATUS_BLOCK io = {0, 0};
        if (!native_create(&file, path, 0)) return 0;
        apply_status = (DWORD)NtWriteFile_(file, 0, 0, 0, &io, bytes, size, 0);
        int ok = !apply_status && io.information == size && flush_handle(file);
        return NtClose_(file) == 0 && ok;
    }
    DWORD got = 0;
    if (open_live(&file, path, 0) < 0) return 0;
    int ok = SetFilePointer_(file, 0, 0, 2) == size && SetFilePointer_(file, 0, 0, 0) == 0 &&
             ReadFile_(file, bytes, size, &got, 0) && got == size;
    return NtClose_(file) == 0 && ok;
}

static int retail_delete(const char* path)
{
    AnsiString name = native_name(path);
    ObjectAttributes oa = {0, &name, 0x40};
    apply_step("delete retail restore target", path);
    apply_status = (DWORD)NtDelete_(&oa);
    return apply_status == 0;
}

static int retail_parents(char* path)
{
    for (char* p = path + sizeof("\\Device\\Harddisk0\\Partition2\\") - 1; *p; ++p) {
        if (*p != '\\') continue;
        *p = 0;
        HANDLE dir;
        int status = open_live(&dir, path, 1);
        int ok = status >= 0 || (absent(status) && native_create(&dir, path, 1));
        *p = '\\';
        if (!ok || NtClose_(dir) != 0) return 0;
    }
    return 1;
}

static int retail_owned(const char* hashes, const char* actual)
{
    while (*hashes) {
        if (zip_same_name((const BYTE*)hashes, (const BYTE*)actual, 64)) return 1;
        hashes += 64;
        if (*hashes == ',') ++hashes;
    }
    return 0;
}

static int retail_live_original(const char* target, const RetailChange* change)
{
    return change->action == RETAIL_CREATE ? native_exists(target) == 0 :
        digest_file(target, 1, change->size, change->hash);
}

static int retail_stat(const char* target, RetailChange* change)
{
    HANDLE file;
    int result = open_live(&file, target, 0);
    if (result < 0) return absent(result) ? 0 : -1;
    DWORD size = SetFilePointer_(file, 0, 0, 2);
    Sha256 sha;
    int ok = size <= 67108864 && SetFilePointer_(file, 0, 0, 0) == 0 && hash_handle(file, size, &sha);
    if (NtClose_(file) != 0 || !ok) return -1;
    BYTE hash[32];
    static const char hex[] = "0123456789abcdef";
    sha256_final(&sha, hash);
    for (DWORD i = 0; i < sizeof(hash); ++i) {
        change->hash[i*2] = hex[hash[i] >> 4];
        change->hash[i*2+1] = hex[hash[i] & 15];
    }
    change->hash[64] = 0;
    change->size = size;
    return 1;
}

static const char retail_active[] = RETAIL_STORE "\\active.ok";
static const char retail_commit[] = RETAIL_STORE "\\commit.ok";
static const char retail_restored[] = RETAIL_STORE "\\restored.ok";
static const char retail_plan_path[] = RETAIL_STORE "\\plan.bin";

#ifdef UIX_COMBINED_INSTALLER
static int cleanup_committed_retail(void)
{
    static const char cleanup[] = RETAIL_STORE "-committed";
    apply_step("remove previously renamed retail staging", cleanup);
    if (!remove_legacy_path(cleanup, 1, 0)) goto error;
    apply_step("check retail commit marker", retail_commit);
    int committed = native_exists(retail_commit);
    if (!committed) return 1;
    if (committed < 0 || native_exists(retail_restored) != 0) goto error;

    char hash[65] = {0};
    if (!retail_record(retail_commit, hash, 64, 0) || !same_text(hash, RETAIL_MANIFEST_HASH) ||
        !retail_record(retail_active, hash, 64, 0) || !same_text(hash, RETAIL_MANIFEST_HASH))
        goto error;

    AnsiString name = native_name(RETAIL_STORE);
    ObjectAttributes attributes = {0, &name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    HANDLE directory;
    apply_step("open committed retail staging for rename", RETAIL_STORE);
    apply_status = (DWORD)NtOpenFile_(&directory, 0x110000, &attributes, &io, 7, 0x4021);
    if ((int)apply_status < 0) goto error;
    NativeRename rename = {0};
    rename.destination = native_name(cleanup);
    apply_step("rename committed retail staging", RETAIL_STORE);
    apply_status = (DWORD)NtSetInfo_(directory, &io, &rename, sizeof(rename), 10);
    DWORD closed = (DWORD)NtClose_(directory);
    if ((int)apply_status < 0) goto error;
    if (closed) { apply_status = closed; goto error; }
    apply_step("remove committed retail staging", cleanup);
    if (remove_legacy_path(cleanup, 1, 0)) return 1;
error:
    record_apply_error();
    return 0;
}

static int retail_recovery_is_repair(void)
{
    return retail_record(retail_plan_path, &retail_plan, sizeof(retail_plan), 0) &&
           !retail_plan.manifest[64] &&
           same_text(retail_plan.manifest, RETAIL_MANIFEST_HASH) &&
           retail_plan.repair == 1;
}
#endif

#if defined(UIX_COMBINED_INSTALLER) && defined(UIX_TRUSTED_INSTALLER)
static const char retail_archive_name[] = "UIX-Lite-Offline-Retail-5960.uixrestore";

/* Negative means a local path could not be read. Let the worker report it
   without trying to start the stock Live download task. */
static int find_retail_archive(char* path, DWORD capacity)
{
    if (!installer_standalone || !set_local_release_root() ||
        !local_release_path(path, capacity, retail_archive_name)) return 0;
    return native_exists(path);
}

static void* open_retail_archive(const char* path, int32_t* size)
{
    return open_archive_with_limit(path, size, 268435456u);
}

static unzFile retail_zip(const char* path, ZIPFILE* state)
{
    return unzOpen(path, 0, 0, state, open_retail_archive, stage_read, stage_seek, stage_close);
}

static int validate_retail_archive(const char* path)
{
    ZIPFILE state;
    unzFile zip = retail_zip(path, &state);
    if (!zip) return 0;
    /* The build verifies the signature with the retail key and pins both
       files by hash. Offline setup accepts exactly this signed manifest. */
    int ok = read_local_zip(zip, "manifest.ini", RETAIL_MANIFEST_SIZE, RETAIL_MANIFEST_HASH, 0, 0) &&
             read_local_zip(zip, "manifest.sig", 256, RETAIL_MANIFEST_SIG_HASH, 0, 0);
    return unzClose(zip) == UNZ_OK && ok;
}
#endif

static DWORD retail_transaction(int recovery, const BYTE* repair, int restore_target)
{
    (void)restore_target;
    static char manifest_record[] = RETAIL_MANIFEST_HASH;
    char target[200], temp[80];
    char backup[] = RETAIL_STORE "\\old000.bin";
    char staged[] = RETAIL_STORE "\\new000.bin";
    char intent[] = RETAIL_STORE "\\intent000.ok";
    char marker = 1;
#if defined(UIX_RETAIL_RECOVERY) || defined(UIX_COMBINED_INSTALLER)
    if (recovery) {
    char hash[65] = {0};
    if (native_exists(retail_commit) != 0 || native_exists(retail_restored) != 0 ||
        !retail_record(retail_active, hash, 64, 0) || !same_text(hash, manifest_record) ||
        !retail_record(retail_plan_path, &retail_plan, sizeof(retail_plan), 0) ||
        retail_plan.manifest[64] || !same_text(retail_plan.manifest, manifest_record) ||
        retail_plan.alternate_dashboard > 1 || retail_plan.repair > 1) return 17;
    BYTE issued[RETAIL_COUNT];
    DWORD pending = 0;
    for (DWORD i = 0; i < RETAIL_COUNT; ++i) {
        retail_digits(intent + sizeof(RETAIL_STORE) - 1 + 7, i);
        int marked = native_exists(intent);
        if (marked < 0) return 20;
        issued[i] = (BYTE)marked;
        pending += (DWORD)marked;
    }
    // During recovery the retail progress callback counts verified files.
    expected_size = pending;
    for (DWORD n = RETAIL_COUNT; n; --n) {
        DWORD i = n - 1;
        if (!issued[i]) continue;
        retail_digits(intent + sizeof(RETAIL_STORE) - 1 + 7, i);
        if (!retail_record(intent, &marker, 1, 0) || marker != 1) return 20;
        const RetailSpec* spec = &retail_specs[i];
        const RetailChange* change = &retail_plan.change[i];
        if (change->action < RETAIL_CREATE || change->action > RETAIL_REMOVE ||
            (spec->policy != 0) != (change->action == RETAIL_REMOVE) || change->hash[64] ||
            change->size > 67108864) return 20;
        if (change->action != RETAIL_CREATE) {
            for (DWORD j = 0; j < 64; ++j)
                if (hex_digit(change->hash[j]) < 0) return 20;
        }
        retail_paths(i, target, temp, 1);
        if (retail_live_original(target, change)) {
            ++downloaded;
            continue;
        }
        if (change->action == RETAIL_CREATE) {
            if (!digest_file(target, 1, spec->size, spec->digest) || !retail_delete(target)) return 20;
        } else {
            if (change->action == RETAIL_REMOVE ? native_exists(target) != 0 :
                !digest_file(target, 1, spec->size, spec->digest)) return 20;
            retail_digits(backup + sizeof(RETAIL_STORE) - 1 + 4, i);
            if (!digest_file(backup, 1, change->size, change->hash) || native_exists(temp) != 0 ||
                !retail_parents(target) ||
                !copy_and_swap(backup, temp, target, change->size, change->hash, change->action == RETAIL_REPLACE)) return 20;
        }
        ++downloaded;
    }
    return retail_record(retail_restored, manifest_record, 64, 1) ? 29 : 20;
    }
#endif
#ifndef UIX_RETAIL_RECOVERY
    (void)recovery;
#ifdef UIX_COMBINED_INSTALLER
    if (restore_target) {
        if (restore_target == RESTORE_INACCESSIBLE || dashboard_restore_target() != restore_target)
            return 32;
        retail_plan.alternate_dashboard = restore_target == RESTORE_ALTERNATE;
    } else
#endif
    if (dashboard_layout(&retail_plan.alternate_dashboard) == INSTALLER_UNKNOWN) return 32;
#if defined(UIX_COMBINED_INSTALLER) && defined(UIX_TRUSTED_INSTALLER)
    char archive_path[sizeof(local_release_root) + sizeof(retail_archive_name)];
    int offline = find_retail_archive(archive_path, sizeof(archive_path));
    if (offline < 0 || (offline && !validate_retail_archive(archive_path))) return 13;
    if (!offline)
#endif
    {
        const char* manifest_url = "releases/retail-5960/manifest.ini";
        static char served_manifest[RETAIL_MANIFEST_SIZE];
        int fetched = fetch_file(manifest_url, RETAIL_MANIFEST_SIZE, RETAIL_MANIFEST_HASH, served_manifest, 0);
        if (!fetched && http_wait == 0)
            fetched = fetch_file(manifest_url, RETAIL_MANIFEST_SIZE, RETAIL_MANIFEST_HASH, served_manifest, 0);
        if (!fetched) { log_http_failure(manifest_url); return 13; }
    }
    HANDLE directory;
    int status = open_live(&directory, RETAIL_STORE, 1);
    if (status >= 0) {
        NtClose_(directory);
#ifdef UIX_COMBINED_INSTALLER
        if (repair && native_exists(retail_active) == 1 &&
            ((native_exists(retail_commit) == 1 && native_exists(retail_restored) == 0) ||
             (native_exists(retail_restored) == 1 && native_exists(retail_commit) == 0))) {
            char archive[] = RETAIL_STORE "-00";
            if (!archive_transaction_directory(RETAIL_STORE, archive, 0)) return 10;
            status = open_live(&directory, RETAIL_STORE, 1);
            if (status >= 0) { NtClose_(directory); return 10; }
        } else
#endif
            return 10;
    }
    if (!absent(status)) return 10;
    unsigned long long free_c, free_e, need_c = 0, need_e = 0;
    DWORD cluster_c, cluster_e;
    if (!volume_info(0, &free_c, &cluster_c) || !volume_info(1, &free_e, &cluster_e)) return 11;
    need_e = (RETAIL_COUNT + 12) * (unsigned long long)cluster_e + sizeof(retail_plan);
    unsigned changed = 0;
    DWORD download_bytes = 0;
    DWORD e_temp = 0;
    for (DWORD i = 0; i < RETAIL_COUNT; ++i) {
        const RetailSpec* spec = &retail_specs[i];
        if (repair && !repair[i]) continue;
#ifdef UIX_COMBINED_INSTALLER
        if (repair && release_manages_retail_path(spec->destination)) continue;
#endif
        // The restore may purge system-partition assets only. Keep all of T:.
        if (spec->policy && spec->destination[0] != 'C') continue;
        RetailChange* change = &retail_plan.change[i];
        retail_paths(i, target, temp, 0);
        int exists = retail_stat(target, change);
        if (exists < 0) return 11;
        if (spec->policy) {
            if (!exists || !retail_owned(spec->digest, change->hash)) continue;
            change->action = RETAIL_REMOVE;
        } else {
            if (exists && change->size == spec->size && same_text(change->hash, spec->digest)) continue;
            change->action = exists ? RETAIL_REPLACE : RETAIL_CREATE;
            need_c += spec->size + (unsigned long long)cluster_c;
            need_e += spec->size + (unsigned long long)cluster_e;
            if (spec->size > 0xffffffffu - download_bytes) return 12;
            download_bytes += spec->size;
        }
        if (exists) {
            need_e += change->size + (unsigned long long)cluster_e;
            if (spec->destination[0] == 'E' && change->size > e_temp) e_temp = change->size;
        }
        ++changed;
    }
    if (!changed) return 14;
    if (free_c < need_c || free_e < need_e + e_temp + cluster_e) return 12;
    if (!native_create(&directory, RETAIL_STORE, 1) || NtClose_(directory) != 0) return 10;
    expected_size = download_bytes;
    retail_copy(retail_plan.manifest, manifest_record);
    retail_plan.repair = repair != 0;
    for (DWORD i = 0; i < RETAIL_COUNT; ++i) {
        const RetailSpec* spec = &retail_specs[i];
        const RetailChange* change = &retail_plan.change[i];
        if (!change->action) continue;
        retail_paths(i, target, temp, 0);
        if (!retail_live_original(target, change)) return 17;
        if (change->action != RETAIL_CREATE) {
            HANDLE file;
            retail_digits(backup + sizeof(RETAIL_STORE) - 1 + 4, i);
            char hash[65];
            if (open_live(&file, target, 0) < 0) return 16;
            int copied = copy_original(file, backup, change->size, hash);
            if (NtClose_(file) != 0 || !copied || !same_text(hash, change->hash)) return 16;
        }
        if (!spec->policy) {
            HANDLE file;
            char url[] = "releases/retail-5960/payload/file000.bin";
            retail_digits(url + sizeof(url) - 8, i - RETAIL_REMOVE_COUNT);
            retail_digits(staged + sizeof(RETAIL_STORE) - 1 + 4, i);
            if (!native_create(&file, staged, 0)) return 5;
            int ok;
#if defined(UIX_COMBINED_INSTALLER) && defined(UIX_TRUSTED_INSTALLER)
            if (offline) {
                ZIPFILE state;
                unzFile zip = retail_zip(archive_path, &state);
                ok = zip && read_local_zip(zip, url + sizeof("releases/retail-5960/") - 1,
                                           spec->size, spec->digest, 0, file);
                if (zip && unzClose(zip) != UNZ_OK) ok = 0;
            } else
#endif
            {
                ok = fetch_file(url, spec->size, spec->digest, 0, file);
                if (!ok) log_http_failure(url);
            }
            int close_ok = (ok ? flush_handle(file) : 0);
            if (NtClose_(file) != 0 || !close_ok || !digest_file(staged, 1, spec->size, spec->digest)) return 15;
        }
    }
    if (!retail_record(retail_plan_path, &retail_plan, sizeof(retail_plan), 1) ||
        !retail_record(retail_active, manifest_record, 64, 1)) return 17;
    for (DWORD i = 0; i < RETAIL_COUNT; ++i) {
        const RetailSpec* spec = &retail_specs[i];
        const RetailChange* change = &retail_plan.change[i];
        if (!change->action) continue;
        retail_paths(i, target, temp, 0);
        retail_digits(intent + sizeof(RETAIL_STORE) - 1 + 7, i);
        retail_digits(staged + sizeof(RETAIL_STORE) - 1 + 4, i);
        if (!retail_live_original(target, change) || native_exists(temp) != 0 ||
            !retail_record(intent, &marker, 1, 1)) return 20;
        if (spec->policy) {
            if (!retail_delete(target) || native_exists(target) != 0) return 20;
        } else if (!retail_parents(target) ||
                   !copy_and_swap(staged, temp, target, spec->size, spec->digest,
                                  change->action == RETAIL_REPLACE)) return 20;
#ifdef UIX_RETAIL_INTERRUPT
        if (same_text(spec->destination, "C:\\xodash\\update.xbe"))
            return retail_record(RETAIL_STORE "\\cut.ok", manifest_record, 64, 1) ? 30 : 20;
#endif
    }
    return retail_record(retail_commit, manifest_record, 64, 1) ? 28 : 20;
#else
    return 17;
#endif
}
