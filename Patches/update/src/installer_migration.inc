/* Supplemental, locally sourced files in the signed install transaction. */
#include "legacy_config.h"

#define MIGRATION_CONFIG "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite\\"
#define MIGRATION_TITLE "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\"
#define MIGRATION_BACKUP "T:\\uixbackup\\"
#define MIGRATION_STAGE "T:\\uixdelta\\"

static const struct {
    const char *target, *temporary, *staged, *original, *intent;
} migration_files[] = {
    {MIGRATION_CONFIG "config.ini", MIGRATION_CONFIG "uixcfg.new",
     MIGRATION_STAGE "migration-config.ini", MIGRATION_BACKUP "migration-config.ini",
     MIGRATION_BACKUP "migration-config.ok"},
    {MIGRATION_CONFIG "TitleNames.ini", MIGRATION_CONFIG "uixtitle.new",
     MIGRATION_STAGE "migration-titles.ini", 0, MIGRATION_BACKUP "migration-titles.ok"},
    {MIGRATION_TITLE "version", MIGRATION_TITLE "uixver.new",
     MIGRATION_STAGE "migration-version.ini", MIGRATION_BACKUP "migration-version.ini",
     MIGRATION_BACKUP "migration-version.ok"}
};
#define MIGRATION_FILE_COUNT (sizeof(migration_files) / sizeof(migration_files[0]))

typedef struct {
    DWORD size, old_size, replaces;
    char digest[65], old_digest[65];
} MigrationFile;

typedef struct {
    char manifest[65];
    DWORD purge_legacy;
    MigrationFile files[MIGRATION_FILE_COUNT];
} MigrationPlan;

static const char migration_plan_path[] = MIGRATION_BACKUP "migration-plan.bin";

static int read_migration_config(const char* native, char* buffer, DWORD capacity,
                                 DWORD* length)
{
    HANDLE file;
    int status = open_live(&file, native, 0);
    *length = 0;
    if (status < 0) return absent(status) ? 0 : -1;
    DWORD size = SetFilePointer_(file, 0, 0, 2);
    int ok = size <= capacity && SetFilePointer_(file, 0, 0, 0) == 0 &&
             (!size || (ReadFile_(file, buffer, size, length, 0) && *length == size));
    return NtClose_(file) == 0 && ok ? 1 : -1;
}

static void migration_digest(const char* bytes, DWORD length, char digest[65])
{
    static const char hex[] = "0123456789abcdef";
    Sha256 sha;
    BYTE sum[32];
    sha256_init(&sha);
    sha256_update(&sha, (const BYTE*)bytes, length);
    sha256_final(&sha, sum);
    for (DWORD i = 0; i < sizeof(sum); ++i) {
        digest[2*i] = hex[sum[i] >> 4];
        digest[2*i+1] = hex[sum[i] & 15];
    }
    digest[64] = 0;
}

static const char legacy_config[] = "\\Device\\Harddisk0\\Partition2\\UIX Configs\\config.ini";
static const char legacy_titles[] = "\\Device\\Harddisk0\\Partition2\\UIX Configs\\TitleNames.ini";
static const char legacy_skins[] = "\\Device\\Harddisk0\\Partition2\\UIX Configs\\Skins";

static int legacy_skins_present(void)
{
    HANDLE directory;
    int status = open_live(&directory, legacy_skins, 1);
    if (status < 0) return absent(status) ? 0 : -1;
    return NtClose_(directory) == 0 ? 1 : -1;
}

static int legacy_migration_needed(void)
{
    int config = native_exists(legacy_config), titles = native_exists(legacy_titles);
    int skins = legacy_skins_present();
    if (config < 0 || titles < 0 || skins < 0) return -1;
    return config || titles || skins;
}

