#include "dash5960.h"

extern BYTE patch_xip_registry[];

enum { ARCHIVE_COUNT = 64, ARCHIVE_SIZE = 0x150, SETTLED_FRAMES = 3 };
static DWORD frame_number;
static DWORD last_use[ARCHIVE_COUNT];
static BOOL pending[ARCHIVE_COUNT];
static DWORD settled_frames, last_level, pending_count, transition_start;
static BOOL transitioning;
DWORD patch_reclaim_queued, patch_reclaim_released, patch_reclaim_protected;
DWORD patch_reclaim_gained_pages;
DWORD patch_coverage_level_counts[ARCHIVE_COUNT];
DWORD patch_coverage_no_archive;
DWORD patch_coverage_layers[32];
DWORD patch_coverage_layer_count;
DWORD patch_idle_memory_inline, patch_idle_settings_inline;
DWORD patch_idle_released_scenes, patch_idle_released_archives;
DWORD patch_idle_reloaded_scenes;
DWORD patch_idle_reload_attempts, patch_idle_parser_refs;
DWORD patch_idle_script_copies, patch_idle_script_bytes;
DWORD patch_idle_memory_nested_copies;
static BOOL memory_child_script_consumed;
static BOOL idle_script_consumed;
typedef struct {
    const char* script;
    const char* archives[8];
    BYTE* node;
    BOOL reusable, detached;
    WCHAR resolved[260];
} IdleScene;
static IdleScene idle_scenes[] = {
    {"Memory3.xap", {"Memory2", "Memory_Files2"}},
    {"Settings3.xap", {"Settings3", "Settings_List", "Settings_Clock", "Settings_Timezone", "Settings_Parental", "Settings_Language", "Settings_Video"}},
    {"Music2.xap", {"Music2", "Music_Copy3"}},
    {"harddrive.xap", {0}},
    {"config.xap", {"uix_settings"}},
    {"file_manager.xap", {"file_manager"}},
    {"skins.xap", {0}},
    {"rezn8.xap", {"rezn8"}},
    {"AccountSelection.xap", {"AccountSelection"}},
    {"LiveToday.xap", {"LiveToday", "PasscodeVerify"}},
    {"dvd.xap", {"dvd"}},
};
#define IDLE_SCENES (sizeof(idle_scenes) / sizeof(idle_scenes[0]))
DWORD patch_idle_scene_unloads[IDLE_SCENES], patch_idle_scene_reopens[IDLE_SCENES];
DWORD patch_idle_automatic, patch_idle_automatic_sweeps;
DWORD patch_idle_preload_checks, patch_idle_preload_low;
DWORD patch_idle_preload_lowest_pages = 0xffffffffU;
static BOOL swept_main_menu, reloading_visible_inline;
volatile DWORD patch_idle_stage, patch_idle_child_refs, patch_idle_last_inline;

static BOOL ascii_equal(const char* a, const char* b)
{
    if (!a)
        return 0;
    while (*a && *b && ((*a | 32) == (*b | 32)))
    {
        ++a;
        ++b;
    }
    return *a == *b;
}

static BOOL archive_script_filename(const char* filename)
{
    const char* extension = filename;
    for (const char* cursor = filename; *cursor; ++cursor)
        if (*cursor == '.')
            extension = cursor;
    return ascii_equal(extension, ".xap");
}

static BOOL memory_archive_script(void** slot)
{
    DWORD count = *(volatile DWORD*)0x17e734;
    for (DWORD i = 0; i < count && i < ARCHIVE_COUNT; ++i)
    {
        const BYTE* archive = patch_xip_registry + ARCHIVE_SIZE * i;
        DWORD table = *(const DWORD*)(archive + 0x24);
        DWORD slots = *(const WORD*)(archive + 0x10);
        if (!table || (DWORD)slot - table >= slots * sizeof(void*))
            continue;
        const char* name = *(const char* const*)archive;
        return ascii_equal(name, "y:\\Memory2") || ascii_equal(name, "y:\\Memory_Files2");
    }
    return 0;
}

