/* Included by probe.c to share its verified Xbox I/O and HTTP wrappers. */
#include <string.h>
#ifdef UIX_SIGNED
#include "rsa_verify.h"
#include "signed_release.h"
#ifndef UIX_SIGNED_CHANNEL
#include "../../src/update_channel.h"
static char update_config[UPDATE_CONFIG_LIMIT + 1];
#endif
#ifdef UIX_SIGNED_APPLY
#ifdef UIX_TRUSTED_INSTALLER
#define UIX_MANIFEST_COUNT 61u
static char trusted_manifest_hash[65], trusted_destinations[UIX_MANIFEST_COUNT][160];
static DWORD trusted_entry_count, trusted_manifest_size;
#define UIX_MANIFEST_SHA256 trusted_manifest_hash
#define UIX_APPLY_COUNT trusted_entry_count
#define UIX_PREPARED_FORMAT "UIX Lite apply preparation v2"
typedef struct {
    const char *target, *digest;
    DWORD size, order;
    int if_missing;
} ApplySpec;
static ApplySpec apply_specs[UIX_MANIFEST_COUNT];
static int write_record(const char* path, const char* bytes, DWORD length);
#else
#include "selective_release.h"
#endif
#else
#define UIX_MANIFEST_COUNT 61u
#endif
static char signed_prefix[44], signed_version[33], channel_body[4096];
#ifdef UIX_INSTALLER_TEST
static char installer_build_date[7];
#ifdef UIX_TRUSTED_INSTALLER
static char installer_channel[UPDATE_CHANNEL_MAX + 1] = "testing";
#endif
#endif
static BYTE detached_signature[256];
#else
#include "selective_release.h"
#endif
#ifndef UIX_APPLY_COUNT
#define UIX_APPLY_COUNT UIX_MANIFEST_COUNT
#endif
#ifndef UIX_PREPARED_FORMAT
#define UIX_PREPARED_FORMAT "UIX Lite apply preparation v1"
#endif
typedef struct {
    char source[160], digest[65];
    int fetch;
} SelectiveEntry;

static SelectiveEntry selective[UIX_MANIFEST_COUNT];
static const char* http_step;
static DWORD http_status, http_bytes, http_error;
static int http_wait;

static int hash_matches(Sha256* hash, const char* expected)
{
    BYTE digest[32];
    sha256_final(hash, digest);
    for (DWORD i = 0; i < 32; ++i)
        if (digest[i] != hex_digit(expected[i*2])*16 + hex_digit(expected[i*2+1]))
            return 0;
    return 1;
}

static void release_path(char* path, const char* relative)
{
#ifdef UIX_SIGNED
    const char* prefix = signed_prefix;
#else
    const char* prefix = UIX_RELEASE_PREFIX;
#endif
    while (*prefix) *path++ = *prefix++;
    while ((*path++ = *relative++)) {}
}

static int fetch_file(const char* relative, DWORD length, const char* hash,
                      char* memory, HANDLE file)
{
    static const char prefix[] = "GET /uix-lite/";
    static const char suffix[] = " HTTP/1.0\r\nHost: teamuix.net\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    char request[320], number_text[16];
    DWORD written = 0, request_size = 0, buffered = 0, body = 0, count;
    http_step = "socket";
    http_wait = -2;
    http_status = http_bytes = http_error = 0;
    for (DWORD i = 0; prefix[i]; ++i) request[request_size++] = prefix[i];
    for (DWORD i = 0; relative[i]; ++i) {
        if (request_size + sizeof(suffix) >= sizeof(request)) return 0;
        request[request_size++] = relative[i];
    }
    for (DWORD i = 0; suffix[i]; ++i) request[request_size++] = suffix[i];
    int socket = socket_(2, 1, 0);
    if (socket == INVALID_SOCKET) { http_error = socket_error(); return 0; }
    int ok = 0, ready;
    DWORD enabled = 1;
    const sockaddr_in server = {2, 0x5000, 0x9a03e8ac, {0}};
    BYTE* network = *(BYTE**)0x99bc0;
    const void* context = network ? *(const void**)(network + 0xaec) : 0;
    http_step = "socket options";
    if (!context || setsockopt_(socket, 0xffff, 0x4001, context, 4) != 0 ||
        ioctlsocket_(socket, 0x8004667eu, &enabled) != 0) goto done;
    http_step = "connect";
    if (connect_(socket, &server, sizeof(server)) != 0 &&
        (socket_error() != 10035 || !wait_socket_seconds(socket, 1, &http_wait, 8))) goto done;
    WSABUF out = {request_size, request};
    http_step = "send";
    if (WSASendTo_(socket, &out, 1, &count, 0, 0, 0, 0, 0) != 0 || count != request_size) goto done;
    http_step = "read headers";
    do {
        if (!receive(socket, transfer+buffered, sizeof(transfer)-buffered, &count) || !count) goto done;
        buffered += count;
        body = header_end(transfer, buffered);
    } while (!body && buffered < 4096);
    if (body >= 12 && transfer[9] >= '0' && transfer[9] <= '9' &&
        transfer[10] >= '0' && transfer[10] <= '9' && transfer[11] >= '0' && transfer[11] <= '9')
        http_status = (DWORD)((transfer[9]-'0')*100 + (transfer[10]-'0')*10 + transfer[11]-'0');
    http_step = "HTTP status or Content-Length";
    if (http_status != 200 ||
        !field(transfer, body, "Content-Length: ", number_text, sizeof(number_text))) goto done;
    DWORD content_size = number(number_text);
    if (!content_size || (hash ? content_size != length : !memory || content_size > length)) goto done;
    length = content_size;
    Sha256 sha;
    sha256_init(&sha);
    http_step = "read body";
    count = buffered-body;
    for (;;) {
        if (count > length-written) goto done;
        if (count) {
            if (memory) {
                for (DWORD i = 0; i < count; ++i) memory[written+i] = transfer[body+i];
            } else {
                IO_STATUS_BLOCK io = {0, 0};
                if (NtWriteFile_(file, 0, 0, 0, &io, transfer+body, count, 0) != 0 ||
                    io.information != count) goto done;
                downloaded += count;
            }
            sha256_update(&sha, (const BYTE*)transfer+body, count);
            written += count;
            http_bytes = written;
        }
        if (written == length) break;
        body = 0;
        if (!receive(socket, transfer, sizeof(transfer), &count) || !count) goto done;
    }
    http_step = "SHA-256";
    ok = !hash || hash_matches(&sha, hash);
done:
    if (!ok) http_error = socket_error();
    closesocket_(socket);
    return ok;
}

