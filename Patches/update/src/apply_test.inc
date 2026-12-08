/* Narrow, unsigned apply test for the two actions in the verified prepare log. */
typedef struct {
    BYTE replace;
    HANDLE root;
    AnsiString destination;
} NativeRename;
#define NtCreateFile_ ((int (STDCALL *)(HANDLE*,DWORD,ObjectAttributes*,IO_STATUS_BLOCK*,void*,DWORD,DWORD,DWORD,DWORD))(*(void**)0x1207c))
#define NtSetInfo_ ((int (STDCALL *)(HANDLE,IO_STATUS_BLOCK*,void*,DWORD,DWORD))(*(void**)0x12068))
#define NtDelete_ ((int (STDCALL *)(ObjectAttributes*))(*(void**)0x12200))

static const char live_dash[] = "\\Device\\Harddisk0\\Partition2\\xboxdash.xbe";
static const char temp_dash[] = "\\Device\\Harddisk0\\Partition2\\uixdash.new";
static const char live_skin[] = "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite\\Skins\\Stock2\\Stock2.ini";
static const char temp_skin[] = "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite\\Skins\\Stock2\\uixskin.new";
static const char new_dash[] = "T:\\uixdelta\\file00.bin";
static const char new_skin[] = "T:\\uixdelta\\file20.bin";
static const char old_dash[] = "T:\\uixbackup\\file00.bin";
static const char prepared[] = "T:\\uixbackup\\prepare.log";
static const char journal[] = "T:\\uixbackup\\apply.log";
static const char committed[] = "T:\\uixbackup\\commit.ok";
static const char restored[] = "T:\\uixbackup\\rollback.ok";
static const char new_dash_hash[] = "5b369b465d747a0759407e9de26de74b9184dbfaa31c3370cb280908613c93cb";
static const char new_skin_hash[] = "602d5e0a5eeaebc7b4183dbA3e495cf10185fd0842f8bb6db3710928052fec53";
static const char* apply_operation;
static const char* apply_path;
static DWORD apply_status;

static void apply_step(const char* operation, const char* path)
{
    apply_operation = operation;
    apply_path = path;
    apply_status = 0;
}

static void record_apply_error(void)
{
    static const char digits[] = "0123456789ABCDEF";
    char code[11] = "0x00000000";
    for (DWORD i = 0; i < 8; ++i) code[2+i] = digits[(apply_status >> (28-4*i)) & 15];
    DWORD n = plan_text(0, "TeamUIX apply failure\r\nOperation=");
    n = plan_text(n, apply_operation ? apply_operation : "unknown");
    n = plan_text(n, "\r\nPath=");
    n = plan_text(n, apply_path ? apply_path : "unknown");
    n = plan_text(n, "\r\nStatus=");
    n = plan_text(n, code);
    n = plan_text(n, "\r\n");
    write_trace("T:\\uixapply_error.log", plan_log, n);
}

static AnsiString native_name(const char* path)
{
    AnsiString s = {0, 0, path};
    while (path[s.length]) ++s.length;
    s.capacity = s.length + 1;
    return s;
}

static int absent(int status)
{
    DWORD error = (DWORD)status;
    return error == 0xc0000034u || error == 0xc000003au || error == 0xc000000fu;
}

static int native_exists(const char* path)
{
    HANDLE file;
    int status = open_live(&file, path, 0);
    if (status >= 0) { NtClose_(file); return 1; }
    return absent(status) ? 0 : -1;
}