static void __attribute__((used, noinline)) transfer_idle_script(
    void** slot, DWORD length, const char* path, void** result)
{
    const char* filename = path;
    for (const char* cursor = path; *cursor; ++cursor)
        if (*cursor == '/' || *cursor == '\\')
            filename = cursor + 1;
    BOOL* reusable = 0;
    for (DWORD i = 0; i < IDLE_SCENES; ++i)
        if (ascii_equal(filename, idle_scenes[i].script))
            reusable = &idle_scenes[i].reusable;
    BOOL archived_script = archive_script_filename(filename);
    BOOL nested_memory = !reusable && archived_script && memory_archive_script(slot);
    if (archived_script && length)
    {
        BYTE* copy = ((void* (STDCALL *)(DWORD, DWORD))0x6dd0d)(0, length);
        if (copy)
        {
            const BYTE* original = *slot;
            for (DWORD i = 0; i < length; ++i)
                copy[i] = original[i];
            *result = copy;
            if (reusable)
                *reusable = 1;
            if (nested_memory)
                ++patch_idle_memory_nested_copies;
            ++patch_idle_script_copies;
            patch_idle_script_bytes += length;
            return;
        }
    }
    if (reusable)
        *reusable = 0;
    if (nested_memory)
        memory_child_script_consumed = 1;
    if (archived_script)
        idle_script_consumed = 1;
    *slot = 0;
}

void __attribute__((naked)) patch_idle_script_transfer(void)
{
    __asm__ volatile("pushfl; pushal; leal 44(%esp),%ebx; "
                     "pushl 0x13c(%esp); pushl %ebx; pushl %edx; "
                     "leal (%ecx,%eax,4),%ebx; pushl %ebx; call transfer_idle_script; "
                     "addl $16,%esp; popal; popfl; pushl $0x3db7d; retl");
}

static BOOL inline_url(const BYTE* node, const char* name)
{
    const WCHAR* url = *(const WCHAR* const*)(node + 0x44);
    if (!url)
        return 0;
    while (*url && *name && ((*url | 32) == (*name | 32)))
    {
        ++url;
        ++name;
    }
    return *url == *name;
}

static void reclaim_before_inline_load(const BYTE* incoming);

static void __attribute__((used, noinline)) remember_idle_inline(const BYTE* node)
{
    for (DWORD i = 0; i < IDLE_SCENES; ++i)
        if (inline_url(node, idle_scenes[i].script))
        {
            idle_scenes[i].node = (BYTE*)node;
            if (i == 0) patch_idle_memory_inline = (DWORD)node;
            if (i == 1) patch_idle_settings_inline = (DWORD)node;
            break;
        }
    reclaim_before_inline_load(node);
}

void __attribute__((naked)) patch_idle_inline_load(void)
{
    __asm__ volatile("pushfl; pushal; pushl %edi; call remember_idle_inline; "
                     "addl $4,%esp; popal; popfl; subl $0x20c,%esp; "
                     "pushl $0x4e4d6; retl");
}

void __attribute__((naked)) patch_idle_grid_wake(void)
{
    /* Wake both an idle icon worker and one handling a cancelled request. */
    __asm__ volatile("pushl 0x92c(%esi); pushl $1f; pushl $0x6d4f0; retl; "
                     "1: pushl 4(%esp); pushl $2f; pushl $0x6d4f0; retl; "
                     "2: retl $4");
}

static DWORD available_pages(void)
{
    DWORD memory[9] = {sizeof(memory)};
    int result = KIMPORT(int (STDCALL *)(DWORD*), 0x12168)(memory);
    return result >= 0 ? memory[2] : 0;
}

#ifndef UIX_FREE_RAM_PERCENT
#define UIX_FREE_RAM_PERCENT 15
#endif

static BOOL free_ram_is_low(DWORD* free_pages)
{
    DWORD memory[9] = {sizeof(memory)};
    int result = KIMPORT(int (STDCALL *)(DWORD*), 0x12168)(memory);
    if (result < 0 || !memory[1])
        return 0;
    if (free_pages)
        *free_pages = memory[2];
    return memory[2] * 100U < memory[1] * UIX_FREE_RAM_PERCENT;
}

static int archive_index(const BYTE* archive)
{
    DWORD offset = (DWORD)archive - (DWORD)patch_xip_registry;
    if (offset >= ARCHIVE_COUNT * ARCHIVE_SIZE || offset % ARCHIVE_SIZE)
        return -1;
    return offset / ARCHIVE_SIZE;
}

static const BYTE* level_archive(DWORD level)
{
    return level ? *(const BYTE**)(level + 0x60) : 0;
}

