// fileops.c: file helpers for XAP -- copy/move/delete a file, and read a
// title's XBE for its TitleID (handy for matching icons without a hand-kept
// Icons.ini). Registered on theConfig alongside the other script functions.

#include "dash5960.h"

// Minimal VM object layouts used by the generic script-function adapter.
// CStrObject is 0x20 bytes in retail 5960; its owned WCHAR buffer is at +0x1c.
// XAP booleans are numeric objects, represented as float 0 or 1.
typedef struct ScriptObject
{
	void* vtable;
	int refCount;
	int type;
	void* parent;
	void* members;
} ScriptObject;

typedef struct ScriptStringObject
{
	ScriptObject base;
	int length;
	int capacity;
	WCHAR* text;
} ScriptStringObject;

typedef struct ScriptNumberObject
{
	ScriptObject base;
	float value;
} ScriptNumberObject;

#define SCRIPT_TYPE_NUMBER 2
#define SCRIPT_TYPE_STRING 3
#define SCRIPT_NUMBER_VTABLE ((void*)0x00022c50)

static void* make_bool_object(int value)
{
	ScriptNumberObject* o = (ScriptNumberObject*)op_new(sizeof(ScriptNumberObject));
	if (!o)
		return 0;
	o->base.vtable = SCRIPT_NUMBER_VTABLE;
	o->base.refCount = 1;
	o->base.type = SCRIPT_TYPE_NUMBER;
	o->base.parent = 0;
	o->base.members = 0;
	o->value = value ? 1.0f : 0.0f;
	return o;
}

static int get_two_string_args(void** args, int count, const WCHAR** first, const WCHAR** second)
{
	if (count != 2 || !args || !args[0] || !args[1])
		return 0;
	ScriptStringObject* a = (ScriptStringObject*)args[0];
	ScriptStringObject* b = (ScriptStringObject*)args[1];
	if (a->base.type != SCRIPT_TYPE_STRING || b->base.type != SCRIPT_TYPE_STRING
		|| !a->text || !b->text)
		return 0;
	*first = a->text;
	*second = b->text;
	return 1;
}

// Wide script string -> ASCII path for the file calls.
static void w2a(const WCHAR* w, char* out, int cap)
{
	int i = 0;
	for (; w && w[i] && i < cap - 1; i++)
		out[i] = (char)w[i];
	out[i] = 0;
}

static int is_dot_name(const char* name)
{
	return name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]));
}

static int append_child(char* path, int capacity, const char* name)
{
	int n = 0;
	while (path[n]) n++;
	if (n && path[n - 1] != '\\')
	{
		if (n >= capacity - 1) return 0;
		path[n++] = '\\';
	}
	for (int i = 0; name[i]; i++)
	{
		if (n >= capacity - 1) return 0;
		path[n++] = name[i];
	}
	path[n] = 0;
	return 1;
}

static int make_child_path(const char* root, const char* name, char* out, int capacity)
{
	int i = 0;
	for (; root[i] && i < capacity - 1; i++) out[i] = root[i];
	out[i] = 0;
	return !root[i] && append_child(out, capacity, name);
}

static int same_path_char(int a, int b)
{
	if (a == '/') a = '\\';
	if (b == '/') b = '\\';
	if (a >= 'a' && a <= 'z') a -= 'a' - 'A';
	if (b >= 'a' && b <= 'z') b -= 'a' - 'A';
	return a == b;
}

static int paths_equal(const char* a, const char* b)
{
	int an = 0, bn = 0;
	while (a[an]) an++;
	while (b[bn]) bn++;
	while (an && (a[an - 1] == '\\' || a[an - 1] == '/')) an--;
	while (bn && (b[bn - 1] == '\\' || b[bn - 1] == '/')) bn--;
	if (an != bn) return 0;
	for (int i = 0; i < an; i++)
		if (!same_path_char(a[i], b[i])) return 0;
	return 1;
}