#ifdef UIX_SIGNED
static int verify_metadata(const char* body, DWORD length)
{
    Sha256 sha;
    BYTE digest[32];
    sha256_init(&sha);
    sha256_update(&sha, (const BYTE*)body, length);
    sha256_final(&sha, digest);
    return rsa2048_sha256_verify(signed_modulus, detached_signature, digest);
}

static int valid_release_token(const char* token)
{
    if (!*token || *token == '.' || *token == '-') return 0;
    for (; *token; ++token) {
        char c = *token;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '-' || (c == '.' && token[1] && token[1] != '.'))) return 0;
    }
    return 1;
}

#ifdef UIX_TRUSTED_INSTALLER
static int read_trusted_header(DWORD size, DWORD* count)
{
    char text[8];
    if (!descriptor_line(staging_manifest, size, "[Update]") ||
        !descriptor_line(staging_manifest, size, "FormatVersion=1") ||
        !descriptor_line(staging_manifest, size, "Product=UIX-Lite") ||
        !descriptor_line(staging_manifest, size, "MinimumUpdaterVersion=1") ||
        !descriptor_line(staging_manifest, size, "SignatureMode=RSASHA256") ||
        !field(staging_manifest, size, "Version=", signed_version, sizeof(signed_version)) ||
        !valid_release_token(signed_version) ||
        !field(staging_manifest, size, "BuildDate=", installer_build_date,
               sizeof(installer_build_date)) || strlen(installer_build_date) != 6 ||
        !field(staging_manifest, size, "FileCount=", text, sizeof(text))) return 0;
    for (DWORD i = 0; i < 6; ++i)
        if (installer_build_date[i] < '0' || installer_build_date[i] > '9') return 0;
    for (DWORD i = 0; text[i]; ++i)
        if (text[i] < '0' || text[i] > '9') return 0;
    if (strlen(text) > 2) return 0;
    *count = number(text);
    char channel[64];
    if (field(staging_manifest, size, "Channel=", channel, sizeof(channel))) {
        if (!update_channel_name(channel, channel + strlen(channel), installer_channel) ||
            strcmp(channel, installer_channel) ||
            !descriptor_line(staging_manifest, size, same_text(channel, "stable") ? "TestOnly=false" : "TestOnly=true"))
            return 0;
    } else {
        for (DWORD i = 0; i + sizeof("Channel=") - 1 <= size; ++i)
            if ((!i || staging_manifest[i - 1] == '\n') &&
                !memcmp(staging_manifest + i, "Channel=", sizeof("Channel=") - 1)) return 0;
        /* Earlier signed offline fixtures had only the test-release marker. */
        if (!descriptor_line(staging_manifest, size, "TestOnly=true")) return 0;
        update_channel_join(installer_channel, "", "testing", "");
    }
    return *count > 0 && *count <= UIX_MANIFEST_COUNT;
}
#endif

#ifdef UIX_INSTALLER_TEST
#include "local_release.inc"
#ifdef UIX_TRUSTED_INSTALLER
typedef struct {
    const char* channel;
    char date[7];
    char version[33];
} LocalArchiveChoice;

static DWORD read_archive_manifest(const char* path, DWORD* count)
{
    unzFile zip = local_zip(path, &staging_zip);
    if (!zip) { stage_close(&staging_zip); return 0; }
    DWORD size = local_zip_size(zip, "manifest.ini");
    int ok = size && size < sizeof(staging_manifest) &&
             read_local_zip(zip, "manifest.ini", size, 0, staging_manifest, 0) &&
             read_local_zip(zip, "manifest.sig", sizeof(detached_signature), 0,
                            (char*)detached_signature, 0);
    if (unzClose(zip) != UNZ_OK) return 0;
    return ok && verify_metadata(staging_manifest, size) && read_trusted_header(size, count) ? size : 0;
}

static void consider_local_archive(const char* path, void* context)
{
    LocalArchiveChoice* choice = context;
    DWORD count;
    if (!read_archive_manifest(path, &count) || !same_text(choice->channel, installer_channel)) return;
    int date_order = strcmp(installer_build_date, choice->date);
    if (date_order < 0 || (date_order == 0 && strcmp(signed_version, choice->version) <= 0)) return;
    memcpy(choice->date, installer_build_date, sizeof(choice->date));
    memcpy(choice->version, signed_version, sizeof(choice->version));
    memcpy(local_archive, path, strlen(path) + 1);
}
#endif
#endif