static void __attribute__((used, noinline)) queue_reclaim(const BYTE* archive)
{
    int i = archive_index(archive);
    if (i < 0 || archive[0x130])
        return;
    if (!pending[i])
    {
        pending[i] = 1;
        ++pending_count;
    }
    settled_frames = 0;
    ++patch_reclaim_queued;
}

static void __attribute__((used, noinline)) note_archive_use(const BYTE* archive, DWORD resource)
{
    int i = archive_index(archive);
    if (i < 0 || !resource)
        return;
    last_use[i] = frame_number;
    if (pending[i])
    {
        pending[i] = 0;
        --pending_count;
        ++patch_reclaim_protected;
    }
}

static BOOL has_shared_resources(const BYTE* archive)
{
    for (DWORD i = 0; i < 10; ++i)
    {
        const DWORD* const* pair = (const DWORD* const*)(archive + 0x3c + i * 0x18);
        if ((pair[0] && (*pair[0] & 0xffff) != 1) ||
            (pair[1] && (*pair[1] & 0xffff) != 1))
            return 1;
    }
    return 0;
}

static void __attribute__((naked, noinline)) release_archive(const BYTE* archive __attribute__((unused)))
{
    /* The retail release routine takes its archive in EAX. */
    __asm__ volatile("movl 4(%esp),%eax; pushl $0x3e390; retl");
}

static void __attribute__((naked, noinline)) release_inline_children(BYTE* node __attribute__((unused)))
{
    __asm__ volatile("pushl %edi; movl 8(%esp),%edi; pushl $1f; "
                     "pushl $0x4e4d0; retl; 1: popl %edi; retl");
}

static void __attribute__((naked, noinline)) reset_inline_parser(BYTE* parser __attribute__((unused)))
{
    __asm__ volatile("pushl 4(%esp); pushl $1f; pushl $0x33a20; retl; "
                     "1: movl 4(%esp),%eax; pushl $0x33970; retl");
}

static void __attribute__((naked, noinline)) load_resolved_inline(BYTE* node __attribute__((unused)))
{
    __asm__ volatile("pushl %esi; movl 8(%esp),%esi; pushl $1f; "
                     "pushl $0x4e560; retl; 1: popl %esi; retl");
}

static BOOL detach_idle_inline(BYTE* node, const char* path, WCHAR* resolved)
{
    patch_idle_stage = 2;
    if (!node || *(const DWORD*)node != 0x278c0 || !inline_url(node, path) ||
        node[0x18] || node[0x4c] || *(const DWORD*)(node + 0xd0) ||
        *(const DWORD*)(node + 0x1c) != 1)
        return 0;
    patch_idle_last_inline = (DWORD)node;
    const DWORD* child = **(const DWORD* const* const*)(node + 0x24);
    patch_idle_child_refs = child ? child[1] : 0;
    if (patch_idle_child_refs != 1)
        return 0;
    const WCHAR* source = (const WCHAR*)(node + 0xd4);
    DWORD i = 0;
    for (; i < 259 && source[i]; ++i)
        resolved[i] = source[i];
    resolved[i] = 0;
    if (!i)
        return 0;
    WCHAR** url = (WCHAR**)(node + 0x44);
    WCHAR* old = *url;
    *url = 0;
    patch_idle_stage = 3;
    release_inline_children(node);
    patch_idle_stage = 4;
    *url = old;
    patch_idle_parser_refs = *(const DWORD*)(node + 0x64);
    if (patch_idle_parser_refs == 1)
        reset_inline_parser(node + 0x60);
    *(DWORD*)(node + 0x50) = 0;
    node[0x49] = node[0x4c] = node[0x4d] = 0;
    node[0x4b] = 1;
    ++patch_idle_released_scenes;
    return 1;
}

static BOOL reload_idle_inline(BYTE* node, BOOL* detached, const WCHAR* resolved)
{
    if (!*detached || !node || *(const DWORD*)node != 0x278c0 || !node[0x18] ||
        *(const DWORD*)(node + 0x1c))
        return 0;
    ++patch_idle_reload_attempts;
    WCHAR* destination = (WCHAR*)(node + 0xd4);
    DWORD i = 0;
    for (; resolved[i]; ++i)
        destination[i] = resolved[i];
    destination[i] = 0;
    node[0x4b] = 0;
    load_resolved_inline(node);
    if (!*(const DWORD*)(node + 0x1c))
        return 0;
    *detached = 0;
    ++patch_idle_reloaded_scenes;
    return 1;
}

