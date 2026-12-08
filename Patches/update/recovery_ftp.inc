/* Standalone recovery FTP on the retail updater's network stack. */
#define FtpBind ((int (STDCALL *)(int, const sockaddr_in*, int))0x7b5e8)
#define FtpSend ((int (STDCALL *)(int, WSABUF*, DWORD, DWORD*, DWORD, void*, void*))0x7b636)
#define FtpSocketLock ((BYTE* (STDCALL *)(int))0x87737)
#define FtpConnectedChild ((BYTE* (__attribute__((fastcall)) *)(BYTE*))0x8a9cb)
#define FtpDequeueChild ((void (__attribute__((thiscall)) *)(BYTE*, BYTE*))0x8a384)
#define FtpRaiseIrql ((BYTE (STDCALL *)(void))(*(void**)0x12040))
#define FtpLowerIrql ((void (__attribute__((fastcall)) *)(BYTE))(*(void**)0x1203c))
#define FtpSleep ((void (STDCALL *)(DWORD))0x18ac6)
#define FtpTitleAddress ((DWORD (STDCALL *)(BYTE*))0x7b5a2)
#define FtpTimeFields ((void (STDCALL *)(const unsigned long long*, short*))(*(void**)0x12208))
#define FtpSystemTime ((void (STDCALL *)(unsigned long long*))(*(void**)0x12080))

static volatile int ftp_session_active;

static int ftp_lan_socket(void)
{
    BYTE* network = *(BYTE**)0x99bc0;
    const void* context = network ? *(const void**)(network + 0xaec) : 0;
    if (!context) return INVALID_SOCKET;
    int sock = socket_(2, 1, 0);
    if (sock == INVALID_SOCKET) return sock;
    if (setsockopt_(sock, 0xffff, 0x4001, context, 4) == 0) return sock;
    closesocket_(sock);
    return INVALID_SOCKET;
}

static int ftp_listener(WORD port)
{
    const sockaddr_in local = {2, (WORD)((port << 8) | (port >> 8)), 0, {0}};
    int sock = ftp_lan_socket();
    if (sock == INVALID_SOCKET) return sock;
    if (FtpBind(sock, &local, sizeof(local)) == 0) {
        BYTE* object = FtpSocketLock(sock);
        if (object) {
            int ready = (*(DWORD*)(object + 0xc) & 0x22) == 0x22 && object[0x7c] <= 1;
            if (ready) {
                BYTE irql = FtpRaiseIrql();
                object[0x7e] = 2;
                object[0x7c] = 1;
                FtpLowerIrql(irql);
            }
            *(DWORD*)(object + 8) = 0x2b434f53;
            if (ready) return sock;
        }
    }
    closesocket_(sock);
    return INVALID_SOCKET;
}

static int ftp_control_accept(int sock)
{
    BYTE* object = FtpSocketLock(sock);
    if (!object) return INVALID_SOCKET;
    BYTE* child = 0;
    if (object[0x7c] == 1) {
        BYTE irql = FtpRaiseIrql();
        child = FtpConnectedChild(object);
        if (child) FtpDequeueChild(object, child);
        FtpLowerIrql(irql);
    }
    *(DWORD*)(object + 8) = 0x2b434f53;
    return child ? (int)child : INVALID_SOCKET;
}

static int ftp_probe_allowed(void)
{
    return !worker_started || (download_result && download_result != 18 &&
        download_result != 19 && download_result != 33);
}

static int ftp_wait_read(int socket)
{
    socket_set readable = {1, socket};
    socket_timeout timeout = {1, 0};
    return select_(0, &readable, 0, 0, &timeout);
}

static int ftp_send(int socket, const char* message, DWORD size)
{
    while (size && ftp_probe_allowed()) {
        socket_set writable = {1, socket};
        socket_timeout timeout = {1, 0};
        int ready = select_(0, 0, &writable, 0, &timeout);
        if (ready <= 0) return 0;
        DWORD sent = 0;
        WSABUF data = {size, (char*)message};
        if (FtpSend(socket, &data, 1, &sent, 0, 0, 0) != 0 || !sent || sent > size)
            return 0;
        message += sent;
        size -= sent;
    }
    return size == 0;
}

static int ftp_control_reply(int socket, const char* message)
{
    return ftp_send(socket, message, strlen(message));
}

