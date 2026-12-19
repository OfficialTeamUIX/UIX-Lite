#include "sha256.h"
#include "unzip.h"

typedef unsigned char BYTE;
typedef unsigned short WORD;
typedef unsigned int DWORD;
typedef int BOOL;
typedef void* HANDLE;

#define STDCALL __attribute__((stdcall))
#define INVALID_SOCKET ((int)-1)
#define GENERIC_WRITE 0x40000000u
#define FILE_SHARE_READ 1u
#define CREATE_ALWAYS 2u
#define FILE_ATTRIBUTE_NORMAL 0x80u

typedef struct { WORD family; WORD port; DWORD address; BYTE zero[8]; } sockaddr_in;
typedef struct { DWORD len; char* buf; } WSABUF;
typedef struct { DWORD count; int socket; } socket_set;
typedef struct { int seconds; int microseconds; } socket_timeout;
typedef struct { DWORD status; DWORD information; } IO_STATUS_BLOCK;

#define socket_          ((int (STDCALL *)(int,int,int))0x0007B5AD)
#define closesocket_     ((int (STDCALL *)(int))0x0007B5B8)
#define connect_         ((int (STDCALL *)(int,const void*,int))0x0007B5F3)
#define ioctlsocket_     ((int (STDCALL *)(int,DWORD,DWORD*))0x0007B5CE)
#define setsockopt_      ((int (STDCALL *)(int,int,int,const void*,int))0x0007B5D9)
#define select_          ((int (STDCALL *)(int,socket_set*,socket_set*,socket_set*,const socket_timeout*))0x0007B5FE)
#define WSARecv_         ((int (STDCALL *)(int,WSABUF*,DWORD,DWORD*,DWORD*,void*,void*))0x0007B627)
#define WSASendTo_       ((int (STDCALL *)(int,WSABUF*,DWORD,DWORD*,DWORD,const void*,int,void*,void*))0x0007B645)
#define CreateFileA_     ((HANDLE (STDCALL *)(const char*,DWORD,DWORD,void*,DWORD,DWORD,HANDLE))0x00019886)
#define NtClose_         ((int (STDCALL *)(HANDLE))(*(void**)0x00012018))
#define NtWriteFile_     ((int (STDCALL *)(HANDLE,HANDLE,void*,void*,IO_STATUS_BLOCK*,const void*,DWORD,const long long*))(*(void**)0x00012074))
#define CreateThread_    ((HANDLE (STDCALL *)(void*,DWORD,DWORD (STDCALL *)(void*),void*,DWORD,DWORD*))0x1ad19)
#define ReadFile_        ((BOOL (STDCALL *)(HANDLE,void*,DWORD,DWORD*,void*))0x19377)
#define SetFilePointer_  ((DWORD (STDCALL *)(HANDLE,int,int*,DWORD))0x195be)
#define CreateDirectory_ ((BOOL (STDCALL *)(const char*,void*))0x3717d)
typedef struct { WORD length, capacity; const char* buffer; } AnsiString;
typedef struct { HANDLE root; AnsiString* name; DWORD flags; } ObjectAttributes;
typedef struct { unsigned long long total, free; DWORD sectors, bytes; } VolumeSize;
#define NtOpenFile_ ((int (STDCALL *)(HANDLE*,DWORD,ObjectAttributes*,IO_STATUS_BLOCK*,DWORD,DWORD))(*(void**)0x12070))
#define IoCreateSymbolicLink_ ((int (STDCALL *)(AnsiString*,AnsiString*))(*(void**)0x1200c))
#define NtQueryVolume_ ((int (STDCALL *)(HANDLE,IO_STATUS_BLOCK*,void*,DWORD,DWORD))(*(void**)0x1206c))

static int dashboard_update;
static int update_skin_enabled;
static DWORD descriptor_size;
static volatile DWORD downloaded, expected_size, download_result;
static volatile int worker_started;
static int verified_frame;
#ifdef UIX_SIGNED_APPLY
#define SIGNED_PLAN_PROGRESS_END 200u
static DWORD signed_plan_progress;
static volatile DWORD signed_work_progress;
static float signed_visible_progress;
#endif
#if defined(UIX_INSTALLER_TEST) || defined(UIX_RETAIL_RESTORE)
enum { INSTALLER_UNKNOWN, INSTALLER_RETAIL, INSTALLER_UIX, INSTALLER_LEGACY, INSTALLER_RESUME, INSTALLER_BLOCKED };
#endif
#ifdef UIX_INSTALLER_TEST
static int installer_mode;
static int installer_standalone;
static BYTE installer_alternate_dashboard;
static BYTE installer_archive_pending;
static int archive_installer_transaction(void);
#endif
#ifdef UIX_VIDEO_720P
#include "video720.inc"
#endif
static char transfer[16384];
static BYTE zip_tail[8192];
static DWORD zip_tail_size;
static char response[4096];
static char logbuf[1400];
static WORD probe_text[48] = {
    'T','e','a','m','U','I','X',':',' ','H','T','T','P',' ','-','-','-',
    ' ','(','-','-','-','-',')',0
};

static DWORD append_text(DWORD n, const char* text)
{
    while (*text && n + 1 < sizeof(logbuf)) logbuf[n++] = *text++;
    return n;
}

static DWORD append_uint(DWORD n, DWORD value)
{
    char digits[11]; DWORD count = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value && count < sizeof(digits));
    while (count && n + 1 < sizeof(logbuf)) logbuf[n++] = digits[--count];
    return n;
}

static int mount_staging_drive(void);