/* Inline's property callback runs before the VM commits the new value. */
BYTE THISCALL patch_idle_inline_property(BYTE* node, const DWORD* property, const BYTE* value)
{
    if (*property != 0x18 || !*value || reloading_visible_inline)
        return 1;
    reclaim_before_inline_load(node);
    for (DWORD i = 0; i < IDLE_SCENES; ++i)
    {
        IdleScene* scene = &idle_scenes[i];
        if (scene->node != node || !scene->detached)
            continue;
        node[0x18] = 1;
        reloading_visible_inline = 1;
        BOOL reloaded = reload_idle_inline(node, &scene->detached, scene->resolved);
        reloading_visible_inline = 0;
        if (reloaded)
        {
            ++patch_idle_scene_reopens[i];
            return 1;
        }
        node[0x18] = 0;
        return 0;
    }
    return 1;
}

static void sweep_idle_scenes(const BYTE* incoming)
{
    patch_idle_stage = 1;
    if (idle_script_consumed)
        return;
    DWORD current = *(volatile DWORD*)0x17c8f0;
    const BYTE* main = level_archive(current);
    if (!main || !ascii_equal(*(const char* const*)main, "y:\\MainMenu5") ||
        current != last_level || *(volatile DWORD*)0x17c8ec ||
        *(volatile BYTE*)0x17c8d8 || settled_frames < SETTLED_FRAMES)
        return;
    DWORD count = *(volatile DWORD*)0x17e734;
    for (DWORD scene_index = 0; scene_index < IDLE_SCENES; ++scene_index)
    {
        IdleScene* scene = &idle_scenes[scene_index];
        if (!free_ram_is_low(0))
            break;
        if (!scene->reusable || !scene->node || scene->node == incoming ||
            (incoming && scene->node[0x18]))
            continue;
        if (scene_index == 0 && memory_child_script_consumed)
            continue;
        if (ascii_equal(scene->script, "dvd.xap"))
            continue;
        BYTE was_visible = scene->node[0x18];
        scene->node[0x18] = 0;
        if (!detach_idle_inline(scene->node, scene->script, scene->resolved))
        {
            scene->node[0x18] = was_visible;
            continue;
        }
        scene->detached = 1;
        ++patch_idle_scene_unloads[scene_index];
        patch_idle_stage = 5;
        /* Pending scene dependencies are unknown until its script loads.
           Keep the XIP registry intact throughout the pre-load sweep. */
        if (incoming)
            continue;
        for (DWORD i = 0; i < count && i < ARCHIVE_COUNT; ++i)
        {
            const BYTE* archive = patch_xip_registry + ARCHIVE_SIZE * i;
            const char* name = *(const char* const*)archive;
            if (!name || !archive[0x28] || archive[0x130] || archive[0x14c] || has_shared_resources(archive))
                continue;
            const char* leaf = name;
            for (const char* cursor = name; *cursor; ++cursor)
                if (*cursor == '/' || *cursor == '\\')
                    leaf = cursor + 1;
            for (DWORD j = 0; j < 8 && scene->archives[j]; ++j)
                if (ascii_equal(leaf, scene->archives[j]))
                {
                    release_archive(archive);
                    ++patch_idle_released_archives;
                    break;
                }
        }
    }
    patch_idle_stage = 6;
}

static void reclaim_before_inline_load(const BYTE* incoming)
{
    static BOOL sweeping;
    if (!patch_idle_automatic || sweeping || reloading_visible_inline)
        return;
    DWORD free_pages = 0xffffffffU;
    ++patch_idle_preload_checks;
    BOOL low = free_ram_is_low(&free_pages);
    if (free_pages < patch_idle_preload_lowest_pages)
        patch_idle_preload_lowest_pages = free_pages;
    if (!low)
        return;
    ++patch_idle_preload_low;
    sweeping = 1;
    sweep_idle_scenes(incoming);
    sweeping = 0;
}