static int ftp_path(const char* cwd, const char* name, char path[160], char native[200])
{
    DWORD length = 0;
    if (*name != '/') {
        length = strlen(cwd);
        memcpy(path, cwd, length);
        if (*name && length > 1) path[length++] = '/';
    }
    DWORD component = 0;
    while (*name) {
        BYTE c = (BYTE)*name++;
        if (c == '/') {
            if (length && path[length - 1] == '/') continue;
            if (component && path[length - 1] == '.') return 0;
            component = 0;
        } else if (c < 32 || c == 127 || c == '\\' || c == ':' ||
                   c == '"' || c == '*' || c == '?' || c == '<' || c == '>' ||
                   c == '|' || ++component > 42) return 0;
        if (length >= 159) return 0;
        path[length++] = (char)c;
    }
    if (component && path[length - 1] == '.') return 0;
    if (length > 1 && path[length - 1] == '/') --length;
    path[length] = 0;
    if (length == 1) { native[0] = 0; return 1; }
    if (length < 2 || path[0] != '/' || (length > 2 && path[2] != '/')) return 0;
    if (path[1] == 'c' || path[1] == 'e') path[1] -= 'a' - 'A';
    if (path[1] != 'C' && path[1] != 'E') return 0;
    const char* root = partition(path[1] == 'E');
    DWORD prefix = strlen(root);
    memcpy(native, root, prefix);
    if (length == 2) native[prefix] = 0;
    else for (DWORD i = 3; i <= length; ++i)
        native[prefix + i - 3] = path[i] == '/' ? '\\' : path[i];
    return 1;
}