static int digest_file(const char* path, int native, DWORD length, const char* digest)
{
    HANDLE file;
    if (native) {
        if (open_live(&file, path, 0) < 0) return 0;
    } else {
        file = CreateFileA_(path, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
        if (file == (HANDLE)-1) return 0;
    }
    Sha256 sha;
    int ok = SetFilePointer_(file, 0, 0, 2) == length &&
             SetFilePointer_(file, 0, 0, 0) == 0 &&
             hash_handle(file, length, &sha) && hash_matches(&sha, digest);
    NtClose_(file);
    return ok;
}

static int write_record(const char* path, const char* bytes, DWORD length)
{
    HANDLE file = CreateFileA_(path, GENERIC_WRITE, 0, 0, 1, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == (HANDLE)-1) return 0;
    IO_STATUS_BLOCK io = {0, 0};
    int ok = NtWriteFile_(file, 0, 0, 0, &io, bytes, length, 0) == 0 &&
             io.information == length && flush_handle(file);
    return NtClose_(file) == 0 && ok;
}

static int parse_prepare(char original_hash[65], DWORD* old_size, DWORD* skin_size)
{
    HANDLE file = CreateFileA_(prepared, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == (HANDLE)-1) return 0;
    DWORD got = 0;
    int ok = ReadFile_(file, plan_log, sizeof(plan_log)-1, &got, 0);
    NtClose_(file);
    if (!ok || !got || got >= sizeof(plan_log)-1) return 0;
    plan_log[got] = 0;
    char hash[65];
    if (!field(plan_log, got, "ManifestSHA256=", hash, sizeof(hash)) ||
        !same_text(hash, UIX_MANIFEST_SHA256) ||
        !descriptor_line(plan_log, got, "Prepared=2") ||
        !descriptor_line(plan_log, got, "PREPARED ONLY")) return 0;
    static const char dash_prefix[] =
        "100\tREPLACE\tC:\\xboxdash.xbe\tT:\\uixdelta\\file00.bin\t";
    static const char skin_prefix[] =
        "10\tCREATE\tE:\\TDATA\\fffe0000\\UIXLite\\Skins\\Stock2\\Stock2.ini\tT:\\uixdelta\\file20.bin\t";
    char line[200], decimal[16];
    if (!field(plan_log, got, skin_prefix, line, sizeof(line)) ||
        !zip_same_name((BYTE*)line, (const BYTE*)new_skin_hash, 64) || line[64] ||
        !field(plan_log, got, dash_prefix, line, sizeof(line)) ||
        !zip_same_name((BYTE*)line, (const BYTE*)new_dash_hash, 64) || line[64] != '\t') return 0;
    static const char backup_prefix[] = "T:\\uixbackup\\file00.bin\t";
    const char* p = line+65;
    for (DWORD i = 0; backup_prefix[i]; ++i) if (*p++ != backup_prefix[i]) return 0;
    DWORD i = 0;
    while (*p && *p != '\t' && i+1 < sizeof(decimal)) decimal[i++] = *p++;
    if (*p++ != '\t') return 0;
    decimal[i] = 0;
    *old_size = number(decimal);
    for (i = 0; i < 64; ++i) {
        if (hex_digit(p[i]) < 0) return 0;
        original_hash[i] = p[i];
    }
    original_hash[64] = 0;
    if (p[64]) return 0;
    file = CreateFileA_(new_skin, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == (HANDLE)-1) return 0;
    *skin_size = SetFilePointer_(file, 0, 0, 2);
    NtClose_(file);
    return *old_size && *skin_size && *skin_size < 65536;
}

static int native_create(HANDLE* file, const char* path, int directory)
{
    AnsiString name = native_name(path);
    ObjectAttributes oa = {0, &name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    apply_step(directory ? "open or create directory" : "create temporary file", path);
    apply_status = (DWORD)NtCreateFile_(file, directory ? 0x100001u : 0x40100080u, &oa, &io, 0, 0x80,
                                        directory ? 3 : 0, 2, directory ? 0x4021 : 0x60);
    return apply_status == 0;
}

static int make_skin_dirs(void)
{
    const char* paths[] = {
        "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite",
        "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite\\Skins",
        "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite\\Skins\\Stock2",
    };
    for (DWORD i = 0; i < sizeof(paths)/sizeof(paths[0]); ++i) {
        HANDLE dir;
        apply_step("open existing parent directory", paths[i]);
        int status = open_live(&dir, paths[i], 1);
        apply_status = (DWORD)status;
        if (status < 0 && (!absent(status) || !native_create(&dir, paths[i], 1))) return 0;
        NtClose_(dir);
    }
    return 1;
}

static int copy_and_swap(const char* source, const char* temp, const char* target,
                         DWORD size, const char* digest, int replace)
{
    apply_step("open staged source", source);
    HANDLE input;
    if (*source == '\\') {
        apply_status = (DWORD)open_live(&input, source, 0);
        if ((int)apply_status < 0) return 0;
    } else {
        input = CreateFileA_(source, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
        if (input == (HANDLE)-1) { apply_status = socket_error(); return 0; }
    }
    HANDLE output;
    if (!native_create(&output, temp, 0)) { NtClose_(input); return 0; }
    Sha256 sha;
    sha256_init(&sha);
    DWORD remaining = size;
    while (remaining) {
        DWORD got = 0, want = remaining < sizeof(transfer) ? remaining : sizeof(transfer);
        IO_STATUS_BLOCK io = {0, 0};
        apply_step("read staged source", source);
        if (!ReadFile_(input, transfer, want, &got, 0) || !got || got > want) {
            apply_status = socket_error();
            break;
        }
        apply_step("write temporary file", temp);
        apply_status = (DWORD)NtWriteFile_(output, 0, 0, 0, &io, transfer, got, 0);
        if (apply_status || io.information != got) break;
        sha256_update(&sha, (BYTE*)transfer, got);
        remaining -= got;
    }
    NtClose_(input);
    if (remaining) { NtClose_(output); return 0; }
    apply_step("flush or hash temporary file", temp);
    int ok = hash_matches(&sha, digest) && flush_handle(output);
    if (NtClose_(output) != 0 || !ok) return 0;
    apply_step("verify temporary file", temp);
    if (!digest_file(temp, 1, size, digest)) return 0;

    AnsiString temp_name = native_name(temp);
    ObjectAttributes oa = {0, &temp_name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    apply_step("open temporary file for rename", temp);
    apply_status = (DWORD)NtOpenFile_(&output, 0x110000, &oa, &io, 7, 0x4020);
    if (apply_status) return 0;
    NativeRename rename = {0};
    rename.replace = (BYTE)replace;
    rename.destination = native_name(target);
    apply_step("rename temporary file to destination", target);
    apply_status = (DWORD)NtSetInfo_(output, &io, &rename, sizeof(rename), 10);
    if (NtClose_(output) != 0 || apply_status) return 0;
    apply_step("verify live destination", target);
    return digest_file(target, 1, size, digest);
}

static int remove_skin_if_ours(DWORD size)
{
    int exists = native_exists(live_skin);
    if (exists <= 0) return exists == 0;
    if (!digest_file(live_skin, 1, size, new_skin_hash)) return 0;
    AnsiString skin = native_name(live_skin);
    ObjectAttributes oa = {0, &skin, 0x40};
    return NtDelete_(&oa) == 0;
}

#if defined(UIX_INTERRUPT) || defined(UIX_INTERRUPT_FILES)
static void pause_interruption_test(const char* checkpoint)
{
    DWORD length = 0;
    while (checkpoint[length]) ++length;
    if (!write_record("T:\\uixbackup\\interrupt.ok", checkpoint, length)) return;
    // The journal and completed writes are flushed before this test stop.
    // Allow the retail UI thread to keep rendering while the worker waits.
    for (;;) ((void (STDCALL *)(DWORD))0x18ac6)(1000);
}
#endif

static DWORD apply_or_restore(void)
{
    char original[65];
    DWORD old_size, skin_size;
    if (!parse_prepare(original, &old_size, &skin_size) ||
        !digest_file(old_dash, 0, old_size, original) ||
        !digest_file(new_dash, 0, 2195456, new_dash_hash) ||
        !digest_file(new_skin, 0, skin_size, new_skin_hash)) return 17;
    HANDLE state = CreateFileA_(journal, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (state != (HANDLE)-1) {
        char intent[80];
        DWORD got = 0;
        int ok = ReadFile_(state, intent, sizeof(intent), &got, 0);
        NtClose_(state);
        if (!ok || !descriptor_line(intent, got, "UIX apply v1")) return 17;
        state = CreateFileA_(committed, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
        if (state != (HANDLE)-1) { NtClose_(state); return 18; }
        state = CreateFileA_(restored, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
        if (state != (HANDLE)-1) { NtClose_(state); return 19; }
        if (!digest_file(live_dash, 1, old_size, original)) {
            if (!digest_file(live_dash, 1, 2195456, new_dash_hash) ||
                !copy_and_swap(old_dash, "\\Device\\Harddisk0\\Partition2\\uixdash.old",
                               live_dash, old_size, original, 1)) return 20;
        }
        if (descriptor_line(intent, got, "CREATE Stock2") && !remove_skin_if_ours(skin_size)) return 20;
        return write_record(restored, "RESTORED\r\n", 10) ? 19 : 20;
    }

#ifdef UIX_RECOVERY
    return 21;
#else
    int skin = native_exists(live_skin);
    if (skin < 0 || !digest_file(live_dash, 1, old_size, original)) return 17;
    const char* intent = skin ? "UIX apply v1\r\nKEEP Stock2\r\n" : "UIX apply v1\r\nCREATE Stock2\r\n";
    DWORD length = 0;
    while (intent[length]) ++length;
    if (!write_record(journal, intent, length)) return 17;
    if (!skin && (!make_skin_dirs() ||
        !copy_and_swap(new_skin, temp_skin, live_skin, skin_size, new_skin_hash, 0))) return 20;
#if UIX_INTERRUPT == 1
    pause_interruption_test("STOP: Stock2 verified; dashboard still original.\r\n");
    return 20;
#endif
    if (!copy_and_swap(new_dash, temp_dash, live_dash, 2195456, new_dash_hash, 1)) return 20;
#if UIX_INTERRUPT == 2
    pause_interruption_test("STOP: dashboard verified; commit not written.\r\n");
    return 20;
#endif
    return write_record(committed, "COMMITTED\r\n", 11) ? 18 : 20;
#endif
}
