/* Direct launches can read an authenticated release beside the installer XBE. */
static char local_release_root[512];
static int local_release;

static int set_local_release_root(void)
{
    /* The retail updater already imports XeImageFileName (ordinal 326). */
    const AnsiString* image = *(const AnsiString**)0x12034;
    if (!image || !image->buffer || image->length >= sizeof(local_release_root)) return 0;
    const char* path = image->buffer;
    DWORD end = 0;
    for (DWORD i = 0; i < image->length; ++i) {
        if (!path[i]) return 0;
        if (path[i] == '\\') end = i + 1;
    }
    if (!end || end == image->length || path[0] != '\\') return 0;
    memcpy(local_release_root, path, end);
    local_release_root[end] = 0;
    return 1;
}

static int local_release_path(char* path, DWORD capacity, const char* relative)
{
    DWORD used = 0;
    while (local_release_root[used]) {
        if (used + 1 >= capacity) return 0;
        path[used] = local_release_root[used];
        ++used;
    }
    while (*relative) {
        if (used + 1 >= capacity) return 0;
        path[used++] = *relative == '/' ? '\\' : *relative;
        ++relative;
    }
    path[used] = 0;
    return 1;
}

#ifdef UIX_TRUSTED_INSTALLER
#define NtQueryDirectory_ ((int (STDCALL *)(HANDLE,HANDLE,void*,void*,IO_STATUS_BLOCK*,void*,DWORD,DWORD,const AnsiString*,BYTE))(*(void**)0x12128))

typedef struct {
    DWORD next, index;
    unsigned long long times_and_sizes[6];
    DWORD attributes, name_length;
    char name[256];
} LocalDirectoryEntry;

static char local_archive[sizeof(local_release_root) + 256];

static void* open_archive_with_limit(const char* path, int32_t* size, DWORD limit)
{
    HANDLE file;
    if (open_live(&file, path, 0) < 0) return 0;
    DWORD length = SetFilePointer_(file, 0, 0, 2);
    if (length < 22 || length > limit || SetFilePointer_(file, 0, 0, 0) != 0) {
        NtClose_(file);
        return 0;
    }
    *size = (int32_t)length;
    return file;
}

static void* open_local_archive(const char* path, int32_t* size)
{
    return open_archive_with_limit(path, size, 67108864u);
}

static unzFile local_zip(const char* path, ZIPFILE* state)
{
    return unzOpen(path, 0, 0, state, open_local_archive, stage_read, stage_seek, stage_close);
}

static DWORD local_zip_size(unzFile zip, const char* name)
{
    unz_file_info info;
    if (unzLocateFile(zip, name, 1) != UNZ_OK ||
        unzGetCurrentFileInfo(zip, &info, 0, 0, 0, 0, 0, 0) != UNZ_OK) return 0;
    return info.uncompressed_size;
}

static int read_local_zip(unzFile zip, const char* name, DWORD length,
                          const char* digest, char* memory, HANDLE destination)
{
    if (!length || local_zip_size(zip, name) != length ||
        unzOpenCurrentFile(zip) != UNZ_OK) return 0;
    Sha256 sha;
    sha256_init(&sha);
    DWORD used = 0;
    while (used < length) {
        DWORD size = length - used;
        if (size > sizeof(transfer)) size = sizeof(transfer);
        int got = unzReadCurrentFile(zip, (BYTE*)transfer, size);
        if (got <= 0 || (DWORD)got > size) break;
        if (digest) sha256_update(&sha, (BYTE*)transfer, (DWORD)got);
        if (memory) memcpy(memory + used, transfer, (DWORD)got);
        if (destination) {
            IO_STATUS_BLOCK io = {0, 0};
            if (NtWriteFile_(destination, 0, 0, 0, &io, transfer, (DWORD)got, 0) != 0 ||
                io.information != (DWORD)got) break;
            downloaded += (DWORD)got;
        }
        used += (DWORD)got;
    }
    int closed = unzCloseCurrentFile(zip);
    return used == length && closed == UNZ_OK && (!digest || hash_matches(&sha, digest));
}

static int local_archive_name(const LocalDirectoryEntry* entry, char* name)
{
    DWORD length = entry->name_length;
    if ((entry->attributes & 0x10) || length <= 10 || length >= sizeof(entry->name)) return 0;
    for (DWORD i = 0; i < length; ++i)
        if (!entry->name[i] || entry->name[i] == '\\' || entry->name[i] == '/' ||
            entry->name[i] == ':') return 0;
    memcpy(name, entry->name, length);
    name[length] = 0;
    return same_text(name + length - 10, ".uixupdate");
}