static DWORD read_signed_manifest(DWORD* entry_count, DWORD* manifest_size)
{
#ifndef UIX_SIGNED_CHANNEL
    HANDLE config;
    int setting = 0;
    char selected_channel[UPDATE_CHANNEL_MAX + 1] = "stable";
    if (open_live(&config, "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\UIXLite\\config.ini", 0) == 0) {
        DWORD used = 0;
        for (;;) {
            DWORD got = 0;
            if (!ReadFile_(config, update_config + used, sizeof(update_config) - used, &got, 0)) {
                setting = -1;
                break;
            }
            used += got;
            if (used == sizeof(update_config)) { setting = -1; break; }
            if (!got) {
                update_config[used] = 0;
                setting = update_channel_setting(update_config, selected_channel);
                break;
            }
        }
        NtClose_(config);
    }
#endif

#ifndef UIX_SIGNED_CHANNEL
    if (setting < 0) return 24;
#endif
#ifdef UIX_INSTALLER_TEST
    if (installer_standalone) {
        if (local_release < 0) return 37;
        if (local_release) {
#ifdef UIX_TRUSTED_INSTALLER
            if (local_release == 2) {
#ifdef UIX_SIGNED_CHANNEL
                LocalArchiveChoice choice = {UIX_SIGNED_CHANNEL, {0}, {0}};
#else
                if (setting < 0) return 24;
                LocalArchiveChoice choice = {selected_channel, {0}, {0}};
#endif
                local_archive[0] = 0;
                if (scan_local_archives(consider_local_archive, &choice) < 0 || !local_archive[0]) return 37;
                DWORD size = read_archive_manifest(local_archive, entry_count);
                if (!size || !same_text(choice.channel, installer_channel) ||
                    !same_text(choice.date, installer_build_date) ||
                    !same_text(choice.version, signed_version)) return 37;
                *manifest_size = size;
                return 1;
            }
            DWORD size = local_release_size("manifest.ini");
            if (!size || size >= sizeof(staging_manifest) ||
                !read_local_release_file("manifest.ini", size, 0, staging_manifest, 0) ||
                !read_local_release_file("manifest.sig", sizeof(detached_signature), 0,
                                         (char*)detached_signature, 0) ||
                !verify_metadata(staging_manifest, size) ||
                !read_trusted_header(size, entry_count) ||
                !same_text(installer_channel,
#ifdef UIX_SIGNED_CHANNEL
                           UIX_SIGNED_CHANNEL
#else
                           selected_channel
#endif
                           )) return 37;
            *manifest_size = size;
#else
            if (!read_local_release_file("manifest.ini", UIX_MANIFEST_SIZE,
                                         UIX_MANIFEST_SHA256, staging_manifest, 0) ||
                !read_local_release_file("manifest.sig", sizeof(detached_signature), 0,
                                         (char*)detached_signature, 0) ||
                !verify_metadata(staging_manifest, UIX_MANIFEST_SIZE) ||
                !field(staging_manifest, UIX_MANIFEST_SIZE, "Version=", signed_version,
                       sizeof(signed_version)) ||
                !field(staging_manifest, UIX_MANIFEST_SIZE, "BuildDate=", installer_build_date,
                       sizeof(installer_build_date))) return 37;
            *entry_count = UIX_MANIFEST_COUNT;
            *manifest_size = UIX_MANIFEST_SIZE;
#endif
            return 1;
        }
    }
#endif
#ifndef UIX_SIGNED_CHANNEL
    if (setting < 0) return 24;
#ifndef UIX_TRUSTED_INSTALLER
#ifdef UIX_INSTALLER_TEST
    // This explicitly testing-only installer is pinned to the signed testing fixture.
    if (installer_standalone && (installer_mode == INSTALLER_RETAIL || installer_mode == INSTALLER_LEGACY)) setting = 1;
#endif
    if (!setting) return 23;
#define UIX_SIGNED_CHANNEL "signed-testing"
#define UIX_REQUIRE_TEST_ONLY 1
#endif
#endif
#if defined(UIX_TRUSTED_INSTALLER) && !defined(UIX_SIGNED_CHANNEL)
    char channel_path[sizeof("channels/.ini") + UPDATE_CHANNEL_MAX];
    char channel_signature[sizeof("channels/.sig") + UPDATE_CHANNEL_MAX];
    char channel_line[sizeof("Channel=") + UPDATE_CHANNEL_MAX];
    update_channel_join(channel_path, "channels/", selected_channel, ".ini");
    update_channel_join(channel_signature, "channels/", selected_channel, ".sig");
    update_channel_join(channel_line, "Channel=", selected_channel, "");
    const char* scope_line = setting ? "TestOnly=true" : "TestOnly=false";
#else
    const char* channel_path = "channels/" UIX_SIGNED_CHANNEL ".ini";
    const char* channel_signature = "channels/" UIX_SIGNED_CHANNEL ".sig";
    const char* channel_line = "Channel=" UIX_SIGNED_CHANNEL;
#ifdef UIX_REQUIRE_TEST_ONLY
    const char* scope_line = "TestOnly=true";
#else
    const char* scope_line = 0;
#endif
#endif
    int ok = fetch_file(channel_path, sizeof(channel_body), 0, channel_body, 0);
    if (!ok && http_wait == 0) ok = fetch_file(channel_path, sizeof(channel_body), 0, channel_body, 0);
    if (!ok) return 13;
    DWORD length = http_bytes;
    if (!fetch_file(channel_signature, sizeof(detached_signature), 0,
                    (char*)detached_signature, 0) ||
        http_bytes != sizeof(detached_signature) || !verify_metadata(channel_body, length)) return 22;
    if (!descriptor_line(channel_body, length, "[Channel]") ||
        !descriptor_line(channel_body, length, "FormatVersion=1") ||
        !descriptor_line(channel_body, length, channel_line) ||
        (scope_line && !descriptor_line(channel_body, length, scope_line)) ||
        !descriptor_line(channel_body, length, "MinimumUpdaterVersion=1") ||
        !descriptor_line(channel_body, length, "SignatureMode=RSASHA256") ||
        !field(channel_body, length, "Version=", signed_version, sizeof(signed_version)) ||
        !valid_release_token(signed_version)) return 13;
    DWORD n = 0;
    const char* root = "releases/";
    while (*root) signed_prefix[n++] = *root++;
    for (DWORD i = 0; signed_version[i]; ++i) signed_prefix[n++] = signed_version[i];
    signed_prefix[n++] = '/';
    signed_prefix[n] = 0;
    char manifest_path[64], signature_path[64], declared[64], count[12], digest[65];
    release_path(manifest_path, "manifest.ini");
    release_path(signature_path, "manifest.sig");
    if (!field(channel_body, length, "ManifestURL=", declared, sizeof(declared)) ||
        !same_text(declared, manifest_path) ||
        !field(channel_body, length, "ManifestSignatureURL=", declared, sizeof(declared)) ||
        !same_text(declared, signature_path) ||
        !field(channel_body, length, "ManifestSize=", count, sizeof(count)) ||
        !field(channel_body, length, "ManifestSHA256=", digest, sizeof(digest))) return 13;
    for (DWORD i = 0; i < 64; ++i) if (hex_digit(digest[i]) < 0) return 13;
    if (digest[64]) return 13;
    DWORD size = number(count);
    if (!size || size > sizeof(staging_manifest)) return 13;
    if (!fetch_file(manifest_path, size, digest, staging_manifest, 0) ||
        !fetch_file(signature_path, sizeof(detached_signature), 0, (char*)detached_signature, 0) ||
        http_bytes != sizeof(detached_signature) || !verify_metadata(staging_manifest, size)) return 22;
    if (!descriptor_line(staging_manifest, size, "[Update]") ||
        !descriptor_line(staging_manifest, size, "FormatVersion=1") ||
        !descriptor_line(staging_manifest, size, "Product=UIX-Lite") ||
        !descriptor_line(staging_manifest, size, "MinimumUpdaterVersion=1") ||
        !descriptor_line(staging_manifest, size, "SignatureMode=RSASHA256") ||
        !field(staging_manifest, size, "Version=", declared, sizeof(declared)) ||
        !same_text(declared, signed_version) ||
        !field(staging_manifest, size, "FileCount=", count, sizeof(count))) return 13;
#ifdef UIX_INSTALLER_TEST
    char channel_date[7];
    if (!field(channel_body, length, "BuildDate=", channel_date, sizeof(channel_date)) ||
        !field(staging_manifest, size, "BuildDate=", installer_build_date,
               sizeof(installer_build_date)) ||
        !same_text(channel_date, installer_build_date)) return 13;
    for (DWORD i = 0; i < 6; ++i)
        if (installer_build_date[i] < '0' || installer_build_date[i] > '9') return 13;
#endif
#ifdef UIX_TRUSTED_INSTALLER
    if (size >= sizeof(staging_manifest) || !read_trusted_header(size, entry_count)) return 13;
#ifndef UIX_SIGNED_CHANNEL
    if (!descriptor_line(staging_manifest, size, channel_line) ||
        !same_text(installer_channel, channel_line + sizeof("Channel=") - 1)) return 13;
#endif
#endif
    *entry_count = number(count);
    *manifest_size = size;
    return *entry_count && *entry_count <= UIX_MANIFEST_COUNT ? 1 : 13;
}
#endif