static void write_trace(const char* path, const char* message, DWORD length)
{
    HANDLE file = CreateFileA_(path, GENERIC_WRITE, FILE_SHARE_READ, 0,
                               CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (file != (HANDLE)-1) {
        IO_STATUS_BLOCK io = {0, 0};
        NtWriteFile_(file, 0, 0, 0, &io, message, length, 0);
        NtClose_(file);
    }
}

static void write_log(int socket_rc, int send_rc, DWORD sent, int recv_rc, DWORD received)
{
    DWORD n = 0;
    n = append_text(n, "UIX update HTTP probe\r\nMode=Dashboard update\r\nLaunchType=");
    // The stock launch-info reader at 0x17345 dereferences this kernel slot.
    const DWORD* launch_page = **(const DWORD***)0x12000;
    n = launch_page ? append_uint(n, launch_page[0]) : append_text(n, "none");
    n = append_text(n, "\r\nsocket/connect="); n = append_uint(n, (DWORD)socket_rc);
    n = append_text(n, "\r\nsend_rc="); n = append_uint(n, (DWORD)send_rc);
    n = append_text(n, " sent="); n = append_uint(n, sent);
    n = append_text(n, "\r\nrecv_rc="); n = append_uint(n, (DWORD)recv_rc);
    n = append_text(n, " received="); n = append_uint(n, received);
    n = append_text(n, "\r\n--- response ---\r\n");
    for (DWORD i = 0; i < received && n + 1 < sizeof(logbuf); ++i) logbuf[n++] = response[i];
    logbuf[n] = 0;

    write_trace("T:\\uixupdate.log", logbuf, n);
}

static DWORD socket_error(void)
{
    DWORD* tls;
    __asm__ volatile("movl %%fs:4, %0" : "=r"(tls));
    return *(DWORD*)(tls[*(DWORD*)0x98adc] + 8);
}

static int wait_socket_seconds(int socket, int write, int* result, int seconds)
{
    socket_set ready = {1, socket};
    socket_set failed = {1, socket};
    const socket_timeout timeout = {seconds, 0};
    int count = select_(0, write ? 0 : &ready, write ? &ready : 0,
                       &failed, &timeout);
    *result = count < 0 ? -1 : failed.count ? 2 : count == 0 ? 0 : 1;
    return count > 0 && ready.count != 0 && failed.count == 0;
}

static int wait_socket(int socket, int write, int* result)
{
    return wait_socket_seconds(socket, write, result, 2);
}

static int descriptor_line(const char* body, DWORD length, const char* line)
{
    for (DWORD i = 0; i < length; ) {
        DWORD j = i;
        while (j < length && body[j] != '\r' && body[j] != '\n' &&
               line[j-i] && body[j] == line[j-i]) ++j;
        if (!line[j-i] && (j == length || body[j] == '\r' || body[j] == '\n'))
            return 1;
        while (i < length && body[i] != '\n') ++i;
        if (i < length) ++i;
    }
    return 0;
}

static int testing_descriptor(DWORD length)
{
    if (length < 12 || response[9] != '2' || response[10] != '0' || response[11] != '0')
        return 0;
    for (DWORD i = 0; i + 4 < length; ++i) {
        if (response[i] != '\r' || response[i+1] != '\n' ||
            response[i+2] != '\r' || response[i+3] != '\n') continue;
        const char* body = response + i + 4;
        DWORD size = length - i - 4;
        return descriptor_line(body, size, "[Channel]") &&
               descriptor_line(body, size, "FormatVersion=1") &&
               descriptor_line(body, size, "Channel=testing") &&
               descriptor_line(body, size, "Version=0.6-testing") &&
               descriptor_line(body, size, "TestOnly=true") &&
               descriptor_line(body, size, "SignatureMode=UnsignedTest");
    }
    return 0;
}

static DWORD header_end(const char* bytes, DWORD count);
static int field(const char* bytes, DWORD length, const char* key, char* out, DWORD cap);
static DWORD number(const char* text);

static int complete_descriptor(DWORD received)
{
    DWORD body = header_end(response, received);
    char size[16];
    if (!body) return 0;
    if (!field(response, body, "Content-Length: ", size, sizeof(size))) return 0;
    DWORD length = number(size);
    if (!length || length > sizeof(response)-body || received-body > length) return -1;
    if (received-body < length) return 0;
    return testing_descriptor(received) ? 1 : -1;
}

static void run_probe(void)
{
    static const char request[] =
        "GET /uix-lite/channels/testing.ini HTTP/1.0\r\n"
        "Host: teamuix.net\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    int s = socket_(2, 1, 0);
    int crc = -1;
    int connect_wait = -2, response_wait = -2;
    DWORD error = s == INVALID_SOCKET ? socket_error() : 0;
    const char* stage = "SOCK";
    int src = -1, rrc = -1; DWORD sent = 0, received = 0;
    if (s != INVALID_SOCKET) {
        sockaddr_in server;
        server.family = 2; server.port = 0x5000; server.address = 0x9A03E8AC;
        for (DWORD i = 0; i < sizeof(server.zero); ++i) server.zero[i] = 0;
        DWORD nonblocking = 1;
        BYTE* network = *(BYTE**)0x99bc0;
        const void* context = network ? *(const void**)(network + 0xaec) : 0;
        stage = "OPTS";
        if (context && setsockopt_(s, 0xffff, 0x4001, context, 4) != 0) {
            error = socket_error();
        } else if (context && (stage = "IOCT",
                               ioctlsocket_(s, 0x8004667Eu, &nonblocking) == 0)) {
            stage = "CONN";
            crc = connect_(s, &server, sizeof(server));
            if (crc != 0) {
                error = socket_error();
                if (error == 10035 && wait_socket(s, 1, &connect_wait)) crc = 0;
            }
        } else if (context) {
            error = socket_error();
        }
        if (crc == 0) {
            stage = "SEND";
            crc = 0;
            WSABUF out; out.len = sizeof(request) - 1; out.buf = (char*)request;
            src = WSASendTo_(s, &out, 1, &sent, 0, 0, 0, 0, 0);
            if (src != 0) error = socket_error();
            if (src == 0 && sent != out.len) src = -1;
            if (src == 0) {
                stage = "RECV";
                for (int read = 0; read < 16 && received < sizeof(response); ++read) {
                    if (!wait_socket(s, 0, &response_wait)) break;
                    WSABUF in = {sizeof(response) - received, response + received};
                    DWORD flags = 0, count = 0;
                    rrc = WSARecv_(s, &in, 1, &count, &flags, 0, 0);
                    if (rrc != 0) { error = socket_error(); break; }
                    if (count > in.len) break;
                    if (!count) break;
                    received += count;
                    int complete = complete_descriptor(received);
                    if (complete == 0) continue;
                    if (complete > 0) descriptor_size = received;
                    stage = descriptor_size ? "TEST" : "BODY";
                    break;
                }
            }
        }
        closesocket_(s);
    }
    write_log(crc, src, sent, rrc, received);
    if (received >= 12 && response[0] == 'H' && response[8] == ' ' &&
        response[9] >= '1' && response[9] <= '5' &&
        response[10] >= '0' && response[10] <= '9' &&
        response[11] >= '0' && response[11] <= '9') {
        for (DWORD i = 0; i < 3; ++i) probe_text[14+i] = response[9+i];
    }
    for (DWORD i = 0; i < 4; ++i) probe_text[19+i] = stage[i];
    probe_text[24] = ' ';
    probe_text[25] = 'E';
    for (int i = 30; i >= 26; --i) {
        probe_text[i] = (WORD)('0' + error % 10);
        error /= 10;
    }
    probe_text[31] = ' ';
    probe_text[32] = 'W';
    probe_text[33] = connect_wait == -2 ? '-' :
                     connect_wait == -1 ? 'E' : (WORD)('0' + connect_wait);
}

static DWORD header_end(const char* bytes, DWORD count)
{
    for (DWORD i = 0; i + 3 < count; ++i)
        if (bytes[i] == '\r' && bytes[i+1] == '\n' &&
            bytes[i+2] == '\r' && bytes[i+3] == '\n') return i + 4;
    return 0;
}

static int field(const char* bytes, DWORD length, const char* key, char* out, DWORD cap)
{
    for (DWORD i = 0; i < length; ) {
        DWORD j = 0;
        while (i + j < length && key[j] && bytes[i+j] == key[j]) ++j;
        if (!key[j]) {
            DWORD n = 0;
            while (i+j < length && bytes[i+j] != '\r' && bytes[i+j] != '\n') {
                if (n+1 >= cap) return 0;
                out[n++] = bytes[i+j++];
            }
            out[n] = 0;
            return n != 0;
        }
        while (i < length && bytes[i++] != '\n') {}
    }
    return 0;
}

static DWORD number(const char* text)
{
    DWORD value = 0;
    for (; *text; ++text) {
        if (*text < '0' || *text > '9' || value > 6710886u) return 0;
        value = value * 10 + (DWORD)(*text - '0');
    }
    return value;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static int receive(int socket, char* buffer, DWORD capacity, DWORD* count)
{
    int ready;
#ifdef UIX_SIGNED_APPLY
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (!wait_socket_seconds(socket, 0, &ready, 8)) return 0;
        WSABUF in = {capacity, buffer};
        DWORD flags = 0;
        *count = 0;
        if (WSARecv_(socket, &in, 1, count, &flags, 0, 0) == 0) return *count <= capacity;
        if (socket_error() != 10035) return 0;
    }
    return 0;
#else
    if (!wait_socket(socket, 0, &ready)) return 0;
    WSABUF in = {capacity, buffer};
    DWORD flags = 0;
    *count = 0;
    return WSARecv_(socket, &in, 1, count, &flags, 0, 0) == 0 && *count <= capacity;
#endif
}

static DWORD zip_word(const BYTE* p)
{
    return (DWORD)p[0] | (DWORD)p[1] << 8;
}

static DWORD zip_dword(const BYTE* p)
{
    return zip_word(p) | zip_word(p+2) << 16;
}

static void keep_zip_tail(const BYTE* bytes, DWORD count)
{
    if (count >= sizeof(zip_tail)) {
        bytes += count - sizeof(zip_tail);
        count = sizeof(zip_tail);
        zip_tail_size = 0;
    } else if (zip_tail_size + count > sizeof(zip_tail)) {
        DWORD skip = zip_tail_size + count - sizeof(zip_tail);
        zip_tail_size -= skip;
        for (DWORD i = 0; i < zip_tail_size; ++i) zip_tail[i] = zip_tail[i+skip];
    }
    for (DWORD i = 0; i < count; ++i) zip_tail[zip_tail_size+i] = bytes[i];
    zip_tail_size += count;
}

static int zip_name_matches(const BYTE* name, DWORD size, const char* expected)
{
    DWORD i = 0;
    while (i < size && expected[i] && name[i] == expected[i]) ++i;
    return i == size && !expected[i];
}

static int zip_safe_name(const BYTE* name, DWORD size)
{
    if (!size || size > 160) return 0;
    DWORD component = 0;
    for (DWORD i = 0; i <= size; ++i) {
        int c = i == size ? '/' : name[i];
        if (c == '/') {
            if (!component || component > 42 || name[i-1] == '.') return 0;
            component = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return 0;
            ++component;
        }
    }
    return 1;
}

static int zip_same_name(const BYTE* a, const BYTE* b, DWORD length)
{
    for (DWORD i = 0; i < length; ++i) {
        BYTE x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
        if (x != y) return 0;
    }
    return 1;
}

static int validate_zip_directory(DWORD total)
{
    if (zip_tail_size < 22) return 0;
    DWORD end = zip_tail_size - 22;
    const BYTE* eocd = zip_tail + end;
    // Test packages are single-disk ZIP32 archives with no comment.
    if (zip_dword(eocd) != 0x06054b50 || zip_dword(eocd+4) || zip_word(eocd+20)) return 0;
    DWORD count = zip_word(eocd+10), size = zip_dword(eocd+12), offset = zip_dword(eocd+16);
    if (!count || count > 64 || zip_word(eocd+8) != count ||
        size > end || offset != total - 22 - size) return 0;
    DWORD pos = end - size, names[64], lengths[64], expanded = 0;
    int manifest = 0, signature = 0;
    for (DWORD i = 0; i < count; ++i) {
        if (end-pos < 46) return 0;
        const BYTE* entry = zip_tail+pos;
        if (zip_dword(entry) != 0x02014b50 || zip_word(entry+8) || zip_word(entry+34)) return 0;
        DWORD method = zip_word(entry+10), packed = zip_dword(entry+20), unpacked = zip_dword(entry+24);
        DWORD n = zip_word(entry+28), local = zip_dword(entry+42);
        DWORD span = 46 + n + zip_word(entry+30) + zip_word(entry+32);
        if (span > end-pos || local >= offset || packed > offset-local ||
            (method != 0 && method != 8) || (method == 0 && packed != unpacked) ||
            unpacked > 67108864u-expanded || !zip_safe_name(entry+46, n)) return 0;
        expanded += unpacked;
        for (DWORD j = 0; j < i; ++j)
            if (lengths[j] == n && zip_same_name(zip_tail+names[j], entry+46, n)) return 0;
        names[i] = pos+46;
        lengths[i] = n;
        if (zip_name_matches(entry+46, n, "manifest.ini")) manifest = 1;
        else if (zip_name_matches(entry+46, n, "manifest.sig")) signature = 1;
        else if (!zip_name_matches(entry+46, n, "release-notes.txt") &&
                 !(n > 10 && (zip_name_matches(entry+46, 10, "payload/C/") ||
                              zip_name_matches(entry+46, 10, "payload/E/")))) return 0;
        pos += span;
    }
    return pos == end && manifest && signature;
}

static int volume_info(int volume, unsigned long long* free_bytes, DWORD* cluster);

static DWORD download_package(void)
{
    char path[160], size[16], digest[65], request[320];
    DWORD start = header_end(response, descriptor_size);
    if (!start || !field(response+start, descriptor_size-start, "PackageURL=", path, sizeof(path)) ||
        !field(response+start, descriptor_size-start, "PackageSize=", size, sizeof(size)) ||
        !field(response+start, descriptor_size-start, "PackageSHA256=", digest, sizeof(digest))) return 2;
    DWORD total = number(size);
    if (!total || total > 67108864u) return 2;
    unsigned long long free_bytes;
    DWORD cluster;
    if (!volume_info(1, &free_bytes, &cluster)) return 11;
    if (free_bytes < ((total - 1) / cluster + 1ull) * cluster) return 12;
    for (DWORD i = 0; i < 64; ++i) if (hex_digit(digest[i]) < 0) return 2;
    if (digest[64]) return 2;
    static const char directory[] = "releases/";
    for (DWORD i = 0; i < sizeof(directory)-1; ++i) if (path[i] != directory[i]) return 2;
    for (DWORD i = 0; path[i]; ++i) {
        char c = path[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '/' || c == '_' || c == '-' || c == '.')) return 2;
        if (c == '.' && path[i+1] == '.') return 2;
    }
    expected_size = total;
    static const char prefix[] = "GET /uix-lite/";
    static const char suffix[] = " HTTP/1.0\r\nHost: teamuix.net\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    DWORD length = 0;
    for (DWORD i = 0; prefix[i]; ++i) request[length++] = prefix[i];
    for (DWORD i = 0; path[i]; ++i) request[length++] = path[i];
    for (DWORD i = 0; suffix[i]; ++i) request[length++] = suffix[i];

    int socket = socket_(2, 1, 0);
    if (socket == INVALID_SOCKET) return 3;
    HANDLE file = (HANDLE)-1;
    DWORD result = 3, enabled = 1, count = 0, used = 0, body = 0;
    int ready;
    const sockaddr_in server = {2, 0x5000, 0x9a03e8ac, {0}};
    BYTE* network = *(BYTE**)0x99bc0;
    const void* context = network ? *(const void**)(network + 0xaec) : 0;
    if (!context || setsockopt_(socket, 0xffff, 0x4001, context, 4) != 0 ||
        ioctlsocket_(socket, 0x8004667eu, &enabled) != 0) goto cleanup;
    if (connect_(socket, &server, sizeof(server)) != 0 &&
        (socket_error() != 10035 || !wait_socket(socket, 1, &ready))) goto cleanup;
    WSABUF out = {length, request};
    if (WSASendTo_(socket, &out, 1, &count, 0, 0, 0, 0, 0) != 0 || count != length) goto cleanup;

    do {
        if (!receive(socket, transfer+used, sizeof(transfer)-used, &count) || !count) goto cleanup;
        used += count;
        body = header_end(transfer, used);
    } while (!body && used < 4096);
    if (body < 12 || transfer[9] != '2' || transfer[10] != '0' || transfer[11] != '0' ||
        field(transfer, body, "Transfer-Encoding:", size, sizeof(size)) ||
        !field(transfer, body, "Content-Length: ", size, sizeof(size)) || number(size) != total) {
        result = 4;
        goto cleanup;
    }
    file = CreateFileA_("T:\\uixdownload.part", GENERIC_WRITE, 0, 0, 1, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == (HANDLE)-1) { result = 5; goto cleanup; }
    Sha256 hash;
    sha256_init(&hash);
    count = used - body;
    for (;;) {
        DWORD written = downloaded;
        if (count > total-written) { result = 4; goto cleanup; }
        if (count) {
            IO_STATUS_BLOCK io = {0, 0};
            if (NtWriteFile_(file, 0, 0, 0, &io, transfer+body, count, 0) != 0 ||
                io.information != count) { result = 5; goto cleanup; }
            sha256_update(&hash, (const BYTE*)transfer+body, count);
            keep_zip_tail((const BYTE*)transfer+body, count);
            downloaded = written + count;
        }
        if (downloaded == total) break;
        body = 0;
        if (!receive(socket, transfer, sizeof(transfer), &count) || !count) goto cleanup;
    }
    BYTE actual[32];
    sha256_final(&hash, actual);
    result = 1;
    for (DWORD i = 0; i < 32; ++i) {
        if (actual[i] != (hex_digit(digest[i*2])*16 + hex_digit(digest[i*2+1]))) {
            result = 6;
            break;
        }
    }
    if (result == 1 && !validate_zip_directory(total)) result = 8;
cleanup:
    if (file != (HANDLE)-1 && NtClose_(file) != 0) result = 5;
    closesocket_(socket);
    return result;
}

