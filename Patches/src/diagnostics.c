/* Optional native Diagnostics XAP node for retail 5960. The node uses
   the retail HUD's instance layout and behavior. XAP provides the layout. */
#include "dash5960.h"

enum { HUD_VTABLE_SLOTS = 23, GET_FUNCTION_MAP_SLOT = 5, GET_NODE_CLASS_SLOT = 6 };

static DWORD diagnostics_class[11] __attribute__((used));
static const WCHAR diagnostics_name[] __attribute__((used)) = u"Diagnostics";
static DWORD diagnostics_vtable[HUD_VTABLE_SLOTS];

typedef struct
{
	DWORD length, total_pages, available_pages;
	DWORD committed_bytes, reserved_bytes, cache_pages;
	DWORD pool_pages, stack_pages, image_pages;
} MemoryStatistics;

#define MmQueryStatistics KIMPORT(int (STDCALL *)(MemoryStatistics*), 0x00012168)

static DWORD lowest_free_pages = 0xffffffffU;

static int THISCALL free_memory_mb(void* node)
{
	(void)node;
	MemoryStatistics stats = {sizeof(stats)};
	if (MmQueryStatistics(&stats) < 0)
		return -1;
	if (stats.available_pages < lowest_free_pages)
		lowest_free_pages = stats.available_pages;
	return (int)(stats.available_pages >> 8);
}

static int THISCALL total_memory_mb(void* node)
{
	(void)node;
	MemoryStatistics stats = {sizeof(stats)};
	return MmQueryStatistics(&stats) >= 0 ? (int)(stats.total_pages >> 8) : -1;
}

/* A sample marks entry to the main dashboard draw path. These intervals
   include all work between draws, including update and presentation. */
#define KeQueryPerformanceCounter KIMPORT(unsigned long long (STDCALL *)(void), 0x00012270)
#define KeQueryPerformanceFrequency KIMPORT(unsigned long long (STDCALL *)(void), 0x00012274)

static unsigned long long last_draw, window_start;
static DWORD ticks_per_ms, frame_count;
static DWORD peak_ms, reported_peak_ms, reported_fps;
static DWORD slow_draws, reported_slow_draws;

static void __attribute__((used, noinline)) sample_frame(void)
{
	unsigned long long now = KeQueryPerformanceCounter();
	if (!ticks_per_ms)
	{
		unsigned long long frequency = KeQueryPerformanceFrequency();
		if (frequency < 1000 || frequency > 0xffffffffULL)
			return;
		ticks_per_ms = (DWORD)frequency / 1000;
		last_draw = window_start = now;
		return;
	}

	/* Saturate long intervals before the 32-bit division. */
	unsigned long long delta = now - last_draw;
	DWORD ms = (delta > 0xffffffffULL ? 0xffffffffU : (DWORD)delta) / ticks_per_ms;
	last_draw = now;
	if (delta > (unsigned long long)ticks_per_ms * 33)
		++slow_draws;
	if (ms > peak_ms)
		peak_ms = ms;
	++frame_count;

	delta = now - window_start;
	DWORD window_ms = (delta > 0xffffffffULL ? 0xffffffffU : (DWORD)delta) / ticks_per_ms;
	if (window_ms >= 1000)
	{
		reported_fps = (frame_count * 1000 + window_ms / 2) / window_ms;
		reported_peak_ms = peak_ms;
		window_start = now;
		reported_slow_draws = (slow_draws * 1000 + window_ms / 2) / window_ms;
		frame_count = peak_ms = slow_draws = 0;
	}
}

void __attribute__((naked)) patch_diagnostics_frame(void)
{
	/* Preserve the registers, flags and stack seen by the original draw. */
	__asm__ volatile("pushfl; pushal; call sample_frame; popal; popfl; pushl $0x2d0e0; retl");
}

static int THISCALL frames_per_second(void* node)
{
	(void)node;
	return reported_fps;
}

static int THISCALL peak_frame_ms(void* node)
{
	(void)node;
	return reported_peak_ms;
}

static int THISCALL lowest_sampled_ram_mb(void* node)
{
	(void)node;
	return lowest_free_pages == 0xffffffffU ? -1 : (int)(lowest_free_pages >> 8);
}

static int THISCALL slow_draws_per_second(void* node)
{
	(void)node;
	return reported_slow_draws;
}

static WCHAR last_xap_error[160];
static unsigned error_serial;

static WCHAR* append_error_text(WCHAR* out, const WCHAR* end, const WCHAR* text, unsigned limit)
{
	while (out != end && limit-- && *text)
	{
		WCHAR ch = *text++;
		*out++ = ch < 32 ? ' ' : ch;
	}
	return out;
}