static int scan_local_archives(void (*candidate)(const char*, void*), void* context)
{
    HANDLE directory;
    char root[sizeof(local_release_root)];
    DWORD length = strlen(local_release_root);
    memcpy(root, local_release_root, length);
    root[length - 1] = 0;
    int opened = open_live(&directory, root, 1);
    if ((DWORD)opened == 0xc0000103u) {
        /* Optical volume roots require the trailing separator. */
        opened = open_live(&directory, local_release_root, 1);
    }
    if (opened < 0) return -1;
    int result = 0;
    BYTE restart = 1;
    for (;;) {
        unsigned long long buffer[sizeof(LocalDirectoryEntry) / sizeof(unsigned long long)];
        IO_STATUS_BLOCK io = {0, 0};
        DWORD status = NtQueryDirectory_(directory, 0, 0, 0, &io, buffer, sizeof(buffer), 1, 0, restart);
        restart = 0;
        if (status == 0x80000006u || status == 0xc000000fu) break;
        if (status != 0 || io.information > sizeof(buffer)) { result = -1; break; }
        DWORD offset = 0;
        for (;;) {
            const DWORD header = __builtin_offsetof(LocalDirectoryEntry, name);
            DWORD available = io.information - offset;
            if (available < header) { result = -1; break; }
            LocalDirectoryEntry* entry = (LocalDirectoryEntry*)((BYTE*)buffer + offset);
            if (entry->name_length > available - header ||
                (entry->next && (entry->next < header + entry->name_length ||
                                 entry->next >= available))) { result = -1; break; }
            char name[sizeof(entry->name)];
            if (local_archive_name(entry, name)) {
                result = 1;
                if (!candidate) return NtClose_(directory) == 0 ? result : -1;
                char path[sizeof(local_archive)];
                if (local_release_path(path, sizeof(path), name)) candidate(path, context);
            }
            if (!entry->next) break;
            offset += entry->next;
        }
        if (result < 0) break;
    }
    return NtClose_(directory) == 0 ? result : -1;
}
#endif

static int find_local_release(void)
{
    static const char* const markers[] = {"manifest.ini", "manifest.sig", "payload"};
    if (!set_local_release_root()) return -1;
#ifdef UIX_TRUSTED_INSTALLER
    local_archive[0] = 0;
    int archives = scan_local_archives(0, 0);
    if (archives) return archives > 0 ? 2 : -1;
#endif
    for (DWORD i = 0; i < sizeof(markers) / sizeof(markers[0]); ++i) {
        char path[544];
        HANDLE file;
        if (!local_release_path(path, sizeof(path), markers[i])) return -1;
        int status = open_live(&file, path, i == 2);
        if (status >= 0) return NtClose_(file) == 0 ? 1 : -1;
        /* Any unexpected status means the local package cannot be trusted. */
        if ((DWORD)status != 0xc0000034u && (DWORD)status != 0xc000003au &&
            (DWORD)status != 0xc000000fu) return -1;
    }
    return 0;
}

static int read_local_release_file(const char* relative, DWORD length, const char* digest,
                                   char* memory, HANDLE destination)
{
#ifdef UIX_TRUSTED_INSTALLER
    if (local_archive[0]) {
        unzFile zip = local_zip(local_archive, &staging_zip);
        if (!zip) { stage_close(&staging_zip); return 0; }
        int ok = read_local_zip(zip, relative, length, digest, memory, destination);
        return unzClose(zip) == UNZ_OK && ok;
    }
#endif
    char path[704];
    HANDLE file;
    if (!local_release_path(path, sizeof(path), relative) ||
        open_live(&file, path, 0) < 0) return 0;

    Sha256 sha;
    sha256_init(&sha);
    DWORD used = 0;
    int ok = 0;
    while (used < length) {
        DWORD amount = length - used, got = 0;
        if (amount > sizeof(transfer)) amount = sizeof(transfer);
        if (!ReadFile_(file, transfer, amount, &got, 0) || !got || got > amount) goto done;
        if (digest) sha256_update(&sha, (const BYTE*)transfer, got);
        if (memory) memcpy(memory + used, transfer, got);
        if (destination) {
            IO_STATUS_BLOCK io = {0, 0};
            if (NtWriteFile_(destination, 0, 0, 0, &io, transfer, got, 0) != 0 ||
                io.information != got) goto done;
            downloaded += got;
        }
        used += got;
    }
    DWORD extra = 0;
    ok = ReadFile_(file, transfer, 1, &extra, 0) && !extra &&
         (!digest || hash_matches(&sha, digest));
done:
    return NtClose_(file) == 0 && ok;
}

#ifdef UIX_TRUSTED_INSTALLER
static DWORD local_release_size(const char* relative)
{
    char path[544];
    HANDLE file;
    if (!local_release_path(path, sizeof(path), relative) ||
        open_live(&file, path, 0) < 0) return 0;
    DWORD size = SetFilePointer_(file, 0, 0, 2);
    return NtClose_(file) == 0 && size != 0xffffffffu ? size : 0;
}
#endif
