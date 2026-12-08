/* Apply and recover a verified release using its staged transaction records. */
#include <string.h>
#ifndef UIX_TRUSTED_INSTALLER
typedef struct {
    const char *target, *digest;
    DWORD size, order;
    int if_missing;
} ApplySpec;

static const ApplySpec apply_specs[UIX_MANIFEST_COUNT] = {
#include "apply_release.h"
};
#endif
typedef struct { DWORD index, old_size; int create, alternate_dashboard; char old_hash[65]; } PreparedChange;
static PreparedChange apply_changes[UIX_MANIFEST_COUNT];
static DWORD change_count;
#ifdef UIX_INSTALLER_TEST
static int installer_migration(int rollback);
static int installer_has_legacy_plan(void);
static int installer_migration_space(unsigned long long available, DWORD cluster);
#endif

static int read_record(const char* path, char* buffer, DWORD capacity, DWORD* length)
{
    HANDLE file = CreateFileA_(path, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == (HANDLE)-1) return 0;
    DWORD size = SetFilePointer_(file, 0, 0, 2);
    int ok = size > 0 && size < capacity && SetFilePointer_(file, 0, 0, 0) == 0 &&
             ReadFile_(file, buffer, size, length, 0) && *length == size;
    NtClose_(file);
    if (ok) buffer[size] = 0;
    return ok;
}

#ifdef UIX_TRUSTED_INSTALLER
static int load_saved_manifest(void)
{
    DWORD length, sig_length, count;
    char sig[sizeof(detached_signature) + 1];
    if (!read_record("T:\\uixbackup\\manifest.ini", staging_manifest, sizeof(staging_manifest), &length) ||
        !read_record("T:\\uixbackup\\manifest.sig", sig, sizeof(sig), &sig_length) ||
        sig_length != sizeof(detached_signature)) return 0;
    memcpy(detached_signature, sig, sig_length);
    return verify_metadata(staging_manifest, length) && read_trusted_header(length, &count) &&
           bind_trusted_manifest(count, length);
}
#endif