static int path_is_inside(const char* parent, const char* child)
{
	int n = 0;
	while (parent[n]) n++;
	while (n && (parent[n - 1] == '\\' || parent[n - 1] == '/')) n--;
	for (int i = 0; i < n; i++)
		if (!child[i] || !same_path_char(parent[i], child[i])) return 0;
	return child[n] == '\\' || child[n] == '/';
}

static int delete_tree(const char* root)
{
	DWORD attributes = GetFileAttributesA(root);
	if (attributes == INVALID_FILE_ATTRIBUTES) return 0;
	if (!(attributes & FILE_ATTRIBUTE_DIRECTORY))
	{
		SetFileAttributesA(root, FILE_ATTRIBUTE_NORMAL);
		return DeleteFileA(root) ? 1 : 0;
	}
	char pattern[260];
	if (!make_child_path(root, "*", pattern, sizeof(pattern))) return 0;
	WIN32_FIND_DATAA data;
	HANDLE find = FindFirstFileA(pattern, &data);
	if (find != INVALID_HANDLE_VALUE)
	{
		int ok = 1;
		do
		{
			if (is_dot_name(data.cFileName)) continue;
			char child[260];
			if (!make_child_path(root, data.cFileName, child, sizeof(child))
				|| !delete_tree(child)) ok = 0;
		} while (FindNextFileA(find, &data));
		NtClose(find);
		if (!ok) return 0;
	}
	SetFileAttributesA(root, FILE_ATTRIBUTE_NORMAL);
	return RemoveDirectoryA(root) ? 1 : 0;
}

static void ensure_file_cache(void)
{
	static int cacheSet;
	if (!cacheSet)
	{
		XSetFileCacheSize(4 * 1024 * 1024);
		cacheSet = 1;
	}
}

static int copy_one_file(const char* src, const char* dst)
{
	if (paths_equal(src, dst)) return 0;
	ensure_file_cache();
	HANDLE input = CreateFileA(src, GENERIC_READ, FILE_SHARE_READ, 0,
	                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
	if (input == INVALID_HANDLE_VALUE) return 0;
	void* output = crt_fopen(dst, "wb", SH_DENYNO);
	int ok = output != 0;
	char* buffer = ok ? (char*)dash_malloc(32 * 1024) : 0;
	if (!buffer) ok = 0;
	while (ok)
	{
		DWORD got = 0;
		if (!ReadFile(input, buffer, 32 * 1024, &got, 0)) { ok = 0; break; }
		if (!got) break;
		if (crt_fwrite(buffer, 1, got, output) != got) { ok = 0; break; }
	}
	if (buffer) dash_free(buffer);
	if (output && crt_fclose(output) != 0) ok = 0;
	CloseHandle(input);
	if (!ok) DeleteFileA(dst);
	else
	{
		DWORD attributes = GetFileAttributesA(src);
		if (attributes != INVALID_FILE_ATTRIBUTES)
			SetFileAttributesA(dst, attributes & ~FILE_ATTRIBUTE_DIRECTORY);
	}
	return ok;
}

static int copy_tree(const char* src, const char* dst)
{
	DWORD attributes = GetFileAttributesA(src);
	if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)
		|| GetFileAttributesA(dst) != INVALID_FILE_ATTRIBUTES
		|| path_is_inside(src, dst) || !CreateDirectoryA(dst, 0)) return 0;
	char pattern[260];
	if (!make_child_path(src, "*", pattern, sizeof(pattern)))
	{
		RemoveDirectoryA(dst);
		return 0;
	}
	WIN32_FIND_DATAA data;
	HANDLE find = FindFirstFileA(pattern, &data);
	int ok = 1;
	if (find != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (is_dot_name(data.cFileName)) continue;
			char sourceChild[260], destinationChild[260];
			if (!make_child_path(src, data.cFileName, sourceChild, sizeof(sourceChild))
				|| !make_child_path(dst, data.cFileName, destinationChild, sizeof(destinationChild)))
			{
				ok = 0;
				break;
			}
			if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				ok = copy_tree(sourceChild, destinationChild);
			else
				ok = copy_one_file(sourceChild, destinationChild);
		} while (ok && FindNextFileA(find, &data));
		NtClose(find);
	}
	if (!ok)
	{
		delete_tree(dst);
		return 0;
	}
	SetFileAttributesA(dst, attributes);
	return 1;
}