static int prepare_installer_migration(int migrate_legacy)
{
    MigrationPlan plan = {0};
    memcpy(plan.manifest, UIX_MANIFEST_SHA256, sizeof(plan.manifest));
    plan.purge_legacy = migrate_legacy;
    MigrationFile* config = &plan.files[0];

    DWORD source_size = 0, live_size;
    int legacy = migrate_legacy ?
        read_migration_config(legacy_config, staging_manifest, sizeof(staging_manifest),
                              &source_size) : 0;
    if (legacy < 0) return 0;
    if (migrate_legacy) {
        int live = read_migration_config(migration_files[0].target, transfer, sizeof(transfer),
                                         &live_size);
        if (live < 0) return 0;
        config->old_size = live_size;
        config->replaces = live;
        if (live) {
            migration_digest(transfer, live_size, config->old_digest);
            if (!write_record(migration_files[0].original, transfer, live_size)) return 0;
        }
        if (!legacy_merge((LegacySpan){staging_manifest, source_size}, transfer,
                          sizeof(transfer), &live_size)) return 0;
        if (!legacy_merge(LEGACY_LITERAL("[default]\r\nCurrentSkin=Stock\r\n"), transfer,
                          sizeof(transfer), &live_size)) return 0;
        if (config->old_size != live_size) {
            config->size = live_size;
            migration_digest(transfer, live_size, config->digest);
            if (!write_record(migration_files[0].staged, transfer, live_size)) return 0;
        }
    }

    int title_exists = migrate_legacy ? native_exists(migration_files[1].target) : 1;
    if (title_exists < 0) return 0;
    if (!title_exists) {
        HANDLE file;
        int status = open_live(&file, legacy_titles, 0);
        if (status >= 0) {
            DWORD size = SetFilePointer_(file, 0, 0, 2);
            int ok = size <= 67108864u && SetFilePointer_(file, 0, 0, 0) == 0;
            if (ok && size) {
                plan.files[1].size = size;
                ok = copy_original(file, migration_files[1].staged, size, plan.files[1].digest);
            }
            if (NtClose_(file) != 0 || !ok) return 0;
        } else if (!absent(status)) return 0;
    }

    static const char version_prefix[] = "[default]\r\nversion=0.6.";
#ifdef UIX_TRUSTED_INSTALLER
    const char* channel = installer_channel;
#else
    const char* channel = same_text(UIX_SIGNED_CHANNEL, "stable") ? "stable" : "testing";
#endif
    const char* suffix = "\r\nChannel=";
    char version[64];
    DWORD length = sizeof(version_prefix) - 1;
    memcpy(version, version_prefix, length);
    memcpy(version + length, installer_build_date, 6);
    length += 6;
    while (*suffix) version[length++] = *suffix++;
    while (*channel) version[length++] = *channel++;
    version[length++] = '\r';
    version[length++] = '\n';

    MigrationFile* stamp = &plan.files[2];
    int has_version = read_migration_config(migration_files[2].target, transfer,
                                            sizeof(transfer), &stamp->old_size);
    if (has_version < 0) return 0;
    if (!has_version || stamp->old_size != length || memcmp(transfer, version, length)) {
        stamp->replaces = has_version;
        if (has_version) {
            migration_digest(transfer, stamp->old_size, stamp->old_digest);
            if (!write_record(migration_files[2].original, transfer, stamp->old_size)) return 0;
        }
        stamp->size = length;
        migration_digest(version, length, stamp->digest);
        if (!write_record(migration_files[2].staged, version, length)) return 0;
    }
    return write_record(migration_plan_path, (const char*)&plan, sizeof(plan));
}

static int migration_valid_hash(const char hash[65])
{
    if (hash[64]) return 0;
    for (DWORD i = 0; i < 64; ++i)
        if (hex_digit(hash[i]) < 0) return 0;
    return 1;
}

static int read_migration_plan(MigrationPlan* plan)
{
    int exists = dos_exists(migration_plan_path);
    if (exists != 1) return exists;
    char raw[sizeof(MigrationPlan) + 1];
    DWORD used;
    if (!read_record(migration_plan_path, raw, sizeof(raw), &used) || used != sizeof(*plan))
        return -1;
    memcpy(plan, raw, sizeof(*plan));
    return !plan->manifest[64] && same_text(plan->manifest, UIX_MANIFEST_SHA256) &&
           plan->purge_legacy <= 1 ? 1 : -1;
}

static int installer_has_legacy_plan(void)
{
    MigrationPlan plan;
    return read_migration_plan(&plan) == 1 && plan.purge_legacy;
}