static ZIPFILE staging_zip;
static char staging_manifest[12288];
#ifdef UIX_TRUSTED_INSTALLER
static char plan_log[24576];
#else
static char plan_log[8192];
#endif
typedef struct {
    char destination[160];
    DWORD length, order, old_size;
    int if_missing, skip, exists;
} PlanEntry;
#ifdef UIX_SELECTIVE
static PlanEntry plan[61];
#else
static PlanEntry plan[22];
#endif

static void* stage_open(const char* path, int32_t* size)
{
    HANDLE file = CreateFileA_(path, 0x80000000u, FILE_SHARE_READ, 0, 3, FILE_ATTRIBUTE_NORMAL, 0);
    if (file == (HANDLE)-1) return 0;
    DWORD actual = SetFilePointer_(file, 0, 0, 2);
    if (actual != expected_size || SetFilePointer_(file, 0, 0, 0) != 0) {
        NtClose_(file);
        return 0;
    }
    *size = (int32_t)actual;
    return file;
}

static int32_t stage_read(void* state, uint8_t* bytes, int32_t length)
{
    ZIPFILE* file = state;
    DWORD got = 0;
    if (length < 0 || !file->fHandle ||
        !ReadFile_(file->fHandle, bytes, (DWORD)length, &got, 0)) return 0;
    return (int32_t)got;
}