// theConfig.GetXbeTitleID(path): the 8-hex TitleID from a title's default.xbe,
// e.g. "4D530064" (the UDATA folder name), or "" if it can't be read.
void* THISCALL Config_GetXbeTitleID(void* pThis, const WCHAR* wpath)
{
	(void)pThis;
	char path[260];
	w2a(wpath, path, sizeof(path));

	WCHAR out[12];
	out[0] = 0;
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
	if (h != INVALID_HANDLE_VALUE)
	{
		BYTE* hdr = (BYTE*)dash_malloc(0x1000);
		DWORD got = 0;
		// XBE header holds the base and the certificate's virtual address; the
		// cert (in the header) has the TitleID at +0x08.
		if (hdr && ReadFile(h, hdr, 0x1000, &got, 0) && got > 0x11c && hdr[0] == 'X' && hdr[1] == 'B' && hdr[2] == 'E' && hdr[3] == 'H')
		{
			DWORD base = *(DWORD*)(hdr + 0x104);
			DWORD certVA = *(DWORD*)(hdr + 0x118);
			if (certVA >= base)
			{
				DWORD certOff = certVA - base;
				if (certOff <= got && got - certOff >= 0x0c)
				{
					DWORD tid = *(DWORD*)(hdr + certOff + 8);
					const WCHAR* d = u"0123456789ABCDEF";
					for (int i = 0; i < 8; i++)
						out[i] = d[(tid >> ((7 - i) * 4)) & 0xf];
					out[8] = 0;
				}
			}
		}
		if (hdr) dash_free(hdr);
		CloseHandle(h);
	}
	return make_strobj(out);
}

// theConfig.GetXbeTitleName(path): the title name stored in the XBE certificate,
// or "" if the file or certificate cannot be read. The field is 40 WCHARs.
void* THISCALL Config_GetXbeTitleName(void* pThis, const WCHAR* wpath)
{
	(void)pThis;
	char path[260];
	w2a(wpath, path, sizeof(path));

	WCHAR out[41];
	out[0] = 0;
	HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
	if (h != INVALID_HANDLE_VALUE)
	{
		BYTE* hdr = (BYTE*)dash_malloc(0x1000);
		DWORD got = 0;
		if (hdr && ReadFile(h, hdr, 0x1000, &got, 0) && got > 0x11c && hdr[0] == 'X' && hdr[1] == 'B' && hdr[2] == 'E' && hdr[3] == 'H')
		{
			DWORD base = *(DWORD*)(hdr + 0x104);
			DWORD certVA = *(DWORD*)(hdr + 0x118);
			if (certVA >= base)
			{
				DWORD certOff = certVA - base;
				if (certOff <= got && got - certOff >= 0x0c + 40 * sizeof(WCHAR))
				{
					const WCHAR* title = (const WCHAR*)(hdr + certOff + 0x0c);
					int i = 0;
					for (; i < 40 && title[i]; i++)
						out[i] = title[i];
					out[i] = 0;
				}
			}
		}
		if (hdr) dash_free(hdr);
		CloseHandle(h);
	}
	return make_strobj(out);
}

// theConfig.DeleteFile(path): 1 on success, 0 on failure.
int THISCALL Config_DeleteFile(void* pThis, const WCHAR* wpath)
{
	(void)pThis;
	char path[260];
	w2a(wpath, path, sizeof(path));
	return DeleteFileA(path) ? 1 : 0;
}