static int installer_migration_space(unsigned long long available, DWORD cluster)
{
    MigrationPlan plan;
    int state = read_migration_plan(&plan);
    if (state != 1) return state == 0 ? 1 : -1;
    unsigned long long journal = (MIGRATION_FILE_COUNT + 1ull) * cluster;
    if (available < journal) return 0;
    available -= journal;
    for (DWORD index = 0; index < MIGRATION_FILE_COUNT; ++index) {
        const MigrationFile* file = &plan.files[index];
        if (!file->size) continue;
        if (file->size > 67108864u || file->replaces > (index != 1) ||
            file->old_size > sizeof(transfer)) return -1;
        unsigned long long incoming = ((file->size - 1) / cluster + 1ull) * cluster;
        unsigned long long outgoing = file->replaces && file->old_size ?
            ((file->old_size - 1) / cluster + 1ull) * cluster : 0;
        if (available < incoming) return 0;
        available = available - incoming + outgoing;
    }
    return 1;
}

static int installer_migration(int rollback)
{
    MigrationPlan plan;
    int exists = read_migration_plan(&plan);
    if (exists != 1) return exists == 0;
    for (DWORD step = 0; step < MIGRATION_FILE_COUNT; ++step) {
        DWORD index = rollback ? MIGRATION_FILE_COUNT - 1 - step : step;
        MigrationFile* record = &plan.files[index];
        if (!record->size) continue;
        if (record->size > 67108864u || record->replaces > (index != 1) ||
            !migration_valid_hash(record->digest) ||
            (record->replaces && (record->old_size > sizeof(transfer) ||
                                  !migration_valid_hash(record->old_digest)))) return 0;
        const char* target = migration_files[index].target;
        const char* temporary = migration_files[index].temporary;
        const char* staged = migration_files[index].staged;
        const char* original = migration_files[index].original;
        const char* intent = migration_files[index].intent;
        if (rollback) {
            int pending = dos_exists(intent);
            if (pending < 0) return 0;
            if (!pending) continue;
        }

        apply_step(rollback ? "verify migration rollback destination" : "verify migration destination", target);
        int target_state = native_exists(target);
        int temp_state = native_exists(temporary);
        if (target_state < 0 || temp_state < 0 || (!rollback && temp_state)) return 0;
        if (temp_state) {
            AnsiString name = native_name(temporary);
            ObjectAttributes attributes = {0, &name, 0x40};
            if (NtDelete_(&attributes) != 0) return 0;
        }
        int original_live = record->replaces ?
            digest_file(target, 1, record->old_size, record->old_digest) : !target_state;
        if (rollback) {
            if (original_live) continue;
            if (!digest_file(target, 1, record->size, record->digest)) {
                // The dashboard can add settings or title names before recovery.
                // Preserve an edited file that did not exist before the install.
                if (index < 2 && !record->replaces && target_state == 1) continue;
                return 0;
            }
            if (record->replaces) {
                if (!digest_file(original, 0, record->old_size, record->old_digest) ||
                    !copy_and_swap(original, temporary, target, record->old_size,
                                   record->old_digest, 1)) return 0;
            } else {
                AnsiString name = native_name(target);
                ObjectAttributes attributes = {0, &name, 0x40};
                if (NtDelete_(&attributes) != 0) return 0;
            }
        } else {
            char parent[200];
            memcpy(parent, target, strlen(target) + 1);
            if (!original_live || !digest_file(staged, 0, record->size, record->digest) ||
                (record->replaces && !digest_file(original, 0, record->old_size,
                                                 record->old_digest)) ||
                !prepare_parents(parent) || !write_record(intent, "INTENT\r\n", 8) ||
                !copy_and_swap(staged, temporary, target, record->size, record->digest,
                               record->replaces)) return 0;
        }
    }
    return 1;
}

#define NtQueryMigrationDir_ ((int (STDCALL *)(HANDLE,HANDLE,void*,void*,IO_STATUS_BLOCK*,void*,DWORD,DWORD,AnsiString*,int))(*(void**)0x12128))

typedef struct {
    DWORD next, index;
    unsigned long long times_and_sizes[6];
    DWORD attributes, length;
    char name[43];
} MigrationDirectoryEntry;