static void log_http_failure(const char* path)
{
    DWORD n = plan_text(0, "TeamUIX selective HTTP failure\r\nPath=");
    n = plan_text(n, path);
    n = plan_text(n, "\r\nStep=");
    n = plan_text(n, http_step);
    n = plan_text(n, "\r\nHTTP=");
    n = plan_number(n, http_status);
    n = plan_text(n, "\r\nBodyBytes=");
    n = plan_number(n, http_bytes);
    n = plan_text(n, "\r\nLastSocketError=");
    n = plan_number(n, http_error);
    n = plan_text(n, "\r\nConnectWait=");
    n = plan_text(n, http_wait == 0 ? "timeout" : http_wait == 1 ? "writable" :
                  http_wait == 2 ? "exception" : http_wait == -1 ? "select error" : "not needed");
    n = plan_text(n, "\r\n");
    write_trace("T:\\uixhttp.log", plan_log, n);
}

static int local_file_matches(const PlanEntry* item, const char* digest)
{
    char native[200];
    DWORD n = 0;
    const char* root = partition(item->destination[0] == 'E');
    while (*root) native[n++] = *root++;
    for (const char* p = item->destination+3; (native[n++] = *p++); ) {}
    HANDLE file;
    int status = open_live(&file, native, 0);
    if (status < 0) {
        DWORD error = (DWORD)status;
        return error == 0xc0000034u || error == 0xc000003au || error == 0xc000000fu ? 0 : -1;
    }
    int matches = item->if_missing;
    if (!matches && SetFilePointer_(file, 0, 0, 2) == item->length &&
        SetFilePointer_(file, 0, 0, 0) == 0) {
        Sha256 sha;
        sha256_init(&sha);
        DWORD remaining = item->length;
        while (remaining) {
            DWORD got = 0, want = remaining < sizeof(transfer) ? remaining : sizeof(transfer);
            if (!ReadFile_(file, transfer, want, &got, 0) || !got || got > want) break;
            sha256_update(&sha, (const BYTE*)transfer, got);
            remaining -= got;
        }
        matches = !remaining && hash_matches(&sha, digest);
    }
    NtClose_(file);
    return matches;
}