static int32_t stage_seek(void* state, int32_t offset, int origin)
{
    ZIPFILE* file = state;
    if (!file->fHandle || origin < 0 || origin > 2) return -1;
    return SetFilePointer_(file->fHandle, offset, 0, (DWORD)origin) == 0xffffffffu ? -1 : 0;
}

static int open_live(HANDLE* file, const char* path, int directory)
{
    AnsiString name = {0, 0, path};
    while (path[name.length]) ++name.length;
    name.capacity = name.length + 1;
    ObjectAttributes attributes = {0, &name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    return NtOpenFile_(file, 0x80100000u, &attributes, &io, 7, directory ? 0x21 : 0x60);
}

#include "update_skin.inc"
#ifdef UIX_SHELL_WAVER
#include "update_waver.inc"
#endif

static const char* partition(int volume)
{
    return volume ? "\\Device\\Harddisk0\\Partition1\\" : "\\Device\\Harddisk0\\Partition2\\";
}

static int same_text(const char* left, const char* right)
{
    while (*left && *left == *right) { ++left; ++right; }
    return *left == *right;
}

static int valid_destination(const char* source, const char* dest, DWORD order, int if_missing)
{
    if (dest[0] != source[8] || dest[1] != ':' || dest[2] != '\\') return 0;
    for (DWORD i = 10, j = 3; ; ++i, ++j) {
        int c = source[i] == '/' ? '\\' : source[i];
        if (c != dest[j]) return 0;
        if (!c) break;
    }
    if (same_text(dest, "C:\\xboxdash.xbe")) return !if_missing && order == 100;
    if (same_text(dest, "C:\\xodash\\update.xbe")) return !if_missing && order == 90;
    if (same_text(dest, "C:\\xodash\\xonlinedash.xbe")) return !if_missing && order == 80;
    if (zip_name_matches((const BYTE*)source, 31, "payload/C/xboxdashdata.185ead00")) {
        const char* file = source+31;
        if (*file++ != '/') return 0;
        DWORD n = 0;
        while (file[n] && file[n] != '/') ++n;
        return !if_missing && order == 20 && n > 4 && same_text(file+n-4, ".xip");
    }
    if (order != 10) return 0;
    if (!if_missing)
        return same_text(dest, "E:\\TDATA\\fffe0000\\UIXLite\\xlate.ini") ||
               same_text(dest, "E:\\TDATA\\fffe0000\\UIXLite\\Skins\\Stock\\Stock.ini");
#ifdef UIX_SELECTIVE
    static const char skins[] = "E:\\TDATA\\fffe0000\\UIXLite\\Skins\\";
    DWORD i = 0;
    while (skins[i] && dest[i] == skins[i]) ++i;
    if (!skins[i] && dest[i]) return 1;
#endif
    return same_text(dest, "E:\\TDATA\\fffe0000\\UIXLite\\config.ini") ||
           same_text(dest, "E:\\TDATA\\fffe0000\\UIXLite\\Skins\\Stock\\Stock.ini") ||
           same_text(dest, "E:\\TDATA\\fffe0000\\UIXLite\\Skins\\Stock2\\Stock2.ini");
}

static DWORD plan_text(DWORD used, const char* value)
{
    while (*value && used < sizeof(plan_log)) plan_log[used++] = *value++;
    return used;
}

static DWORD plan_number(DWORD used, DWORD value)
{
    char digits[10];
    DWORD n = 0;
    do { digits[n++] = (char)('0' + value%10); value /= 10; } while (value);
    while (n && used < sizeof(plan_log)) plan_log[used++] = digits[--n];
    return used;
}

static int volume_info(int volume, unsigned long long* free_bytes, DWORD* cluster)
{
    HANDLE handle = 0;
    int status = open_live(&handle, partition(volume), 1);
    if (status < 0) return 0;
    VolumeSize size;
    IO_STATUS_BLOCK io = {0, 0};
    status = NtQueryVolume_(handle, &io, &size, sizeof(size), 3);
    NtClose_(handle);
    if (status < 0 || !size.sectors || !size.bytes ||
        size.sectors > 65536 || size.bytes > 16384) return 0;
    *cluster = size.sectors * size.bytes;
    *free_bytes = size.free * *cluster;
    return 1;
}

static DWORD write_staging_plan(void)
{
    DWORD used = plan_text(0, "UIX Lite install plan (dry run)\r\n");
    unsigned long long free_bytes[2], required[2] = {0, 0};
    DWORD cluster[2];
    int ok = volume_info(0, &free_bytes[0], &cluster[0]) &&
             volume_info(1, &free_bytes[1], &cluster[1]);
    if (!ok) used = plan_text(used, "Could not query free space on both volumes.\r\n");
    DWORD selected = 0;
    for (DWORD step = 0; step < 22; ++step) {
        DWORD index = 22;
        for (DWORD i = 0; i < 22; ++i)
            if (!(selected & (1u << i)) && (index == 22 || plan[i].order < plan[index].order)) index = i;
        selected |= 1u << index;
        PlanEntry* entry = plan+index;
        int volume = entry->destination[0] == 'E';
        char native[200];
        const char* root = partition(volume);
        DWORD n = 0;
        while (*root) native[n++] = *root++;
        for (const char* p = entry->destination+3; (* (native+n++) = *p++); ) {}
        HANDLE live;
        int status = open_live(&live, native, 0);
        if (status >= 0) {
            entry->exists = 1;
            entry->old_size = SetFilePointer_(live, 0, 0, 2);
            NtClose_(live);
        }
        int missing = (DWORD)status == 0xc0000034u || (DWORD)status == 0xc000003au ||
                      (DWORD)status == 0xc000000fu;
        int unknown = status < 0 ? !missing : entry->old_size == 0xffffffffu;
        entry->skip = entry->if_missing && entry->exists;
        used = plan_number(used, entry->order);
        used = plan_text(used, " file");
        if (index < 10) used = plan_text(used, "0");
        used = plan_number(used, index);
        used = plan_text(used, ".bin ");
        used = plan_text(used, unknown ? "UNKNOWN " : entry->skip ? "KEEP " :
                               entry->exists ? "REPLACE " : "CREATE ");
        used = plan_text(used, entry->destination);
        used = plan_text(used, "\r\n");
        if (ok && !unknown && !entry->skip) {
            DWORD unit = cluster[volume];
            required[volume] += ((entry->length-1)/unit+1) * (unsigned long long)unit;
            if (entry->old_size)
                required[volume] += ((entry->old_size-1)/unit+1) * (unsigned long long)unit;
        }
        if (unknown) ok = 0;
    }
    if (ok) for (int i = 0; i < 2; ++i) {
        used = plan_text(used, i ? "E: free MiB=" : "C: free MiB=");
        used = plan_number(used, (DWORD)(free_bytes[i] >> 20));
        used = plan_text(used, " required MiB (rounded up)=");
        used = plan_number(used, (DWORD)((required[i]+1048575) >> 20));
        used = plan_text(used, "\r\n");
    }
    DWORD result = !ok ? 11 : required[0] > free_bytes[0] || required[1] > free_bytes[1] ? 12 : 1;
    used = plan_text(used, result == 1 ? "PLAN READY\r\n" :
                           result == 12 ? "INSUFFICIENT SPACE\r\n" : "PLAN INCOMPLETE\r\n");
    write_trace("T:\\uixplan.log", plan_log, used);
    return result;
}

static void stage_close(void* state)
{
    ZIPFILE* file = state;
    if (file->fHandle) NtClose_(file->fHandle);
    file->fHandle = 0;
}

static int stage_entry(unzFile zip, const char* source, const char* target,
                       DWORD size, const char* digest)
{
    unz_file_info info;
    if (unzLocateFile(zip, source, 1) != UNZ_OK ||
        unzGetCurrentFileInfo(zip, &info, 0, 0, 0, 0, 0, 0) != UNZ_OK ||
        info.uncompressed_size != size || unzOpenCurrentFile(zip) != UNZ_OK) return 0;
    HANDLE file = CreateFileA_(target, GENERIC_WRITE, 0, 0, 1, FILE_ATTRIBUTE_NORMAL, 0);
    int ok = file != (HANDLE)-1;
    Sha256 hash;
    DWORD written = 0;
    sha256_init(&hash);
    while (ok && written < size) {
        DWORD remaining = size - written;
        int got = unzReadCurrentFile(zip, (BYTE*)transfer,
                                    remaining < sizeof(transfer) ? remaining : sizeof(transfer));
        IO_STATUS_BLOCK io = {0, 0};
        if (got <= 0 || (DWORD)got > remaining ||
            NtWriteFile_(file, 0, 0, 0, &io, transfer, (DWORD)got, 0) != 0 ||
            io.information != (DWORD)got) {
            ok = 0;
            break;
        }
        sha256_update(&hash, (const BYTE*)transfer, (DWORD)got);
        written += (DWORD)got;
    }
    if (unzCloseCurrentFile(zip) != UNZ_OK) ok = 0;
    if (file != (HANDLE)-1 && NtClose_(file) != 0) ok = 0;
    BYTE actual[32];
    sha256_final(&hash, actual);
    for (DWORD i = 0; i < 32 && ok; ++i) {
        int high = hex_digit(digest[2*i]), low = hex_digit(digest[2*i+1]);
        if (high < 0 || low < 0 || actual[i] != high*16 + low) ok = 0;
    }
    return ok && written == size;
}

static DWORD extract_staging(void)
{
    unzFile zip = unzOpen("T:\\uixdownload.part", 0, 0, &staging_zip,
                          stage_open, stage_read, stage_seek, stage_close);
    if (!zip) {
        stage_close(&staging_zip);
        return 9;
    }
    DWORD result = 9;
    if (unzLocateFile(zip, "manifest.ini", 1) != UNZ_OK || unzOpenCurrentFile(zip) != UNZ_OK)
        goto done;
    DWORD used = 0;
    int got;
    do {
        got = unzReadCurrentFile(zip, (BYTE*)staging_manifest+used, sizeof(staging_manifest)-used);
        if (got > 0) used += (DWORD)got;
    } while (got > 0 && used < sizeof(staging_manifest));
    if (unzCloseCurrentFile(zip) != UNZ_OK || got != 0 || !used) goto done;
    if (!descriptor_line(staging_manifest, used, "Product=UIX-Lite") ||
        !descriptor_line(staging_manifest, used, "FormatVersion=1") ||
        !descriptor_line(staging_manifest, used, "Version=0.6-testing") ||
        !descriptor_line(staging_manifest, used, "TestOnly=true") ||
        !descriptor_line(staging_manifest, used, "FileCount=22")) goto done;
    if (!CreateDirectory_("T:\\uixstage", 0)) { result = 10; goto done; }
    DWORD offset = 0;
    for (DWORD index = 0; index < 22; ++index) {
        char section[10] = "[File00]";
        DWORD close = index < 10 ? 6 : 7;
        section[5] = (char)('0' + (index < 10 ? index : index/10));
        if (index >= 10) section[6] = (char)('0' + index%10);
        section[close] = ']';
        section[close+1] = 0;
        while (offset < used) {
            DWORD i = 0;
            while (section[i] && offset+i < used && staging_manifest[offset+i] == section[i]) ++i;
            if (!section[i] && offset+i < used &&
                (staging_manifest[offset+i] == '\r' || staging_manifest[offset+i] == '\n')) break;
            while (offset < used && staging_manifest[offset++] != '\n') {}
        }
        if (offset == used) goto done;
        DWORD end = offset+1;
        while (end < used && !(staging_manifest[end-1] == '\n' && staging_manifest[end] == '[')) ++end;
        char source[160], size[16], digest[65];
        if (!field(staging_manifest+offset, end-offset, "Source=", source, sizeof(source)) ||
            !field(staging_manifest+offset, end-offset, "Size=", size, sizeof(size)) ||
            !field(staging_manifest+offset, end-offset, "SHA256=", digest, sizeof(digest))) goto done;
        for (DWORD i = 0; source[i]; ++i) if (source[i] == '\\') source[i] = '/';
        DWORD name_length = 0, digest_length = 0;
        while (source[name_length]) ++name_length;
        while (digest[digest_length]) ++digest_length;
        if (digest_length != 64 || name_length <= 10 ||
            !(zip_name_matches((BYTE*)source, 10, "payload/C/") ||
              zip_name_matches((BYTE*)source, 10, "payload/E/")) || !zip_safe_name((BYTE*)source, name_length)) goto done;
        char target[] = "T:\\uixstage\\file00.bin";
        target[16] = (char)('0' + index/10);
        target[17] = (char)('0' + index%10);
        DWORD length = number(size);
        PlanEntry* item = plan+index;
        char order[8], policy[12];
        if (!field(staging_manifest+offset, end-offset, "Destination=", item->destination, sizeof(item->destination)) ||
            !field(staging_manifest+offset, end-offset, "InstallOrder=", order, sizeof(order)) ||
            !field(staging_manifest+offset, end-offset, "Policy=", policy, sizeof(policy))) goto done;
        item->length = length;
        item->order = number(order);
        item->if_missing = same_text(policy, "IfMissing");
        if ((!item->if_missing && !same_text(policy, "Replace")) ||
            !valid_destination(source, item->destination, item->order, item->if_missing)) goto done;
        for (DWORD i = 0; i < index; ++i)
            if (same_text(plan[i].destination, item->destination)) goto done;
        if (!length || !stage_entry(zip, source, target, length, digest)) goto done;
        offset = end;
    }
    result = 1;
done:
    unzClose(zip);
    return result == 1 ? write_staging_plan() : result;
}

#ifdef UIX_SELECTIVE
#ifdef UIX_RETAIL_RESTORE
static int native_create(HANDLE* file, const char* path, int directory);
#endif
#include "selective.inc"
#endif
#ifdef UIX_APPLY
#include "apply_test.inc"
#endif
#ifdef UIX_APPLY_PLAN
#include "apply_plan.inc"
#endif
#if defined(UIX_INSTALLER_TEST) || (defined(UIX_RETAIL_RESTORE) && !defined(UIX_RETAIL_RECOVERY))
#include "dashboard_layout.inc"
#endif
#ifdef UIX_INSTALLER_TEST
#include "installer_mode.inc"
#endif
#ifdef UIX_SELF_REPLACE
#include "self_replace.inc"
#endif
#ifdef UIX_RETAIL_RESTORE
#include "retail_restore.inc"
#endif
#ifdef UIX_COMBINED_INSTALLER
#include "installer_menu.inc"
#endif
#ifdef UIX_RECOVERY_FTP_PROBE
#include "recovery_ftp.inc"
#endif

static int mount_staging_drive(void)
{
    static const char link_path[] = "\\??\\T:";
    static const char title_path[] = "\\Device\\Harddisk0\\Partition1\\TDATA\\fffe0000";
    HANDLE directory;
    if (open_live(&directory, title_path, 1) < 0 || NtClose_(directory) != 0) return 0;
    AnsiString link = {sizeof(link_path)-1, sizeof(link_path), link_path};
    AnsiString target = {sizeof(title_path)-1, sizeof(title_path), title_path};
    DWORD status = (DWORD)IoCreateSymbolicLink_(&link, &target);
    return status == 0 || status == 0xc0000035u;
}

static DWORD STDCALL download_worker(void* unused)
{
    (void)unused;
#ifdef UIX_RECOVERY_FTP_PROBE
    while (ftp_session_active) FtpSleep(20);
#endif
    if (!mount_staging_drive()) { download_result = 11; return 0; }
#ifdef UIX_APPLY
#if defined(UIX_COMBINED_INSTALLER)
    DWORD result = run_combined_setup();
#elif defined(UIX_INSTALLER_TEST)
    DWORD result = run_installer();
#elif defined(UIX_RETAIL_RESTORE)
#ifdef UIX_RETAIL_RECOVERY
    DWORD result = retail_transaction(1, 0, 0);
#else
    DWORD result = retail_transaction(0, 0, 0);
#endif
#elif defined(UIX_SELF_REPLACE)
    DWORD result = self_replace_test();
#elif defined(UIX_SIGNED_APPLY) && !defined(UIX_RECOVERY)
    DWORD result = selective_download(0);
    if (result == 1) result = apply_manifest_plan();
#elif defined(UIX_APPLY_PLAN)
    DWORD result = apply_manifest_plan();
#else
    DWORD result = apply_or_restore();
#endif
    if (result == 20) record_apply_error();
    download_result = result;
#elif defined(UIX_SELECTIVE)
    download_result = selective_download(0);
#else
    run_probe();
    DWORD result = download_package();
    download_result = result == 1 ? extract_staging() : result;
#endif
    return 0;
}

#ifdef UIX_INSTALLER_TEST
__attribute__((used)) static int local_task;

int STDCALL patch_begin_update(void* entries, void* context, DWORD count,
                               DWORD flags, void** task)
{
    if (installer_standalone) {
#ifdef UIX_COMBINED_INSTALLER
        if (setup_action == SETUP_INSTALL) {
#ifdef UIX_TRUSTED_INSTALLER
            if (!trusted_entry_count && !local_release)
#endif
                local_release = find_local_release();
        }
        local_task = local_release || setup_action == SETUP_RECOVER_UIX ||
                     setup_action == SETUP_RECOVER_RETAIL;
#ifdef UIX_TRUSTED_INSTALLER
        if (setup_action == SETUP_RESTORE) {
            char path[sizeof(local_release_root) + sizeof(retail_archive_name)];
            local_task = find_retail_archive(path, sizeof(path)) != 0;
        }
#endif
#else
        local_release = find_local_release();
        local_task = local_release != 0;
#endif
        if (local_task) {
            *task = 0;
            return 0;
        }
    }
    return ((int (STDCALL *)(void*,void*,DWORD,DWORD,void**))0x6156d)
        (entries, context, count, flags, task);
}

/* Satisfy the retail loop's handle check using only a register. Native task
   cleanup still sees the null handle, and patch_poll owns the local worker. */
__attribute__((naked)) void patch_update_task(void)
{
    __asm__ volatile("movl 0x97fe0, %eax\n\t"
                     "cmpl $0, local_task\n\tje 1f\n\tmovl $1, %eax\n"
                     "1:\tcmpl %ebx, %eax\n\tretl");
}
#endif

int STDCALL patch_poll(void* retail_task)
{
    if (!dashboard_update)
        return ((int (STDCALL *)(void*))0x61557)(retail_task);
    if (!worker_started) {
        worker_started = 1;
        HANDLE thread = CreateThread_(0, 0x10000, download_worker, 0, 0, 0);
        if (thread) NtClose_(thread);
        else download_result = 7;
    }
    DWORD result = download_result;
    if ((result == 1 || result == 18 || result == 19 || result == 28 ||
         result == 29 || result == 33) && !verified_frame) {
        verified_frame = 1;
        return 0;
    }
    return result ? (int)0x8015ff01u : 0;
}

__attribute__((used, noinline)) static int STDCALL download_progress(float* out)
{
#ifdef UIX_COMBINED_INSTALLER
    if (setup_check_dialog_active()) {
        DWORD done = __atomic_load_n(&setup_check_done, __ATOMIC_ACQUIRE);
        DWORD total = __atomic_load_n(&setup_check_total, __ATOMIC_ACQUIRE);
        *out = total ? (float)done / (float)total : 0.0f;
        return 0;
    }
#endif
    DWORD size = expected_size, bytes = downloaded;
#ifdef UIX_SIGNED_APPLY
    DWORD work = signed_work_progress, result = download_result;
    float progress;
    DWORD planning = __atomic_load_n(&signed_plan_progress, __ATOMIC_ACQUIRE);
    if (result == 18 || result == 19 || result == 28 || result == 29 || result == 33 ||
        (result == 14 && planning))
        progress = 1.0f;
    else if (work)
        progress = (float)work / 1000.0f;
    else if (size) {
        float start = planning ? SIGNED_PLAN_PROGRESS_END / 1000.0f : 0.0f;
        progress = bytes >= size ? 0.8f : start + (0.8f - start) * (float)bytes / (float)size;
    } else
        progress = (float)planning / 1000.0f;
    if (progress > signed_visible_progress) signed_visible_progress = progress;
    *out = signed_visible_progress;
#else
    *out = (download_result == 1 || download_result == 28 || download_result == 29) ? 1.0f : !size ? 0.0f :
           bytes >= size ? 0.99f : (float)bytes / (float)size;
#endif
    return 0;
}

__attribute__((naked)) void patch_progress(void)
{
    __asm__ volatile("cmpl $0, dashboard_update\n\tjnz download_progress\n\t"
                     "pushl %ebp\n\tmovl %esp, %ebp\n\tpushl %esi\n\tfldz\n\t"
                     "pushl $0x17306\n\tretl");
}

__attribute__((naked)) void patch_ambient(void)
{
    __asm__ volatile("pushfl\n\tcmpl $0, dashboard_update\n\t"
                     "je 1f\n\tmovl $0, 0x98ecc\n\tjmp 2f\n\t"
                     "1: movl %edi, 0x98ecc\n\t2: popfl\n\tretl");
}

__attribute__((used, noinline)) static void read_launch_marker(void)
{
#if defined(UIX_RECOVERY) || defined(UIX_SIGNED_APPLY_DISC)
    dashboard_update = 1;
#else
    const DWORD* page = **(const DWORD***)0x12000;
    dashboard_update = page && page[0xff8/4] == 0x55584955u &&
                       page[0xffc/4] == 1u;
    update_skin_enabled = dashboard_update;
#ifdef UIX_INSTALLER_TEST
    if (!dashboard_update) {
        installer_standalone = !page;
        if (page && (page[0] == 2u || page[0] == 0xffffffffu)) {
            installer_standalone = 1;
            for (DWORD i = 0x400 / 4; i < 0x1000 / 4; ++i)
                if (page[i]) { installer_standalone = 0; break; }
        }
        dashboard_update = installer_standalone;
    }
#endif
#endif
}

#if defined(UIX_RECOVERY) || defined(UIX_SIGNED_APPLY_DISC) || defined(UIX_INSTALLER_TEST)
#if defined(UIX_INSTALLER_TEST) || defined(UIX_RETAIL_RESTORE)
DWORD patch_dashboard_pair_check(void)
{
    // The retail pair check sees the softmod bootstrap at xboxdash.xbe.
    // UIX setup validates the actual dashboard before preparing its plan.
    return dashboard_update ? 0 : ((DWORD (*)(void))0x17379)();
}
#endif

DWORD STDCALL patch_recovery_launch(DWORD* launch_type, DWORD* payload)
{
#ifdef UIX_INSTALLER_TEST
    if (!installer_standalone)
        return ((DWORD (STDCALL *)(DWORD*, DWORD*))0x17345)(launch_type, payload);
#endif
#ifdef UIX_RECOVERY_FTP_PROBE
    ftp_probe_start();
#endif
    // Direct launch otherwise skips the retail confirmation/task UI.
    for (DWORD i = 0; i < 768; ++i) payload[i] = 0;
    *launch_type = 0;
    payload[4] = 0xfffe0000u;
    payload[6] = 0x185ead00u;
    return 0;
}
#endif

DWORD STDCALL patch_return_to_dashboard(const char* file, const char* directory,
                                       DWORD mode, DWORD title, const void* payload)
{
    typedef DWORD (STDCALL *LaunchImage)(const char*, const char*, DWORD, DWORD, const void*);
    LaunchImage launch = (LaunchImage)0x00019e35;
    if (!file && !directory) {
        static const char alternate[] = "\\Device\\Harddisk0\\Partition2\\xb0xdash.xbe";
        HANDLE dashboard;
        if (open_live(&dashboard, alternate, 0) >= 0 && NtClose_(dashboard) == 0)
            return launch("xb0xdash.xbe", "\\Device\\Harddisk0\\Partition2",
                          mode, title, payload);
    }
    return launch(file, directory, mode, title, payload);
}

__attribute__((naked)) void patch_entry(void)
{
    __asm__ volatile("pushfl\n\tpushal\n\tcall read_launch_marker\n\t"
                     "popal\n\tpopfl\n\tpushl $0x18b48\n\tretl");
}

const WORD* STDCALL patch_error_text(DWORD status, BYTE* translate)
{
#ifdef UIX_COMBINED_INSTALLER
    setup_dialog_seen = 1;
#endif
    if (dashboard_update && status == 0x8015ff01u) {
        *translate = 0;
#ifdef UIX_COMBINED_INSTALLER
        const WORD* completion = 0;
        if (download_result == 29 && retail_plan.repair == 1)
            completion = (const WORD*)u"UIX_REPAIR_UNDONE";
        if (download_result == 14 || download_result == 18 || download_result == 33) {
            if (setup_repair_result == 28)
                completion = (const WORD*)u"UIX_REPAIR_DONE";
            else if (setup_repair_result && setup_repair_result != 14)
                completion = (const WORD*)u"UIX_REPAIR_FAILED";
            else if (setup_repair_declined)
                completion = (const WORD*)u"UIX_REPAIR_SKIPPED";
            else if (__atomic_load_n(&setup_check_result, __ATOMIC_ACQUIRE) == INSTALL_CHECK_UNAVAILABLE)
                completion = (const WORD*)u"UIX_CHECK_FAILED";
        }
        if (!completion) switch (download_result) {
        case 18: completion = (const WORD*)u"UIX_UPDATE_DONE"; break;
        case 28: completion = (const WORD*)u"UIX_RESTORE_DONE"; break;
        case 33: completion = (const WORD*)u"UIX_INSTALL_DONE"; break;
        case 34: completion = (const WORD*)u"UIX_RECOVER_BLOCKED"; break;
        }
        if (completion) {
            const WORD* localized = setup_translate(completion);
            if (localized && *localized) return localized;
        }
#endif
        switch (download_result) {
        case 1:
#ifdef UIX_PREPARE
            return (const WORD*)u"TeamUIX backups verified. Dashboard files unchanged.";
#elif defined(UIX_SELECTIVE)
            return (const WORD*)u"TeamUIX changed files staged and verified. Dashboard files unchanged.";
#else
            return (const WORD*)u"TeamUIX install plan ready. Dashboard files unchanged.";
#endif
        case 2: return (const WORD*)u"TeamUIX testing descriptor invalid.";
        case 3: return (const WORD*)u"TeamUIX package connection or transfer failed.";
        case 4: return (const WORD*)u"TeamUIX package response or size invalid.";
        case 5: return (const WORD*)u"TeamUIX staging file exists or could not be written.";
        case 6: return (const WORD*)u"TeamUIX SHA-256 mismatch.";
        case 8: return (const WORD*)u"TeamUIX package directory invalid.";
        case 9: return (const WORD*)u"TeamUIX staging extraction or file verification failed.";
        case 10: return (const WORD*)u"TeamUIX staging folder exists or could not be created.";
        case 11: return (const WORD*)u"TeamUIX install plan incomplete. See uixplan.log.";
        case 12: return (const WORD*)u"TeamUIX install plan needs more disk space.";
        case 13: return (const WORD*)u"TeamUIX release manifest unavailable or invalid.";
        case 14: return (const WORD*)u"The current version of UIX Lite is already installed. No update is required.";
        case 15: return (const WORD*)u"TeamUIX individual file download or verification failed.";
        case 16: return (const WORD*)u"TeamUIX backup preparation failed. Dashboard files unchanged.";
        case 17: return (const WORD*)u"TeamUIX apply blocked: prepared files or live state do not match.";
        case 18: return (const WORD*)u"UIX Lite was successfully updated.";
        case 19: return (const WORD*)u"TeamUIX interrupted apply rolled back.";
        case 20: return (const WORD*)u"TeamUIX apply or recovery incomplete. Keep the backup.";
        case 21: return (const WORD*)u"TeamUIX found no interrupted apply to restore.";
        case 22: return (const WORD*)u"TeamUIX metadata signature rejected. No files staged.";
        case 23: return (const WORD*)u"TeamUIX stable channel is not configured.";
        case 24: return (const WORD*)u"TeamUIX update channel setting is invalid.";
        case 25: return (const WORD*)u"TeamUIX self-replacement committed and verified.";
        case 26: return (const WORD*)u"TeamUIX test checkpoint. Updater replaced. Commit not written.";
        case 27: return (const WORD*)u"TeamUIX interrupted updater replacement rolled back.";
        case 28: return (const WORD*)u"The original Xbox Dashboard (5960) was successfully restored.";
        case 29: return (const WORD*)u"Interrupted retail 5960 restore rolled back.";
        case 30: return (const WORD*)u"Retail 5960 test checkpoint. Updater replaced. Commit not written.";
        case 31: return (const WORD*)u"Signed update test checkpoint. Files replaced. Commit not written.";
        case 32: return (const WORD*)u"UIX Lite setup needs retail dashboard 5960 or an existing UIX Lite dashboard.";
        case 33: return (const WORD*)u"UIX Lite was successfully installed.";
        case 34: return (const WORD*)u"Setup stopped because it couldn't verify the recovery records. Existing backups were left in place.";
        case 35: return (const WORD*)u"UIX Lite installed. Run setup again to finish legacy cleanup.";
        case 36: return (const WORD*)u"Setup could not archive the previous update. Keep the backups.";
        case 37: return (const WORD*)u"The local UIX Lite package could not be verified. Dashboard files were left in place.";
        case 38: return (const WORD*)u"Setup could not finish removing files from a completed update. Run setup again to finish cleanup.";
        default: return (const WORD*)u"TeamUIX download worker could not start.";
        }
    }
    return ((const WORD* (STDCALL *)(DWORD, BYTE*))0x27F49)(status, translate);
}