static int remove_legacy_path(const char* path, int directory, DWORD depth)
{
    if (depth > 16) return 0;
    AnsiString name = native_name(path);
    ObjectAttributes attributes = {0, &name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    HANDLE handle;
    int status = NtOpenFile_(&handle, 0x110100u | (directory ? 1u : 0u),
                             &attributes, &io, 7, directory ? 0x4021 : 0x4060);
    if (status < 0) return absent(status);

    int ok = 1;
    int restart = 1;
    while (directory && ok) {
        MigrationDirectoryEntry entry;
        status = NtQueryMigrationDir_(handle, 0, 0, 0, &io, &entry, sizeof(entry),
                                      1, 0, restart);
        restart = 0;
        if ((DWORD)status == 0x80000006u || (DWORD)status == 0xc000000fu) break;
        if (status < 0 || !entry.length || entry.length > 42) { ok = 0; break; }
        if (entry.name[0] == '.' &&
            (entry.length == 1 || (entry.length == 2 && entry.name[1] == '.'))) continue;
        char child[256];
        DWORD prefix = name.length;
        if (prefix + 1 + entry.length >= sizeof(child)) { ok = 0; break; }
        memcpy(child, path, prefix);
        child[prefix++] = '\\';
        for (DWORD j = 0; j < entry.length; ++j) {
            char c = entry.name[j];
            if (!c || c == '\\' || c == '/' || c == ':') { ok = 0; break; }
            child[prefix + j] = c;
        }
        child[prefix + entry.length] = 0;
        if (ok) ok = remove_legacy_path(child, (entry.attributes & 0x10) != 0, depth + 1);
        // Deletion can invalidate the directory cursor on FATX.
        restart = 1;
    }
    if (ok) {
        BYTE remove = 1;
        status = NtSetInfo_(handle, &io, &remove, sizeof(remove), 13);
        if (status < 0) {
            DWORD basic[10] = {0};
            basic[8] = FILE_ATTRIBUTE_NORMAL;
            if (NtSetInfo_(handle, &io, basic, sizeof(basic), 4) >= 0)
                status = NtSetInfo_(handle, &io, &remove, sizeof(remove), 13);
        }
        ok = status >= 0;
    }
    return NtClose_(handle) == 0 && ok;
}

/* The dashboard transaction is already committed. Copy missing skin assets
   atomically so restarting setup can finish the merge from the intact source. */
static int merge_legacy_skin_file(const char* source, const char* destination)
{
    static const char stage[] = MIGRATION_STAGE "migration-skin.bin";
    static const char temp[] = "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\uixdelta\\migration-skin.new";
    int exists = native_exists(destination);
    if (exists != 0) return exists == 1;
    if (!remove_legacy_path("\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\uixdelta\\migration-skin.bin", 0, 0) ||
        !remove_legacy_path(temp, 0, 0)) return 0;
    HANDLE input;
    if (open_live(&input, source, 0) < 0) return 0;
    DWORD length = SetFilePointer_(input, 0, 0, 2);
    char digest[65];
    int ok = length != 0xffffffffu && SetFilePointer_(input, 0, 0, 0) == 0 &&
             copy_original(input, stage, length, digest);
    if (NtClose_(input) != 0 || !ok) return 0;
    return copy_and_swap(stage, temp, destination, length, digest, 0);
}

static int merge_legacy_skins(const char* source, const char* destination, DWORD depth)
{
    if (depth > 16) return 0;
    HANDLE input, output;
    if (open_live(&input, source, 1) < 0) return 0;
    int status = open_live(&output, destination, 1);
    int ok = (status >= 0 || (absent(status) && native_create(&output, destination, 1))) &&
             NtClose_(output) == 0;
    IO_STATUS_BLOCK io = {0, 0};
    int restart = 1;
    DWORD source_len = strlen(source), destination_len = strlen(destination);
    while (ok) {
        MigrationDirectoryEntry entry;
        status = NtQueryMigrationDir_(input, 0, 0, 0, &io, &entry, sizeof(entry), 1, 0, restart);
        restart = 0;
        if ((DWORD)status == 0x80000006u || (DWORD)status == 0xc000000fu) break;
        if (status < 0 || !entry.length || entry.length > 42) { ok = 0; break; }

        LegacySpan item = {entry.name, entry.length};
        if (legacy_equals(item, LEGACY_LITERAL(".")) || legacy_equals(item, LEGACY_LITERAL("..")))
            continue;
        int directory = (entry.attributes & 0x10) != 0;
        if (!depth && directory &&
            (legacy_equals(item, LEGACY_LITERAL("Stock")) || legacy_equals(item, LEGACY_LITERAL("Stock2"))))
            continue;

        char from[256], to[256];
        if (source_len + entry.length + 2 > sizeof(from) ||
            destination_len + entry.length + 2 > sizeof(to)) { ok = 0; break; }
        for (DWORD j = 0; j < entry.length; ++j)
            if (!entry.name[j] || entry.name[j] == '\\' || entry.name[j] == '/' ||
                entry.name[j] == ':') { ok = 0; break; }
        if (!ok) break;
        memcpy(from, source, source_len);
        memcpy(to, destination, destination_len);
        from[source_len] = to[destination_len] = '\\';
        memcpy(from + source_len + 1, entry.name, entry.length);
        memcpy(to + destination_len + 1, entry.name, entry.length);
        from[source_len + 1 + entry.length] = to[destination_len + 1 + entry.length] = 0;
        ok = directory ? merge_legacy_skins(from, to, depth + 1) :
                         merge_legacy_skin_file(from, to);
    }
    return NtClose_(input) == 0 && ok;
}

/* Keep legacy sources in place until the committed marker is durable.
   An interrupted cleanup can resume without applying the release again. */
static int finish_installer_migration(void)
{
    MigrationPlan plan;
    int state = read_migration_plan(&plan);
    if (state != 1) return state == 0;
    static const char cleaned[] = MIGRATION_BACKUP "migration-cleaned.ok";
    state = dos_exists(cleaned);
    if (state != 0) {
        char record[12];
        DWORD used;
        return state == 1 && read_record(cleaned, record, sizeof(record), &used) &&
               used == 9 && same_text(record, "CLEANED\r\n");
    }
    static const char skin[] = "\\Device\\Harddisk0\\Partition2\\xboxdashdata.185ead00\\skin.xip";
    static const char settings[] = "\\Device\\Harddisk0\\Partition2\\UIX Configs";
    static const char presence[] = "\\Device\\Harddisk0\\Partition2\\Discord Presence";
    if (plan.purge_legacy) {
        int skins = legacy_skins_present();
        if (skins < 0 || (skins && !merge_legacy_skins(legacy_skins, MIGRATION_CONFIG "Skins", 0)) ||
            !remove_legacy_path(skin, 0, 0) || !remove_legacy_path(settings, 1, 0) ||
            !remove_legacy_path(presence, 1, 0)) return 0;
    }

    static const struct { const char *scene, *native; } updaters[] = {
        {"C:\\xboxdashdata.185ead00\\update.xip",
         "\\Device\\Harddisk0\\Partition2\\xboxdashdata.185ead00\\update.xip"},
        {"C:\\xboxdashdata.185ead00\\toolbox.xip",
         "\\Device\\Harddisk0\\Partition2\\xboxdashdata.185ead00\\toolbox.xip"}
    };
    for (DWORD i = 0; i < sizeof(updaters) / sizeof(updaters[0]); ++i) {
        // A release that explicitly installs either name still owns that path.
        DWORD spec = 0;
        while (spec < UIX_APPLY_COUNT &&
               !same_text(apply_specs[spec].target, updaters[i].scene)) ++spec;
        if (spec != UIX_APPLY_COUNT) continue;
        HANDLE file;
        int status = open_live(&file, updaters[i].native, 0);
        if (status < 0) {
            if (!absent(status)) return 0;
            continue;
        }
        char magic[4];
        DWORD got = 0;
        int ok = ReadFile_(file, magic, sizeof(magic), &got, 0);
        if (NtClose_(file) != 0 || !ok) return 0;
        if (got == sizeof(magic) && !memcmp(magic, "XBEH", sizeof(magic)) &&
            !remove_legacy_path(updaters[i].native, 0, 0)) return 0;
    }
    return write_record(cleaned, "CLEANED\r\n", 9);
}
