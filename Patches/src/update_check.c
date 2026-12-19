// Read-only, asynchronous availability check for TeamUIX signed releases.
#include "net.h"
#include "rsa_verify.h"
#include "sha256.h"
#include "update_test_key.h"
#include "update_channel.h"
#include "uixlite.h"

enum {
	UPDATE_RUNNING = 1, UPDATE_THREAD_ERROR = -1, UPDATE_NETWORK_ERROR = -2,
	UPDATE_CHANNEL_ERROR = -3, UPDATE_SIGNATURE_ERROR = -4, UPDATE_FORMAT_ERROR = -5,
	UPDATE_SETTING_ERROR = -7
};

static int s_updateStatus;
static char s_channel[4096];
static char s_response[5120];
static unsigned char s_signature[256];

static int field(const char* text, unsigned length, const char* key, char* value,
                 unsigned capacity, int ignoreCase)
{
	int found = 0;
	for (unsigned line = 0; line < length; )
	{
		unsigned end = line;
		while (end < length && text[end] != '\r' && text[end] != '\n') end++;
		unsigned i = line;
		const char* k = key;
		while (*k && i < end)
		{
			int a = text[i], b = *k;
			if (ignoreCase && a >= 'A' && a <= 'Z') a += 'a' - 'A';
			if (a != b) break;
			k++;
			i++;
		}
		if (!*k)
		{
			while (i < end && (text[i] == ' ' || text[i] == '\t')) i++;
			if (found || end - i >= capacity) return 0;
			unsigned n = 0;
			while (i < end) value[n++] = text[i++];
			value[n] = 0;
			found = 1;
		}
		line = end;
		while (line < length && (text[line] == '\r' || text[line] == '\n')) line++;
	}
	return found;
}

static int decimal(const char* s, unsigned digits)
{
	int value = 0;
	for (unsigned i = 0; i < digits; i++)
	{
		if (*s < '0' || *s > '9') return -1;
		value = value * 10 + *s++ - '0';
	}
	return *s ? -1 : value;
}

static int is_value(const char* data, unsigned size, const char* key, const char* expected)
{
	char value[32];
	if (!field(data, size, key, value, sizeof(value), 0)) return 0;
	const char* p = value;
	while (*p && *p == *expected) { p++; expected++; }
	return *p == *expected;
}

static int wait_socket(SOCKET s, int writing)
{
	fd_set ready, error;
	ready.fd_count = error.fd_count = 1;
	ready.fd_array[0] = error.fd_array[0] = s;
	timeval timeout = {8, 0};
	return select(0, writing ? 0 : &ready, writing ? &ready : 0, &error, &timeout) > 0 &&
	       ready.fd_count && !error.fd_count;
}

static int fetch(const char* request, char* body, unsigned capacity)
{
	SOCKET s = socket(2, 1, 0);
	if (s == INVALID_SOCKET) return 0;
	const sockaddr_in server = {2, 0x5000, 0x9a03e8ac, {0}};
	DWORD enabled = 1;
	int result = 0;
	if (net_allow_insecure(s) != 0 || ioctlsocket(s, 0x8004667e, &enabled) != 0 ||
	    (connect(s, &server, sizeof(server)) != 0 && !wait_socket(s, 1)))
		goto done;
	DWORD requestSize = 0;
	while (request[requestSize]) requestSize++;
	for (DWORD sent = 0; sent < requestSize; )
	{
		DWORD n = 0;
		WSABUF buffer = {requestSize - sent, (char*)request + sent};
		if (!wait_socket(s, 1) || WSASend(s, &buffer, 1, &n, 0, 0, 0) != 0 || !n)
			goto done;
		sent += n;
	}
	unsigned used = 0, header = 0, length = 0;
	while (used < sizeof(s_response))
	{
		DWORD n = 0, flags = 0;
		WSABUF buffer = {sizeof(s_response) - used, s_response + used};
		if (!wait_socket(s, 0) || WSARecv(s, &buffer, 1, &n, &flags, 0, 0) != 0 || !n)
			goto done;
		unsigned old = used;
		used += n;
		if (!header)
		{
			for (unsigned i = old < 3 ? 0 : old - 3; i + 3 < used; i++)
				if (s_response[i] == '\r' && s_response[i+1] == '\n' &&
				    s_response[i+2] == '\r' && s_response[i+3] == '\n')
				{
					header = i + 4;
					break;
				}
			if (!header) continue;
			char size[5];
			if (header < 16 || s_response[9] != '2' || s_response[10] != '0' ||
			    s_response[11] != '0' || s_response[12] != ' ' ||
			    !field(s_response, header, "content-length:", size, sizeof(size), 1))
				goto done;
			unsigned digits = 0;
			while (size[digits]) digits++;
			length = (unsigned)decimal(size, digits);
			if (!length || length > capacity) goto done;
		}
		if (used - header >= length)
		{
			if (used - header != length) goto done;
			for (unsigned i = 0; i < length; i++) body[i] = s_response[header+i];
			result = (int)length;
			break;
		}
	}
done:
	closesocket(s);
	return result;
}