#if defined(UIX_PREPARE) || defined(UIX_SELF_REPLACE) || defined(UIX_RETAIL_RESTORE)
static int hash_handle(HANDLE file, DWORD length, Sha256* sha)
{
    sha256_init(sha);
    while (length) {
        DWORD wanted = length < sizeof(transfer) ? length : sizeof(transfer), got = 0;
        if (!ReadFile_(file, transfer, wanted, &got, 0) || !got || got > wanted) return 0;
        sha256_update(sha, (BYTE*)transfer, got);
        length -= got;
    }
    return 1;
}

static int flush_handle(HANDLE file)
{
    IO_STATUS_BLOCK io = {0, 0};
    return ((int (STDCALL *)(HANDLE, IO_STATUS_BLOCK*))(*(void**)0x12098))(file, &io) == 0;
}
#endif

#ifdef UIX_SIGNED_APPLY
static int staged_file_matches(const char* path, DWORD size, const char* digest)
{
    HANDLE file = CreateFileA_(path, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == (HANDLE)-1) return 0;
    Sha256 sha;
    int matches = SetFilePointer_(file, 0, 0, 2) == size && SetFilePointer_(file, 0, 0, 0) == 0 &&
                  hash_handle(file, size, &sha) && hash_matches(&sha, digest);
    return NtClose_(file) == 0 && matches;
}
#endif