// Directory helpers use the dashboard's Win32-compatible file API. CreateDir
// creates one directory (not missing parents); DeleteDir recursively removes a
// directory tree. Both are exposed to XAP as boolean/int results.
int THISCALL Config_CreateDir(void* pThis, const WCHAR* wpath)
{
	(void)pThis;
	char path[260];
	w2a(wpath, path, sizeof(path));
	return CreateDirectoryA(path, 0) ? 1 : 0;
}

int THISCALL Config_DeleteDir(void* pThis, const WCHAR* wpath)
{
	(void)pThis;
	char path[260];
	w2a(wpath, path, sizeof(path));
	DWORD attributes = GetFileAttributesA(path);
	if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))
		return 0;
	return delete_tree(path);
}

static int section_name_is(const BYTE* header, DWORD headerSize, DWORD base,
	                       DWORD nameVA, const char* wanted)
{
	if (nameVA < base)
		return 0;
	DWORD off = nameVA - base;
	if (off >= headerSize || headerSize - off <= 9)
		return 0;
	for (DWORD i = 0; wanted[i]; i++)
		if (header[off + i] != (BYTE)wanted[i])
			return 0;
	return header[off + 9] == 0;
}

// Generic XAP adapter for bool ExportXbeTitleImage(string source, string destination).
// It exports the raw bytes belonging to the optional $$XTIMAGE XBE section.
void* THISCALL Config_ExportXbeTitleImage(void* pThis, void** args, int count)
{
	(void)pThis;
	int ok = 0, outputStarted = 0;
	const WCHAR *wsource, *wdestination;
	if (!get_two_string_args(args, count, &wsource, &wdestination))
		return make_bool_object(0);

	char source[260], destination[260];
	w2a(wsource, source, sizeof(source));
	w2a(wdestination, destination, sizeof(destination));
	HANDLE h = CreateFileA(source, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING,
	                     FILE_ATTRIBUTE_NORMAL, 0);
	if (h == INVALID_HANDLE_VALUE)
		return make_bool_object(0);

	DWORD fileSize = GetFileSize(h, 0);
	DWORD headerCap = fileSize < 0x10000 ? fileSize : 0x10000;
	BYTE* header = headerCap >= 0x124 ? (BYTE*)dash_malloc(headerCap) : 0;
	DWORD got = 0, rawOffset = 0, rawSize = 0;
	if (header && fileSize != 0xffffffff && ReadFile(h, header, headerCap, &got, 0)
		&& got >= 0x124 && header[0] == 'X' && header[1] == 'B'
		&& header[2] == 'E' && header[3] == 'H')
	{
		DWORD base = *(DWORD*)(header + 0x104);
		DWORD sectionCount = *(DWORD*)(header + 0x11c);
		DWORD sectionVA = *(DWORD*)(header + 0x120);
		if (sectionCount <= 64 && sectionVA >= base)
		{
			DWORD sectionOff = sectionVA - base;
			for (DWORD i = 0; i < sectionCount; i++)
			{
				DWORD off = sectionOff + i * 0x38;
				if (off > got || got - off < 0x18)
					break;
				DWORD nameVA = *(DWORD*)(header + off + 0x14);
				if (!section_name_is(header, got, base, nameVA, "$$XTIMAGE"))
					continue;
				rawOffset = *(DWORD*)(header + off + 0x0c);
				rawSize = *(DWORD*)(header + off + 0x10);
				if (rawOffset > fileSize || rawSize > fileSize - rawOffset)
					rawSize = 0;
				break;
			}
		}
	}
	if (header)
		dash_free(header);

	if (rawSize && SetFilePointer(h, (int)rawOffset, 0, 0) != 0xffffffff)
	{
		void* out = crt_fopen(destination, "wb", SH_DENYNO);
		if (out)
		{
			outputStarted = 1;
			BYTE* buf = (BYTE*)dash_malloc(32 * 1024);
			DWORD remaining = rawSize;
			ok = buf != 0;
			while (ok && remaining)
			{
				DWORD want = remaining < 32 * 1024 ? remaining : 32 * 1024;
				DWORD read = 0;
				if (!ReadFile(h, buf, want, &read, 0) || read != want
					|| crt_fwrite(buf, 1, read, out) != read)
					ok = 0;
				else
					remaining -= read;
			}
			if (buf)
				dash_free(buf);
			crt_fclose(out);
		}
	}
	CloseHandle(h);
	if (!ok && outputStarted)
		DeleteFileA(destination);
	return make_bool_object(ok);
}