static char* ftp_decimal(char* out, DWORD value)
{
    char reversed[20];
    DWORD used = 0;
    do {
        reversed[used++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (used) *out++ = reversed[--used];
    return out;
}

static int ftp_parse_port(const char* text, sockaddr_in* target)
{
    DWORD bytes[6];
    for (DWORD i = 0; i < 6; ++i) {
        DWORD value = 0, digits = 0;
        while (*text >= '0' && *text <= '9') {
            if (++digits > 3) return 0;
            value = value * 10 + (DWORD)(*text++ - '0');
        }
        if (!digits || value > 255 || (i < 5 ? *text++ != ',' : *text != 0)) return 0;
        bytes[i] = value;
    }
    if (!(bytes[0] == 10 || (bytes[0] == 172 && bytes[1] >= 16 && bytes[1] <= 31) ||
          (bytes[0] == 192 && bytes[1] == 168)) || !(bytes[4] | bytes[5])) return 0;
    target->family = 2;
    target->port = (WORD)(bytes[4] | bytes[5] << 8);
    target->address = bytes[0] | bytes[1] << 8 | bytes[2] << 16 | bytes[3] << 24;
    return 1;
}

static int ftp_active_connect(const sockaddr_in* target)
{
    int data = ftp_lan_socket();
    if (data == INVALID_SOCKET) return data;
    DWORD nonblocking = 1;
    int size = 32 * 1024;
    setsockopt_(data, 0xffff, 0x1002, &size, sizeof(size));
    if (ioctlsocket_(data, 0x8004667eu, &nonblocking) == 0) {
        if (connect_(data, target, sizeof(*target)) == 0) return data;
        if (socket_error() == 10035) {
            for (int tries = 0; tries < 15 && ftp_probe_allowed(); ++tries) {
                socket_set writable = {1, data}, errors = {1, data};
                socket_timeout delay = {1, 0};
                int ready = select_(0, 0, &writable, &errors, &delay);
                if (ready < 0 || errors.count) break;
                if (ready && writable.count) return data;
            }
        }
    }
    closesocket_(data);
    return INVALID_SOCKET;
}

static WORD ftp_passive_port(int* passive)
{
    static WORD next_port = 6000;
    if (*passive != INVALID_SOCKET) closesocket_(*passive);
    for (int attempt = 0; attempt < 8; ++attempt) {
        WORD port = next_port++;
        if (next_port == 6008) next_port = 6000;
        *passive = ftp_listener(port);
        if (*passive != INVALID_SOCKET) return port;
    }
    return 0;
}

static int ftp_passive_reply(int control, int* passive, int extended)
{
    BYTE address[36] = {0};
    if (!extended && (!FtpTitleAddress(address) ||
        !(address[0] | address[1] | address[2] | address[3])))
        return ftp_control_reply(control, "425 Network address unavailable.\r\n");
    WORD port = ftp_passive_port(passive);
    if (!port) return ftp_control_reply(control, "425 Cannot open passive listener.\r\n");
    char message[80];
    const char* prefix = extended ? "229 Entering Extended Passive Mode (|||" :
                                    "227 Entering Passive Mode (";
    DWORD length = strlen(prefix);
    memcpy(message, prefix, length);
    char* out = message + length;
    if (extended) {
        out = ftp_decimal(out, port);
        *out++ = '|';
    } else {
        for (int i = 0; i < 4; ++i) {
            out = ftp_decimal(out, address[i]);
            *out++ = ',';
        }
        out = ftp_decimal(out, port >> 8);
        *out++ = ',';
        out = ftp_decimal(out, port & 255);
    }
    memcpy(out, ").\r\n", sizeof(").\r\n"));
    return ftp_control_reply(control, message);
}

static int ftp_list_row(int data, const char* name, DWORD length, int directory,
                        DWORD size, unsigned long long modified, int names_only)
{
    char line[128], *out = line;
    if (!names_only) {
        const char* mode = directory ? "drwxr-xr-x 1 xbox xbox " : "-rw-r--r-- 1 xbox xbox ";
        while (*mode) *out++ = *mode++;
        out = ftp_decimal(out, size);
        static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
        short time[8];
        FtpTimeFields(&modified, time);
        if (time[0] < 1601 || time[0] > 9999 || time[1] < 1 || time[1] > 12 ||
            time[2] < 1 || time[2] > 31 || time[3] < 0 || time[3] > 23 ||
            time[4] < 0 || time[4] > 59) {
            time[0] = 1601; time[1] = 1; time[2] = 1; time[3] = time[4] = 0;
        }
        unsigned long long now;
        FtpSystemTime(&now);
        *out++ = ' ';
        memcpy(out, months + (time[1] - 1) * 3, 3);
        out += 3;
        *out++ = ' ';
        *out++ = (char)('0' + time[2] / 10);
        *out++ = (char)('0' + time[2] % 10);
        *out++ = ' ';
        if (modified > now || now - modified > 155520000000000ull)
            out = ftp_decimal(out, (DWORD)time[0]);
        else {
            *out++ = (char)('0' + time[3] / 10);
            *out++ = (char)('0' + time[3] % 10);
            *out++ = ':';
            *out++ = (char)('0' + time[4] / 10);
            *out++ = (char)('0' + time[4] % 10);
        }
        *out++ = ' ';
    }
    memcpy(out, name, length);
    out += length;
    *out++ = '\r';
    *out++ = '\n';
    return ftp_send(data, line, (DWORD)(out - line));
}

static int ftp_send_listing(int data, HANDLE directory, int names_only)
{
    if (!directory) {
        unsigned long long listed_at = 0;
        if (!names_only) FtpSystemTime(&listed_at);
        for (int volume = 0; volume < 2; ++volume) {
            HANDLE root;
            if (open_live(&root, partition(volume), 1) < 0) continue;
            NtClose_(root);
            if (!ftp_list_row(data, volume ? "E" : "C", 1, 1, 0, listed_at, names_only))
                return 0;
        }
        return 1;
    }
    int restart = 1;
    while (ftp_probe_allowed()) {
        IO_STATUS_BLOCK io = {0, 0};
        MigrationDirectoryEntry entry;
        DWORD status = (DWORD)NtQueryMigrationDir_(directory, 0, 0, 0, &io,
            &entry, sizeof(entry), 1, 0, restart);
        restart = 0;
        if (status == 0x80000006u || status == 0xc000000fu) return 1;
        if (status || !entry.length || entry.length > 42) return 0;
        for (DWORD i = 0; i < entry.length; ++i)
            if ((BYTE)entry.name[i] < 32) entry.name[i] = '?';
        if (!ftp_list_row(data, entry.name, entry.length, (entry.attributes & 0x10) != 0,
                          (DWORD)entry.times_and_sizes[4], entry.times_and_sizes[2], names_only)) return 0;
    }
    return 0;
}

static int ftp_receive_file(int data, const char* path, char* buffer, DWORD capacity)
{
    char temp[64];
    const char* root = partition(path[sizeof("\\Device\\Harddisk0\\Partition") - 1] == '1');
    DWORD prefix = strlen(root);
    memcpy(temp, root, prefix);
    memcpy(temp + prefix, "uixftp.new", sizeof("uixftp.new"));
    if (same_text(path, temp)) return 0;
    AnsiString name = native_name(temp);
    ObjectAttributes attributes = {0, &name, 0x40};
    IO_STATUS_BLOCK io = {0, 0};
    HANDLE output;
    if (NtCreateFile_(&output, 0x40100080u, &attributes, &io, 0, 0x80, 0, 2, 0x60))
        return 0;
    int completed = 0;
    DWORD idle = 0;
    while (ftp_probe_allowed()) {
        int ready = ftp_wait_read(data);
        if (ready < 0 || (!ready && ++idle >= 15)) break;
        if (!ready) continue;
        idle = 0;
        WSABUF block = {capacity, buffer};
        DWORD received = 0, flags = 0;
        if (WSARecv_(data, &block, 1, &received, &flags, 0, 0) || received > capacity)
            break;
        if (!received) { completed = flush_handle(output); break; }
        if (NtWriteFile_(output, 0, 0, 0, &io, buffer, received, 0) || io.information != received)
            break;
    }
    completed = NtClose_(output) == 0 && completed;
    if (completed && ftp_probe_allowed() &&
        NtOpenFile_(&output, 0x110000, &attributes, &io, 7, 0x4020) == 0) {
        NativeRename rename = {0};
        rename.replace = 1;
        rename.destination = native_name(path);
        int status = NtSetInfo_(output, &io, &rename, sizeof(rename), 10);
        int close_status = NtClose_(output);
        if (!status && !close_status) return 1;
    }
    NtDelete_(&attributes);
    return 0;
}

static const char* ftp_data_command(int control, int* passive, const sockaddr_in* active,
                                    const char* path, char command)
{
    if (*passive == INVALID_SOCKET && !active) return "425 Select a data connection first.\r\n";
    HANDLE file = 0;
    int listing = command == 'L' || command == 'N';
    if ((listing && *path && open_live(&file, path, 1) < 0) ||
        (!listing && (!*path || (command == 'R' && open_live(&file, path, 0) < 0))))
        return "550 Path unavailable.\r\n";
    int data = INVALID_SOCKET;
    if (ftp_control_reply(control, "150 Opening data connection.\r\n")) {
        if (active) data = ftp_active_connect(active);
        else for (int tries = 0; tries < 15 && ftp_probe_allowed(); ++tries) {
            int ready = ftp_wait_read(*passive);
            if (ready < 0) break;
            if (ready > 0) { data = ftp_control_accept(*passive); break; }
        }
    }
    if (*passive != INVALID_SOCKET) {
        closesocket_(*passive);
        *passive = INVALID_SOCKET;
    }
    int ok = 0;
    if (data != INVALID_SOCKET) {
        DWORD enabled = 1;
        int size = 32 * 1024;
        setsockopt_(data, 0xffff, 0x1002, &size, sizeof(size));
        if (ioctlsocket_(data, 0x8004667eu, &enabled) == 0) {
            static char buffer[32768]; /* One connection is served at a time. */
            if (listing) ok = ftp_send_listing(data, file, command == 'N');
            else if (command == 'S') ok = ftp_receive_file(data, path, buffer, sizeof(buffer));
            else while (ftp_probe_allowed()) {
                DWORD read = 0;
                if (!ReadFile_(file, buffer, sizeof(buffer), &read, 0) || read > sizeof(buffer)) break;
                if (!read) { ok = 1; break; }
                if (!ftp_send(data, buffer, read)) break;
            }
        }
        closesocket_(data);
    }
    if (file) ok = NtClose_(file) == 0 && ok;
    return ok ? "226 Transfer complete.\r\n" :
           data == INVALID_SOCKET ? "425 Data connection unavailable.\r\n" : "426 Transfer failed.\r\n";
}

static void ftp_probe_session(int socket, int* passive)
{
    char line[256], cwd[160] = "/";
    DWORD used = 0, idle = 0;
    int valid_user = 0, logged_in = 0, has_active = 0;
    sockaddr_in active = {0};
    if (!ftp_control_reply(socket, "220 UIX recovery FTP ready.\r\n")) return;
    while (ftp_probe_allowed()) {
        int ready = ftp_wait_read(socket);
        if (ready < 0) return;
        if (!ready) {
            if (++idle >= 60) return;
            continue;
        }
        char next;
        WSABUF data = {1, &next};
        DWORD received = 0, flags = 0;
        if (WSARecv_(socket, &data, 1, &received, &flags, 0, 0) != 0 || received != 1)
            return;
        idle = 0;
        if (next == '\r') continue;
        if (next != '\n') {
            if (used == sizeof(line) - 1) return;
            line[used++] = next;
            continue;
        }
        line[used] = 0;
        used = 0;
        const char* reply;
        char* arg = line;
        while (*arg && *arg != ' ') {
            if (*arg >= 'a' && *arg <= 'z') *arg -= 'a' - 'A';
            ++arg;
        }
        if (*arg) *arg++ = 0;
        while (*arg == ' ') ++arg;
        if (same_text(line, "QUIT")) {
            ftp_control_reply(socket, "221 Goodbye.\r\n");
            return;
        }
        if (same_text(line, "USER")) {
            valid_user = same_text(arg, "xbox");
            logged_in = 0;
            reply = "331 Password required.\r\n";
        } else if (same_text(line, "PASS")) {
            logged_in = valid_user && same_text(arg, "xbox");
            reply = logged_in ? "230 Logged in.\r\n" : "530 Login incorrect.\r\n";
        } else if (!logged_in) {
            reply = "530 Login required.\r\n";
        } else if (same_text(line, "SYST")) {
            reply = "215 UNIX Type: L8\r\n";
        } else if (same_text(line, "PWD")) {
            char message[200] = "257 \"";
            DWORD length = strlen(cwd);
            memcpy(message + 5, cwd, length);
            memcpy(message + 5 + length, "\" is current directory.\r\n", sizeof("\" is current directory.\r\n"));
            if (!ftp_control_reply(socket, message)) return;
            continue;
        } else if (same_text(line, "TYPE")) {
            reply = "200 Type set.\r\n";
        } else if (same_text(line, "EPSV") || same_text(line, "PASV")) {
            has_active = 0;
            if (!ftp_passive_reply(socket, passive, line[0] == 'E')) return;
            continue;
        } else if (same_text(line, "PORT")) {
            if (*passive != INVALID_SOCKET) {
                closesocket_(*passive);
                *passive = INVALID_SOCKET;
            }
            has_active = ftp_parse_port(arg, &active);
            reply = has_active ? "200 PORT command successful.\r\n" :
                                 "501 PORT requires a private IPv4 address and a nonzero port.\r\n";
        } else if (same_text(line, "CDUP")) {
            DWORD end = strlen(cwd);
            while (end > 1 && cwd[end - 1] != '/') --end;
            cwd[end > 1 ? end - 1 : 1] = 0;
            reply = "250 Directory changed.\r\n";
        } else if (same_text(line, "CWD") || same_text(line, "LIST") ||
                   same_text(line, "NLST") || same_text(line, "RETR") ||
                   same_text(line, "STOR") || same_text(line, "SIZE")) {
            char virtual_path[160], native[200];
            if (!ftp_path(cwd, arg, virtual_path, native)) reply = "550 Invalid path.\r\n";
            else if (line[0] == 'C') {
                HANDLE directory;
                if (*native && open_live(&directory, native, 1) < 0) reply = "550 Directory unavailable.\r\n";
                else {
                    if (*native) NtClose_(directory);
                    memcpy(cwd, virtual_path, strlen(virtual_path) + 1);
                    reply = "250 Directory changed.\r\n";
                }
            } else if (same_text(line, "SIZE")) {
                HANDLE file;
                if (!*native || open_live(&file, native, 0) < 0) reply = "550 File unavailable.\r\n";
                else {
                    DWORD size = SetFilePointer_(file, 0, 0, 2);
                    NtClose_(file);
                    char message[20] = "213 ";
                    memcpy(ftp_decimal(message + 4, size), "\r\n", 3);
                    if (!ftp_control_reply(socket, message)) return;
                    continue;
                }
            } else {
                reply = ftp_data_command(socket, passive, has_active ? &active : 0, native, line[0]);
                has_active = 0;
            }
        } else if (same_text(line, "NOOP")) {
            reply = "200 OK.\r\n";
        } else {
            reply = "502 Command unavailable in diagnostic.\r\n";
        }
        if (!ftp_control_reply(socket, reply)) return;
    }
}

static DWORD STDCALL ftp_probe_worker(void* unused)
{
    (void)unused;
    int listener = INVALID_SOCKET;
    for (;;) {
        if (!ftp_probe_allowed()) {
            // Retain the bound socket so recovery can serve again immediately.
            // No client is accepted while the transaction owns the filesystem.
            FtpSleep(250);
            continue;
        }
        if (listener == INVALID_SOCKET) listener = ftp_listener(21);
        if (listener == INVALID_SOCKET) {
            FtpSleep(500);
            continue;
        }
        int ready = ftp_wait_read(listener);
        if (ready < 0) {
            closesocket_(listener);
            listener = INVALID_SOCKET;
        } else if (ready > 0) {
            int client = ftp_control_accept(listener);
            if (client != INVALID_SOCKET) {
                int passive = INVALID_SOCKET;
                DWORD enabled = 1;
                ftp_session_active = 1;
                if (ioctlsocket_(client, 0x8004667eu, &enabled) == 0)
                    ftp_probe_session(client, &passive);
                if (passive != INVALID_SOCKET) closesocket_(passive);
                closesocket_(client);
                ftp_session_active = 0;
            }
        }
    }
}

static void ftp_probe_start(void)
{
    static int started;
    if (started) return;
    HANDLE thread = CreateThread_(0, 0x10000, ftp_probe_worker, 0, 0, 0);
    if (thread) {
        started = 1;
        NtClose_(thread);
    }
}