static void __attribute__((used, noinline)) reclaim_after_transition(void)
{
    ++frame_number;
    DWORD current = *(volatile DWORD*)0x17c8f0;
    DWORD outgoing = *(volatile DWORD*)0x17c8ec;
    BOOL busy = outgoing || *(volatile BYTE*)0x17c8d8;
    if (current != last_level)
        swept_main_menu = 0;
    if (busy && !transitioning)
        transition_start = frame_number - 1;
    transitioning = busy;
    if (!current || busy || current != last_level)
    {
        last_level = current;
        settled_frames = 0;
        return;
    }
    if (settled_frames < SETTLED_FRAMES)
    {
        ++settled_frames;
        return;
    }

    const BYTE* active_archive = level_archive(current);
    for (DWORD i = 0; pending_count && i < ARCHIVE_COUNT; ++i)
    {
        if (patch_idle_automatic && !free_ram_is_low(0))
            break;
        if (!pending[i])
            continue;
        pending[i] = 0;
        --pending_count;
        const BYTE* archive = patch_xip_registry + ARCHIVE_SIZE * i;
        /* Keep the current Level archive, retail-pinned archives, recent
           lookups and archives with resources still held by other owners. */
        if (archive == active_archive || archive[0x130] ||
            (last_use[i] && frame_number - last_use[i] <= SETTLED_FRAMES + 1) ||
            (transition_start && last_use[i] >= transition_start) ||
            has_shared_resources(archive))
        {
            ++patch_reclaim_protected;
            continue;
        }
        DWORD before = available_pages();
        release_archive(archive);
        DWORD after = available_pages();
        if (before && after > before)
            patch_reclaim_gained_pages += after - before;
        ++patch_reclaim_released;
    }
    if (patch_idle_automatic && !swept_main_menu && free_ram_is_low(0) &&
        active_archive && ascii_equal(*(const char* const*)active_archive, "y:\\MainMenu5"))
    {
        swept_main_menu = 1;
        ++patch_idle_automatic_sweeps;
        sweep_idle_scenes(0);
    }
}

#define SAVE_CALL(fn) "pushfl; pushal; call " #fn "; popal; popfl; "
#define SAVE_ARCHIVE "pushfl; pushal; pushl %eax; call queue_reclaim; addl $4,%esp; popal; popfl; retl"

static void __attribute__((used, noinline)) record_level_render(DWORD level)
{
    int i = archive_index(level_archive(level));
    if (i >= 0)
        ++patch_coverage_level_counts[i];
    else
        ++patch_coverage_no_archive;
}

static void __attribute__((used, noinline)) record_layer_render(DWORD layer)
{
    for (DWORD i = 0; i < patch_coverage_layer_count; ++i)
        if (patch_coverage_layers[i] == layer)
            return;
    if (patch_coverage_layer_count < sizeof(patch_coverage_layers) / sizeof(*patch_coverage_layers))
        patch_coverage_layers[patch_coverage_layer_count++] = layer;
}

void __attribute__((naked)) patch_coverage_level(void)
{
    __asm__ volatile("pushfl; pushal; pushl %esi; call record_level_render; "
                     "addl $4,%esp; popal; popfl; movl %esi,%ecx; "
                     "pushl $0x5ce6e; pushl $0x4d7e0; retl");
}

void __attribute__((naked)) patch_coverage_layer(void)
{
    __asm__ volatile("pushfl; pushal; pushl %ebp; call record_layer_render; "
                     "addl $4,%esp; popal; popfl; movl 0x54(%ebp),%eax; "
                     "testl %eax,%eax; pushl $0x5a4cf; retl");
}

void __attribute__((naked)) patch_reclaim_deactivate(void)
{
    __asm__ volatile("movl 0x60(%esi),%eax; " SAVE_ARCHIVE);
}

void __attribute__((naked)) patch_reclaim_interrupted(void)
{
    __asm__ volatile(SAVE_ARCHIVE);
}

void __attribute__((naked)) patch_reclaim_lookup(void)
{
    __asm__ volatile("movl 0x24(%edi),%edx; movl (%edx,%ecx,4),%eax; "
                     "pushfl; pushal; pushl %eax; pushl %edi; call note_archive_use; "
                     "addl $8,%esp; popal; popfl; pushl $0x3e37f; retl");
}

void __attribute__((naked)) patch_reclaim_frame(void)
{
    __asm__ volatile(SAVE_CALL(reclaim_after_transition)
                     "pushl $patch_diagnostics_frame; retl");
}