// Move uses the native metadata rename when possible. Across partitions it
// copies the file or complete directory tree, then deletes the source only
// after a successful copy. Generic adapters return XAP numeric booleans.
void* THISCALL Config_Move(void* pThis, void** args, int count)
{
	(void)pThis;
	const WCHAR *wsrc, *wdst;
	if (!get_two_string_args(args, count, &wsrc, &wdst))
		return make_bool_object(0);
	char src[260], dst[260];
	w2a(wsrc, src, sizeof(src));
	w2a(wdst, dst, sizeof(dst));
	if (paths_equal(src, dst)) return make_bool_object(1);
	if (MoveFileExA(src, dst, MOVEFILE_REPLACE_EXISTING))
		return make_bool_object(1);
	DWORD attributes = GetFileAttributesA(src);
	if (attributes == INVALID_FILE_ATTRIBUTES)
		return make_bool_object(0);
	if (attributes & FILE_ATTRIBUTE_DIRECTORY)
	{
		if (!copy_tree(src, dst)) return make_bool_object(0);
		return make_bool_object(delete_tree(src));
	}
	if (!copy_one_file(src, dst)) return make_bool_object(0);
	SetFileAttributesA(src, FILE_ATTRIBUTE_NORMAL);
	return make_bool_object(DeleteFileA(src) ? 1 : 0);
}

// theConfig.Copy(src, dst): copy a file or a complete directory tree. Files
// use ReadFile plus CRT stdio because this XBE has no plain WriteFile.
void* THISCALL Config_Copy(void* pThis, void** args, int count)
{
	(void)pThis;
	const WCHAR *wsrc, *wdst;
	if (!get_two_string_args(args, count, &wsrc, &wdst))
		return make_bool_object(0);
	char src[260], dst[260];
	w2a(wsrc, src, sizeof(src));
	w2a(wdst, dst, sizeof(dst));

	DWORD attributes = GetFileAttributesA(src);
	if (attributes == INVALID_FILE_ATTRIBUTES)
		return make_bool_object(0);
	if (attributes & FILE_ATTRIBUTE_DIRECTORY)
		return make_bool_object(copy_tree(src, dst));
	return make_bool_object(copy_one_file(src, dst));
}

// theConfig.CreateTitleMeta(path, titleName): create/replace a small text
// metadata file containing "TitleName=<titleName>\r\n".
void* THISCALL Config_CreateTitleMeta(void* pThis, void** args, int count)
{
	(void)pThis;
	const WCHAR *wpath, *wtitle;
	if (!get_two_string_args(args, count, &wpath, &wtitle))
		return make_bool_object(0);

	char path[260];
	char title[260];
	w2a(wpath, path, sizeof(path));
	w2a(wtitle, title, sizeof(title));
	void* file = crt_fopen(path, "wb", SH_DENYNO);
	if (!file)
		return make_bool_object(0);

	static const char key[] = "TitleName=";
	static const char newline[] = "\r\n";
	DWORD titleLength = 0;
	while (title[titleLength])
		titleLength++;
	int ok = crt_fwrite(key, 1, sizeof(key) - 1, file) == sizeof(key) - 1;
	if (ok && crt_fwrite(title, 1, titleLength, file) != titleLength)
		ok = 0;
	if (ok && crt_fwrite(newline, 1, sizeof(newline) - 1, file) != sizeof(newline) - 1)
		ok = 0;
	if (crt_fclose(file) != 0)
		ok = 0;
	if (!ok)
		DeleteFileA(path);
	return make_bool_object(ok);
}