static const WCHAR* error_source(const BYTE* runner)
{
	/* The current self can be a native DEF. Its parent chain leads to
	   the scripted instance owning that code. */
	const BYTE* node = *(const BYTE* const*)(runner + 0x1ac);
	for (unsigned depth = 0; node && depth < 100; ++depth)
	{
		if (*(const DWORD*)(node + 8) == 11) /* objInstance */
		{
			const BYTE* klass = *(const BYTE* const*)(node + 0x44);
			if (klass && *(const DWORD*)(klass + 8) == 6) /* objClass */
			{
				const WCHAR* url = *(const WCHAR* const*)(klass + 0x2c);
				if (url && *url)
					return url;
			}
			break;
		}
		node = *(const BYTE* const*)(node + 0xc);
	}
	return u"Unknown XAP";
}

/* 5960 CRunner::Error has already formatted a terminated message on its
   stack at 0x37667. Copy it before the retail handler marks the runner. */
static void __attribute__((used, noinline)) record_xap_error(const BYTE* runner, const WCHAR* message)
{
	WCHAR* out = last_xap_error;
	const WCHAR* end = last_xap_error + sizeof(last_xap_error) / sizeof(*out) - 1;
	out = append_error_text(out, end, error_source(runner), 72);
	unsigned line = *(const DWORD*)(runner + 0x1b8);
	if (line)
	{
		WCHAR digits[11];
		WCHAR* first = digits + 10;
		*first = 0;
		do
		{
			*--first = '0' + line % 10;
			line /= 10;
		} while (line);
		out = append_error_text(out, end, u":", 1);
		out = append_error_text(out, end, first, 10);
	}
	out = append_error_text(out, end, u" - ", 3);
	out = append_error_text(out, end, message, 159);
	*out = 0;
	++error_serial;
}

void __attribute__((naked)) patch_diagnostics_xap_error(void)
{
	__asm__ volatile(
		"pushfl; pushal; leal 36(%esp), %eax; pushl %eax; pushl %esi;"
		"call record_xap_error; addl $8, %esp; popal; popfl;"
		"movb $1, 0x1b4(%esi); pushl $0x3766e; retl");
}

static int THISCALL xap_error_serial(void* node)
{
	(void)node;
	return error_serial;
}

static void* THISCALL get_xap_error(void* node)
{
	(void)node;
	return make_strobj(last_xap_error);
}

static const ScriptFn diagnostics_functions[] =
{
	{ (DWORD)free_memory_mb, {0, 0, 0}, SIG_INT, 0, u"GetFreeRamMB" },
	{ (DWORD)total_memory_mb, {0, 0, 0}, SIG_INT, 0, u"GetTotalRamMB" },
	{ (DWORD)frames_per_second, {0, 0, 0}, SIG_INT, 0, u"GetFPS" },
	{ (DWORD)peak_frame_ms, {0, 0, 0}, SIG_INT, 0, u"GetPeakFrameTimeMs" },
	{ (DWORD)lowest_sampled_ram_mb, {0, 0, 0}, SIG_INT, 0, u"GetLowestFreeRamMB" },
	{ (DWORD)slow_draws_per_second, {0, 0, 0}, SIG_INT, 0, u"GetSlowDrawsPerSecond" },
	{ (DWORD)xap_error_serial, {0, 0, 0}, SIG_INT, 0, u"GetXapErrorSerial" },
	{ (DWORD)get_xap_error, {0, 0, 0}, SIG_STRING, 0, u"GetLastXapError" },
	{ 0 }
};

static const ScriptFn* THISCALL get_functions(void* node)
{
	(void)node;
	return diagnostics_functions;
}

static DWORD* THISCALL get_class(void* node)
{
	(void)node;
	return diagnostics_class;
}

static void* __attribute__((used)) create_diagnostics(void)
{
	DWORD* node = ((DWORD* (*)(void))0x00052ae0)();
	if (node)
		*node = (DWORD)diagnostics_vtable;
	return node;
}

static void __attribute__((naked, noinline)) register_class(void)
{
	/* Retail CNodeClass constructor. The HUD initializer at 0xcd010
	   passes its descriptor in EAX and instance size in EDX. */
	__asm__ volatile(
		"pushl $0x175190\n\t" /* HUD property map */
		"pushl $0x188148\n\t" /* HUD base class */
		"pushl $create_diagnostics\n\t"
		"pushl $diagnostics_name\n\t"
		"movl $0x44, %edx\n\t"
		"movl $diagnostics_class, %eax\n\t"
		"movl $0x2e900, %ecx\n\t"
		"call *%ecx\n\t"
		"retl");
}

void diagnostics_register(void)
{
	if (diagnostics_class[0])
		return;

	const DWORD* hud_vtable = (const DWORD*)0x00028870;
	for (unsigned i = 0; i < HUD_VTABLE_SLOTS; ++i)
		diagnostics_vtable[i] = hud_vtable[i];
	diagnostics_vtable[GET_FUNCTION_MAP_SLOT] = (DWORD)get_functions;
	diagnostics_vtable[GET_NODE_CLASS_SLOT] = (DWORD)get_class;
	register_class();
}