#if defined(UIX_PREPARE) || defined(UIX_RETAIL_RESTORE)
static int copy_original(HANDLE source, const char* path, DWORD size, char digest[65])
{
    HANDLE target;
#ifdef UIX_RETAIL_RESTORE
    if (*path == '\\') {
        if (!native_create(&target, path, 0)) return 0;
    } else
#endif
    {
        target = CreateFileA_(path, GENERIC_WRITE, 0, 0, 1, FILE_ATTRIBUTE_NORMAL, 0);
        if (target == (HANDLE)-1) return 0;
    }
    Sha256 sha;
    sha256_init(&sha);
    DWORD remaining = size;
    while (remaining) {
        DWORD want = remaining < sizeof(transfer) ? remaining : sizeof(transfer), got = 0;
        IO_STATUS_BLOCK io = {0, 0};
        if (!ReadFile_(source, transfer, want, &got, 0) || !got || got > want ||
            NtWriteFile_(target, 0, 0, 0, &io, transfer, got, 0) != 0 ||
            io.information != got) break;
        sha256_update(&sha, (BYTE*)transfer, got);
        remaining -= got;
    }
    int flushed = remaining == 0 && flush_handle(target);
    if (NtClose_(target) != 0 || !flushed) return 0;
    BYTE sum[32];
    static const char hex[] = "0123456789abcdef";
    sha256_final(&sha, sum);
    for (DWORD i = 0; i < 32; ++i) {
        digest[2*i] = hex[sum[i] >> 4];
        digest[2*i+1] = hex[sum[i] & 15];
    }
    digest[64] = 0;
#ifdef UIX_RETAIL_RESTORE
    if (*path == '\\') {
        if (open_live(&target, path, 0) < 0) return 0;
    } else
#endif
    {
        target = CreateFileA_(path, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
        if (target == (HANDLE)-1) return 0;
    }
    int ok = SetFilePointer_(target, 0, 0, 2) == size &&
             SetFilePointer_(target, 0, 0, 0) == 0 &&
             hash_handle(target, size, &sha) && hash_matches(&sha, digest);
    NtClose_(target);
    return ok;
}
#endif

#ifdef UIX_PREPARE
static DWORD prepare_changes(DWORD selected_count)
{
#ifdef UIX_SIGNED_APPLY
    signed_work_progress = 800;
#else
    (void)selected_count;
#endif
    unsigned long long available, required = 0;
    DWORD cluster;
    if (!volume_info(1, &available, &cluster)) return 11;
    if (!CreateDirectory_("T:\\uixbackup", 0)) return 10;
#ifdef UIX_TRUSTED_INSTALLER
    if (!write_record("T:\\uixbackup\\manifest.ini", staging_manifest, trusted_manifest_size) ||
        !write_record("T:\\uixbackup\\manifest.sig", (const char*)detached_signature,
                      sizeof(detached_signature))) return 16;
#endif
    DWORD log = plan_text(0, UIX_PREPARED_FORMAT "\r\nManifestSHA256=");
    log = plan_text(log, UIX_MANIFEST_SHA256);
    log = plan_text(log, "\r\n");
    DWORD completed = 0;
    for (DWORD step = 0; step < UIX_MANIFEST_COUNT; ++step) {
        DWORD index = UIX_MANIFEST_COUNT;
        for (DWORD i = 0; i < UIX_MANIFEST_COUNT; ++i)
            if (selective[i].fetch == 1 &&
                (index == UIX_MANIFEST_COUNT || plan[i].order < plan[index].order)) index = i;
        if (index == UIX_MANIFEST_COUNT) break;
        selective[index].fetch = 2;
        PlanEntry* item = &plan[index];
        char native[200], staged[] = "T:\\uixdelta\\file00.bin", backup[] = "T:\\uixbackup\\file00.bin";
        staged[16] = backup[17] = (char)('0'+index/10);
        staged[17] = backup[18] = (char)('0'+index%10);
        HANDLE file = CreateFileA_(staged, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
        if (file == (HANDLE)-1) return 16;
        Sha256 sha;
        int staged_ok = SetFilePointer_(file, 0, 0, 2) == item->length &&
                        SetFilePointer_(file, 0, 0, 0) == 0 &&
                        hash_handle(file, item->length, &sha) && hash_matches(&sha, selective[index].digest);
        NtClose_(file);
        if (!staged_ok) return 16;

        const char* root = partition(item->destination[0] == 'E');
        DWORD n = 0;
        while (*root) native[n++] = *root++;
        for (const char* p = item->destination+3; (native[n++] = *p++); ) {}
        int status = open_live(&file, native, 0);
        char digest[65];
        DWORD size = 0;
        const char* action;
        if (status >= 0) {
            action = item->if_missing ? "KEEP" : "REPLACE";
            if (!item->if_missing) {
                size = SetFilePointer_(file, 0, 0, 2);
                if (size == 0xffffffffu || SetFilePointer_(file, 0, 0, 0) != 0) {
                    NtClose_(file);
                    return 16;
                }
                required += size ? ((size-1)/cluster+1) * (unsigned long long)cluster : 0;
                if (required + cluster > available) { NtClose_(file); return 12; }
                if (!copy_original(file, backup, size, digest)) { NtClose_(file); return 16; }
            }
            NtClose_(file);
        } else {
            DWORD error = (DWORD)status;
            if (error != 0xc0000034u && error != 0xc000003au && error != 0xc000000fu) return 16;
            if (same_text(item->destination, "C:\\xb0xdash.xbe")) return 16;
            action = "CREATE";
        }
        log = plan_number(log, item->order);
        log = plan_text(log, "\t");
        log = plan_text(log, action);
        log = plan_text(log, "\t");
        log = plan_text(log, item->destination);
        log = plan_text(log, "\t");
        log = plan_text(log, staged);
        log = plan_text(log, "\t");
        log = plan_text(log, selective[index].digest);
        if (same_text(action, "REPLACE")) {
            log = plan_text(log, "\t");
            log = plan_text(log, backup);
            log = plan_text(log, "\t");
            log = plan_number(log, size);
            log = plan_text(log, "\t");
            log = plan_text(log, digest);
        }
        log = plan_text(log, "\r\n");
        if (log == sizeof(plan_log)) return 16;
        ++completed;
#ifdef UIX_SIGNED_APPLY
        signed_work_progress = 800 + 100 * completed / selected_count;
#endif
    }
    log = plan_text(log, "Prepared=");
    log = plan_number(log, completed);
    log = plan_text(log, "\r\nPREPARED ONLY\r\n");
    if (log == sizeof(plan_log)) return 16;
    HANDLE record = CreateFileA_("T:\\uixbackup\\prepare.log", GENERIC_WRITE, 0, 0, 1,
                                 FILE_ATTRIBUTE_NORMAL, 0);
    if (record == (HANDLE)-1) return 16;
    IO_STATUS_BLOCK io = {0, 0};
    int ok = NtWriteFile_(record, 0, 0, 0, &io, plan_log, log, 0) == 0 &&
             io.information == log && flush_handle(record);
    if (NtClose_(record) != 0 || !ok) return 16;
    return 1;
}
#endif

static int parse_release_entry(DWORD i, DWORD length, DWORD* cursor)
{
    char section[10] = "[File00]";
    DWORD offset = *cursor;
    DWORD close = i < 10 ? 6 : 7;
    section[5] = (char)('0' + (i < 10 ? i : i/10));
    if (i >= 10) section[6] = (char)('0' + i%10);
    section[close] = ']';
    section[close+1] = 0;
    while (offset < length) {
        DWORD j = 0;
        while (section[j] && offset+j < length && staging_manifest[offset+j] == section[j]) ++j;
        if (!section[j] && offset+j < length &&
            (staging_manifest[offset+j] == '\r' || staging_manifest[offset+j] == '\n')) break;
        while (offset < length && staging_manifest[offset++] != '\n') {}
    }
    if (offset == length) return 0;
    DWORD end = offset+1;
    while (end < length && !(staging_manifest[end-1] == '\n' && staging_manifest[end] == '[')) ++end;
    PlanEntry* item = &plan[i];
    SelectiveEntry* entry = &selective[i];
    char size[16], order[8], policy[12];
    const char* block = staging_manifest+offset;
    DWORD span = end-offset;
    if (!field(block, span, "Source=", entry->source, sizeof(entry->source)) ||
        !field(block, span, "SHA256=", entry->digest, sizeof(entry->digest)) ||
        !field(block, span, "Size=", size, sizeof(size)) ||
        !field(block, span, "Destination=", item->destination, sizeof(item->destination)) ||
        !field(block, span, "InstallOrder=", order, sizeof(order)) ||
        !field(block, span, "Policy=", policy, sizeof(policy))) return 0;
    DWORD n = 0;
    for (; entry->source[n]; ++n) if (entry->source[n] == '\\') entry->source[n] = '/';
    item->length = number(size);
    item->order = number(order);
    item->if_missing = same_text(policy, "IfMissing");
    if (!item->length || n <= 10 || !zip_safe_name((BYTE*)entry->source, n) ||
        !(zip_name_matches((BYTE*)entry->source, 10, "payload/C/") ||
          zip_name_matches((BYTE*)entry->source, 10, "payload/E/")) ||
        (!item->if_missing && !same_text(policy, "Replace")) ||
        !valid_destination(entry->source, item->destination, item->order, item->if_missing)) return 0;
    for (DWORD j = 0; j < 64; ++j) if (hex_digit(entry->digest[j]) < 0) return 0;
    *cursor = end;
    return 1;
}

#ifdef UIX_TRUSTED_INSTALLER
static int bind_trusted_manifest(DWORD count, DWORD length)
{
    DWORD offset = 0;
    int has_dashboard = 0;
    trusted_entry_count = 0;
    for (DWORD i = 0; i < count; ++i) {
        if (!parse_release_entry(i, length, &offset) || plan[i].length > 67108864u) return 0;
        char* dest = trusted_destinations[i];
        DWORD size = strlen(plan[i].destination);
        for (DWORD j = 0; j < i; ++j)
            if (strlen(trusted_destinations[j]) == size &&
                zip_same_name((const BYTE*)trusted_destinations[j], (const BYTE*)plan[i].destination, size))
                return 0;
        memcpy(dest, plan[i].destination, size + 1);
        ApplySpec entry = {dest, selective[i].digest, plan[i].length, plan[i].order, plan[i].if_missing};
        apply_specs[i] = entry;
        has_dashboard |= same_text(dest, "C:\\xboxdash.xbe");
    }
    if (!has_dashboard) return 0;
    Sha256 sha;
    BYTE digest[32];
    static const char hex[] = "0123456789abcdef";
    sha256_init(&sha);
    sha256_update(&sha, (const BYTE*)staging_manifest, length);
    sha256_final(&sha, digest);
    for (DWORD i = 0; i < sizeof(digest); ++i) {
        trusted_manifest_hash[2*i] = hex[digest[i] >> 4];
        trusted_manifest_hash[2*i + 1] = hex[digest[i] & 15];
    }
    trusted_manifest_hash[64] = 0;
    trusted_entry_count = count;
    trusted_manifest_size = length;
    return 1;
}

static DWORD acquire_trusted_manifest(void)
{
    DWORD count, length;
    DWORD verification = read_signed_manifest(&count, &length);
    if (verification != 1) return verification;
    return bind_trusted_manifest(count, length) ? 1 : local_release ? 37 : 13;
}
#endif

static DWORD selective_download(int migrate_legacy)
{
#ifdef UIX_SIGNED
#ifdef UIX_TRUSTED_INSTALLER
    if (!trusted_entry_count) {
        DWORD verification = acquire_trusted_manifest();
        if (verification != 1) return verification;
    }
    DWORD entry_count = trusted_entry_count, length = trusted_manifest_size;
#else
    DWORD entry_count, length;
    DWORD verification = read_signed_manifest(&entry_count, &length);
    if (verification != 1) return verification;
#ifdef UIX_SIGNED_APPLY
    if (entry_count != UIX_MANIFEST_COUNT || length != UIX_MANIFEST_SIZE) return 13;
    Sha256 pinned;
    sha256_init(&pinned);
    sha256_update(&pinned, (const BYTE*)staging_manifest, length);
    if (!hash_matches(&pinned, UIX_MANIFEST_SHA256)) return 22;
#endif
#endif
#else
    DWORD entry_count = UIX_MANIFEST_COUNT;
    // This unsigned diagnostic accepts exactly the published testing manifest.
    const DWORD length = UIX_MANIFEST_SIZE;
    const char* manifest_path = UIX_RELEASE_PREFIX "manifest.ini";
    int fetched = fetch_file(manifest_path, length, UIX_MANIFEST_SHA256, staging_manifest, 0);
    if (!fetched && http_wait == 0)
        fetched = fetch_file(manifest_path, length, UIX_MANIFEST_SHA256, staging_manifest, 0);
    if (!fetched) {
        log_http_failure(manifest_path);
        return 13;
    }
#endif
#ifdef UIX_SIGNED_APPLY
    /* The manifest and staging checks bracket one check per installed file,
       plus one per archive member for an offline release. */
    DWORD checked = 1, checks = entry_count + 2;
#ifdef UIX_INSTALLER_TEST
    if (local_release) checks += entry_count;
#endif
    __atomic_store_n(&signed_plan_progress, SIGNED_PLAN_PROGRESS_END * checked / checks, __ATOMIC_RELEASE);
#endif
    DWORD offset = 0, total = 0, count = 0;
    DWORD log = plan_text(0, "UIX Lite selective download (test only)\r\n");
#ifdef UIX_INSTALLER_TEST
    if (local_release) log = plan_text(log, "Source: local signed release\r\n");
#endif
#ifdef UIX_SIGNED
    log = plan_text(log, "Verified signed release: ");
    log = plan_text(log, signed_version);
    log = plan_text(log, "\r\n");
#endif
    for (DWORD i = 0; i < entry_count; ++i) {
        if (!parse_release_entry(i, length, &offset)) return 13;
        PlanEntry* item = &plan[i];
        SelectiveEntry* entry = &selective[i];
#ifdef UIX_INSTALLER_TEST
        if (installer_alternate_dashboard && same_text(item->destination, "C:\\xboxdash.xbe"))
            memcpy(item->destination, "C:\\xb0xdash.xbe", sizeof("C:\\xb0xdash.xbe"));
#endif
#ifdef UIX_INSTALLER_TEST
        if (local_release) {
            if (!read_local_release_file(entry->source, item->length, entry->digest, 0, 0)) return 37;
#ifdef UIX_SIGNED_APPLY
            __atomic_store_n(&signed_plan_progress, SIGNED_PLAN_PROGRESS_END * ++checked / checks, __ATOMIC_RELEASE);
#endif
        }
#endif
        int match = local_file_matches(item, entry->digest);
        if (match < 0) return 11;
#ifdef UIX_SIGNED_APPLY
        __atomic_store_n(&signed_plan_progress, SIGNED_PLAN_PROGRESS_END * ++checked / checks, __ATOMIC_RELEASE);
#endif
        log = plan_text(log, match ? "KEEP " : "FETCH ");
        log = plan_text(log, item->destination);
        log = plan_text(log, "\r\n");
        if (!match) {
            if (item->length > 67108864u-total) return 13;
            entry->fetch = 1;
            total += item->length;
            ++count;
        }
    }
    log = plan_text(log, "Files to fetch=");
    log = plan_number(log, count);
    log = plan_text(log, "\r\nPayload bytes=");
    log = plan_number(log, total);
    log = plan_text(log, "\r\n");
    write_trace("T:\\uixdelta.log", plan_log, log);
    if (!total && !migrate_legacy) return 14;
    unsigned long long space;
    DWORD cluster;
    if (!volume_info(1, &space, &cluster)) return 11;
    if (space < (unsigned long long)total + (unsigned long long)cluster*(count+1)) return 12;
#ifdef UIX_INSTALLER_TEST
    if (installer_archive_pending && !archive_installer_transaction()) return 36;
#endif
    int reuse_staging = 0;
    if (!CreateDirectory_("T:\\uixdelta", 0)) {
#ifdef UIX_INSTALLER_TEST
        if (installer_standalone && installer_mode != INSTALLER_RETAIL) return 10;
        HANDLE dir;
        int status = open_live(&dir, "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\uixbackup", 1);
        if (status >= 0) { NtClose_(dir); return 10; }
        if ((DWORD)status != 0xc0000034u && (DWORD)status != 0xc000003au &&
            (DWORD)status != 0xc000000fu) return 10;
        if (open_live(&dir, "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000\\uixdelta", 1) < 0 ||
            NtClose_(dir) != 0) return 10;
        reuse_staging = 1;
#else
        return 10;
#endif
    }
#ifdef UIX_SIGNED_APPLY
    __atomic_store_n(&signed_plan_progress, SIGNED_PLAN_PROGRESS_END, __ATOMIC_RELEASE);
#endif
    expected_size = total;
    for (DWORD i = 0; i < entry_count; ++i) {
        if (!selective[i].fetch) continue;
        char target[] = "T:\\uixdelta\\file00.bin";
        target[16] = (char)('0' + i/10);
        target[17] = (char)('0' + i%10);
        char path[224];
        release_path(path, selective[i].source);
#ifdef UIX_SIGNED_APPLY
        if (reuse_staging && staged_file_matches(target, plan[i].length, selective[i].digest)) {
            downloaded += plan[i].length;
            continue;
        }
        DWORD prior = downloaded;
        int ok = 0;
        for (int attempt = 0; attempt < 3; ++attempt) {
            HANDLE file = CreateFileA_(target, GENERIC_WRITE, 0, 0,
                                      attempt || reuse_staging ? CREATE_ALWAYS : 1, FILE_ATTRIBUTE_NORMAL, 0);
            if (file == (HANDLE)-1) return 5;
#ifdef UIX_INSTALLER_TEST
            if (local_release)
                ok = read_local_release_file(selective[i].source, plan[i].length,
                                             selective[i].digest, 0, file);
            else
#endif
                ok = fetch_file(path, plan[i].length, selective[i].digest, 0, file);
            if (ok) ok = flush_handle(file);
            if (NtClose_(file) != 0) return 15;
            if (ok) break;
            downloaded = prior;
        }
        if (!ok) {
#ifdef UIX_INSTALLER_TEST
            if (local_release) return 37;
#endif
            log_http_failure(path);
            return 15;
        }
#else
        HANDLE file = CreateFileA_(target, GENERIC_WRITE, 0, 0, 1, FILE_ATTRIBUTE_NORMAL, 0);
        if (file == (HANDLE)-1) return 5;
        int ok = fetch_file(path, plan[i].length, selective[i].digest, 0, file);
        int closed = NtClose_(file);
        if (!ok) log_http_failure(path);
        if (closed != 0 || !ok) return 15;
#endif
    }
#ifdef UIX_PREPARE
    return prepare_changes(count);
#else
    return 1;
#endif
}