static int dos_exists(const char* path)
{
    HANDLE h = CreateFileA_(path, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (h != (HANDLE)-1) { NtClose_(h); return 1; }
    DWORD error = socket_error();
    return error == 2 || error == 3 ? 0 : -1;
}

static void indexed(char* path, DWORD digit, DWORD index)
{
    path[digit] = (char)('0'+index/10);
    path[digit+1] = (char)('0'+index%10);
}

static int load_prepared_changes(void)
{
    DWORD used = 0;
    if (!read_record(prepared, plan_log, sizeof(plan_log), &used)) return 0;
    char pinned[65], expected_count[8];
    if (!descriptor_line(plan_log, used, UIX_PREPARED_FORMAT) ||
        !descriptor_line(plan_log, used, "PREPARED ONLY") ||
        !field(plan_log, used, "ManifestSHA256=", pinned, sizeof(pinned)) ||
        !same_text(pinned, UIX_MANIFEST_SHA256) ||
        !field(plan_log, used, "Prepared=", expected_count, sizeof(expected_count))) return 0;
    DWORD total = number(expected_count), order = 0;
    if (total > UIX_APPLY_COUNT) return 0;
    if (!total) {
#ifdef UIX_INSTALLER_TEST
        if (!same_text(expected_count, "0") || !installer_has_legacy_plan()) return 0;
#else
        return 0;
#endif
    }
    for (char* cursor = plan_log; *cursor; ) {
        char *line = cursor, *columns[9];
        DWORD count = 1;
        columns[0] = line;
        while (*cursor && *cursor != '\n') {
            if (*cursor == '\t') {
                if (count == 9) return 0;
                columns[count++] = cursor+1;
                *cursor = 0;
            } else if (*cursor == '\r') *cursor = 0;
            ++cursor;
        }
        if (*cursor == '\n') *cursor++ = 0;
        if (count == 1) continue;
        if (count < 5) return 0;
        const int alternate_dashboard = same_text(columns[2], "C:\\xb0xdash.xbe");
        const char* signed_target = alternate_dashboard ? "C:\\xboxdash.xbe" : columns[2];
        DWORD index = 0;
        while (index < UIX_APPLY_COUNT && !same_text(apply_specs[index].target, signed_target)) ++index;
        if (index == UIX_APPLY_COUNT) return 0;
        const ApplySpec* spec = apply_specs+index;
        DWORD row_order = number(columns[0]);
        if (row_order != spec->order || row_order < order) return 0;
        order = row_order;
        char stage[] = "T:\\uixdelta\\file00.bin", backup[] = "T:\\uixbackup\\file00.bin";
        indexed(stage, 16, index);
        indexed(backup, 17, index);
        if (!same_text(stage, columns[3]) || strlen(columns[4]) != 64 ||
            !zip_same_name((BYTE*)columns[4], (const BYTE*)spec->digest, 64)) return 0;
        for (DWORD i = 0; i < change_count; ++i)
            if (apply_changes[i].index == index) return 0;
        int keep = same_text(columns[1], "KEEP");
        int create = same_text(columns[1], "CREATE");
        if (alternate_dashboard && (keep || create)) return 0;
        if (keep && (!spec->if_missing || count != 5)) return 0;
        if (create && count != 5) return 0;
        if (!keep && !create && (spec->if_missing || count != 8 ||
            !same_text(columns[1], "REPLACE") || !same_text(columns[5], backup) ||
            strlen(columns[7]) != 64)) return 0;
        if (change_count >= total) return 0;
        PreparedChange* change = &apply_changes[change_count++];
        change->index = index;
        change->create = keep ? 2 : create;
        change->alternate_dashboard = alternate_dashboard;
        if (!keep && !create) {
            change->old_size = number(columns[6]);
            if (!change->old_size && !same_text(columns[6], "0")) return 0;
            for (DWORD i = 0; i < 64; ++i) {
                if (hex_digit(columns[7][i]) < 0) return 0;
                change->old_hash[i] = columns[7][i];
            }
            change->old_hash[64] = 0;
        }
    }
    return change_count == total;
}

static void apply_paths(const PreparedChange* change, char* target, char* temporary, int recovery)
{
    DWORD index = change->index;
    const char* dos = change->alternate_dashboard ? "C:\\xb0xdash.xbe" : apply_specs[index].target;
    const char* root = partition(dos[0] == 'E');
    while (*root) { *target++ = *root; *temporary++ = *root++; }
    const char* rest = dos+3;
    while ((*target++ = *rest++)) {}
    char leaf[] = "uix00.new";
    indexed(leaf, 3, index);
    if (recovery) { leaf[6]='o'; leaf[7]='l'; leaf[8]='d'; }
    for (DWORD i = 0; i < sizeof(leaf); ++i) temporary[i] = leaf[i];
}

static int prepare_parents(char* path)
{
    for (char* p = path+strlen(partition(0)); *p; ++p) {
        if (*p != '\\') continue;
        *p = 0;
        HANDLE h;
        apply_step("open parent", path);
        int status = open_live(&h, path, 1);
        apply_status = (DWORD)status;
        int ok = status >= 0 || (absent(status) && native_create(&h, path, 1));
        *p = '\\';
        if (!ok || NtClose_(h) != 0) return 0;
    }
    return 1;
}

static int undo_created(const char* target, const ApplySpec* spec)
{
    int exists = native_exists(target);
    if (exists <= 0) return exists == 0;
    if (!digest_file(target, 1, spec->size, spec->digest)) return 0;
    AnsiString name = native_name(target);
    ObjectAttributes attributes = {0, &name, 0x40};
    apply_step("remove file created by update", target);
    apply_status = (DWORD)NtDelete_(&attributes);
    return apply_status == 0;
}

static int verify_original(const PreparedChange* change, const char* target)
{
    if (change->create) return native_exists(target) == 0;
    return digest_file(target, 1, change->old_size, change->old_hash);
}

static int legacy_apply_pending(void)
{
    int active = dos_exists("Y:\\uixbackup\\planactive.ok");
    if (active != 1) return active;
    int committed = dos_exists("Y:\\uixbackup\\plancommit.ok");
    int restored = dos_exists("Y:\\uixbackup\\planrestore.ok");
    if (committed < 0 || restored < 0 || (committed && restored)) return -1;
    return !committed && !restored;
}

static DWORD apply_manifest_plan(void)
{
    if (legacy_apply_pending() != 0) return 17;
    const char* ready = "T:\\uixbackup\\planactive.ok";
    const char* done = "T:\\uixbackup\\plancommit.ok";
    const char* undone = "T:\\uixbackup\\planrestore.ok";
    apply_step("validate preparation record", prepared);
    if (!load_prepared_changes()) return 17;
    int active = dos_exists(ready), committed_state = dos_exists(done), restored_state = dos_exists(undone);
    if (active < 0 || committed_state < 0 || restored_state < 0) return 17;
#ifdef UIX_INSTALLER_TEST
    if (!active) {
        for (DWORD i = 0; i < change_count; ++i) {
            const PreparedChange* change = &apply_changes[i];
            if (same_text(apply_specs[change->index].target, "C:\\xboxdash.xbe") &&
                change->alternate_dashboard != installer_alternate_dashboard) return 17;
        }
    }
#endif
    if (committed_state) return 18;
    if (restored_state) return 19;
    if (active) {
        char active_hash[66];
        DWORD used;
        if (!read_record(ready, active_hash, sizeof(active_hash), &used) || used != 64 ||
            !same_text(active_hash, UIX_MANIFEST_SHA256)) return 17;
#ifdef UIX_INSTALLER_TEST
        if (!installer_migration(1)) return 20;
#endif
        for (DWORD n = change_count; n; --n) {
#ifdef UIX_SIGNED_APPLY
            signed_work_progress = 50 + 940 * (change_count - n) / change_count;
#endif
            PreparedChange* c = apply_changes+n-1;
            if (c->create == 2) continue;
            char intent[] = "T:\\uixbackup\\intent00.ok";
            indexed(intent, 19, c->index);
            int recorded = dos_exists(intent);
            if (recorded < 0) return 20;
            if (!recorded) continue;
            char target[200], temp[64], backup[] = "T:\\uixbackup\\file00.bin";
            indexed(backup, 17, c->index);
            apply_paths(c, target, temp, 1);
            const ApplySpec* spec = apply_specs+c->index;
            if (c->create) {
                if (!undo_created(target, spec)) return 20;
            } else if (!verify_original(c, target)) {
                int replace = 1;
#ifdef UIX_RESCUE_MISSING_DASH
                // Rescue test: restore a missing dashboard only with its
                // recorded intent, pinned plan and verified original backup.
                if (same_text(spec->target, "C:\\xboxdash.xbe") && native_exists(target) == 0)
                    replace = 0;
#endif
                if ((replace && !digest_file(target, 1, spec->size, spec->digest)) ||
                    !digest_file(backup, 0, c->old_size, c->old_hash) ||
                    !copy_and_swap(backup, temp, target, c->old_size, c->old_hash, replace)) return 20;
            }
        }
        return write_record(undone, "RESTORED\r\n", 10) ? 19 : 20;
    }
#ifdef UIX_RECOVERY
    return 21;
#else
    unsigned long long free_bytes[2];
    DWORD cluster[2];
    if (!volume_info(0, &free_bytes[0], &cluster[0]) ||
        !volume_info(1, &free_bytes[1], &cluster[1])) return 11;
    // Reserve space on T: for intent and completion records.
    unsigned long long journal = (change_count + 3ull) * cluster[1];
    if (free_bytes[1] < journal) return 12;
    free_bytes[1] -= journal;
    for (DWORD i = 0; i < change_count; ++i) {
#ifdef UIX_SIGNED_APPLY
        signed_work_progress = 900 + 40 * i / change_count;
#endif
        PreparedChange* c = apply_changes+i;
        if (c->create == 2) continue;
        char target[200], temp[64], source[] = "T:\\uixdelta\\file00.bin";
        char backup[] = "T:\\uixbackup\\file00.bin";
        indexed(source, 16, c->index);
        indexed(backup, 17, c->index);
        apply_paths(c, target, temp, 0);
        const ApplySpec* spec = apply_specs+c->index;
        if (c->create && spec->if_missing && native_exists(target) == 1) { c->create = 2; continue; }
        int volume = spec->target[0] == 'E';
        DWORD unit = cluster[volume];
        unsigned long long incoming = ((spec->size - 1) / unit + 1ull) * unit;
        unsigned long long outgoing = c->old_size ? ((c->old_size - 1) / unit + 1ull) * unit : 0;
        // Atomic replacement briefly needs both the old file and its new copy.
        if (free_bytes[volume] < incoming) return 12;
        free_bytes[volume] = free_bytes[volume] - incoming + outgoing;
        if (!verify_original(c, target) || native_exists(temp) != 0 ||
            !digest_file(source, 0, spec->size, spec->digest) ||
            (!c->create && !digest_file(backup, 0, c->old_size, c->old_hash))) return 17;
    }
#ifdef UIX_INSTALLER_TEST
    int migration_space = installer_migration_space(free_bytes[1], cluster[1]);
    if (migration_space < 0) return 17;
    if (!migration_space) return 12;
#endif
    if (!write_record(ready, UIX_MANIFEST_SHA256, 64)) return 17;
#ifdef UIX_INTERRUPT_FILES
    DWORD applied = 0;
#endif
    for (DWORD i = 0; i < change_count; ++i) {
#ifdef UIX_SIGNED_APPLY
        signed_work_progress = 940 + 50 * i / change_count;
#endif
        PreparedChange* c = apply_changes+i;
        if (c->create == 2) continue;
        const ApplySpec* spec = apply_specs+c->index;
        char target[200], temp[64], source[] = "T:\\uixdelta\\file00.bin";
        char intent[] = "T:\\uixbackup\\intent00.ok";
        indexed(source, 16, c->index);
        indexed(intent, 19, c->index);
        apply_paths(c, target, temp, 0);
        if (c->create && spec->if_missing && native_exists(target) == 1) continue;
        if (!verify_original(c, target) || !write_record(intent, "INTENT\r\n", 8) ||
            !prepare_parents(target) ||
            !copy_and_swap(source, temp, target, spec->size, spec->digest, !c->create)) return 20;
#ifdef UIX_INTERRUPT_FILES
        if (++applied == UIX_INTERRUPT_FILES) {
#ifdef UIX_SIGNED_APPLY
            static const char checkpoint[] = "STOP: signed manifest checkpoint reached; commit not written.\r\n";
            return write_record("T:\\uixbackup\\interrupt.ok", checkpoint, sizeof(checkpoint) - 1) ? 31 : 20;
#else
            pause_interruption_test("STOP: manifest checkpoint reached; commit not written.\r\n");
            return 20;
#endif
        }
#endif
    }
#ifdef UIX_INSTALLER_TEST
    if (!installer_migration(0)) return 20;
#endif
    return write_record(done, "COMMITTED\r\n", 11) ? 18 : 20;
#endif
}