#define CHANNEL_REQUEST(channel, ext) "GET /uix-lite/channels/" channel "." ext \
	" HTTP/1.0\r\nHost: teamuix.net\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n"

static int check_channel(void)
{
	DWORD configSize = 0;
	char* config = skin_read_file(CONFIG_INI, &configSize);
	int channel = 0;
	char name[UPDATE_CHANNEL_MAX + 1] = "stable";
	if (config)
	{
		channel = configSize <= UPDATE_CONFIG_LIMIT ? update_channel_setting(config, name) : -1;
		dash_free(config);
	}
	if (channel < 0) return UPDATE_SETTING_ERROR;

	for (int i = 0; !net_ready() || !net_address(); i++)
	{
		if (i == 600) return UPDATE_NETWORK_ERROR;
		SleepEx(100, 0);
	}
	char descriptor[sizeof(CHANNEL_REQUEST("", "ini")) + UPDATE_CHANNEL_MAX];
    char signature[sizeof(CHANNEL_REQUEST("", "sig")) + UPDATE_CHANNEL_MAX];
    const char* tail = " HTTP/1.0\r\nHost: teamuix.net\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n";
    update_channel_join(descriptor, "GET /uix-lite/channels/", name, ".ini");
    char* end = descriptor;
    while (*end) ++end;
    update_channel_join(end, "", "", tail);
    update_channel_join(signature, "GET /uix-lite/channels/", name, ".sig");
    end = signature;
    while (*end) ++end;
    update_channel_join(end, "", "", tail);
	int size = fetch(descriptor, s_channel, sizeof(s_channel));
	if (!size) size = fetch(descriptor, s_channel, sizeof(s_channel));
	if (!size) return UPDATE_CHANNEL_ERROR;
	if (fetch(signature, (char*)s_signature, sizeof(s_signature)) != sizeof(s_signature))
		return UPDATE_SIGNATURE_ERROR;
	Sha256 hash;
	unsigned char digest[32];
	sha256_init(&hash);
	sha256_update(&hash, (const unsigned char*)s_channel, size);
	sha256_final(&hash, digest);
	if (!rsa2048_sha256_verify(signed_modulus, s_signature, digest)) return UPDATE_SIGNATURE_ERROR;

	char date[7];
	if (!is_value(s_channel, size, "Channel=", name) ||
	    !is_value(s_channel, size, "FormatVersion=", "1") ||
	    !is_value(s_channel, size, "MinimumUpdaterVersion=", "1") ||
	    !is_value(s_channel, size, "SignatureMode=", "RSASHA256") ||
	    !is_value(s_channel, size, "TestOnly=", channel ? "true" : "false") ||
	    !field(s_channel, size, "BuildDate=", date, sizeof(date), 0))
		return UPDATE_FORMAT_ERROR;
	int build = decimal(date, 6);
	int month = (build / 100) % 100, day = build % 100;
	return build > 1 && month >= 1 && month <= 12 && day >= 1 && day <= 31
	       ? build : UPDATE_FORMAT_ERROR;
}

static DWORD STDCALL update_worker(void* parameter)
{
	(void)parameter;
	__atomic_store_n(&s_updateStatus, check_channel(), __ATOMIC_RELEASE);
	return 0;
}

int THISCALL Config_CheckForUpdateAsync(void* self)
{
	(void)self;
	int prior = __atomic_exchange_n(&s_updateStatus, UPDATE_RUNNING, __ATOMIC_ACQ_REL);
	if (prior == UPDATE_RUNNING) return 0;
	HANDLE thread = CreateThread(0, 0, (void*)update_worker, 0, 0, 0);
	if (!thread)
	{
		__atomic_store_n(&s_updateStatus, UPDATE_THREAD_ERROR, __ATOMIC_RELEASE);
		return 0;
	}
	CloseHandle(thread);
	return 1;
}

int THISCALL Config_GetUpdateCheckStatus(void* self)
{
	(void)self;
	return __atomic_load_n(&s_updateStatus, __ATOMIC_ACQUIRE);
}

/* The retail launch helper receives the type-2 payload as its second argument.
 * Preserve the call frame and place the updater marker in its reserved tail. */
__attribute__((naked)) void patch_launch_update_marker(void)
{
	__asm__ volatile(
		"pushl %eax\n\t"
		"movl 12(%esp), %eax\n\t"
		"movl $0x55584955, 0xbf8(%eax)\n\t"
		"movl $1, 0xbfc(%eax)\n\t"
		"popl %eax\n\t"
		"pushl $0x00116ddd\n\t"
		"retl");
}
