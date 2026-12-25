#include "dash5960.h"

typedef struct
{
    DWORD kind, caller, size, status, level, previous, registry;
    DWORD stats[9];
} RamSample;

RamSample patch_ram_samples[256];
DWORD patch_ram_sequence;
DWORD patch_ram_calls[6];
DWORD patch_ram_physical[256][3];
static struct { void* address; DWORD pages; } physical[768];
static DWORD physical_pages, physical_count, physical_overflow, physical_lock;

static void physical_update(void* address, DWORD size)
{
    if (!address)
        return;
    if (__atomic_exchange_n(&physical_lock, 1, __ATOMIC_ACQUIRE))
    {
        __atomic_fetch_add(&physical_overflow, 1, __ATOMIC_RELAXED);
        return;
    }
    DWORD empty = 768;
    for (DWORD i = 0; i < 768; ++i)
    {
        if (physical[i].address == address)
        {
            physical_pages -= physical[i].pages;
            physical[i].address = 0;
            --physical_count;
            break;
        }
        if (!physical[i].address && empty == 768)
            empty = i;
    }
    if (size && empty < 768)
    {
        physical[empty].address = address;
        physical[empty].pages = (size + 4095) >> 12;
        physical_pages += physical[empty].pages;
        ++physical_count;
    }
    else if (size)
        ++physical_overflow;
    __atomic_store_n(&physical_lock, 0, __ATOMIC_RELEASE);
}

static void __attribute__((noinline, used)) sample(DWORD kind, DWORD caller, DWORD size, DWORD status)
{
    DWORD i = __atomic_fetch_add(&patch_ram_sequence, 1, __ATOMIC_RELAXED);
    RamSample* item = &patch_ram_samples[i & 255];
    item->kind = kind;
    item->caller = caller;
    item->size = size;
    item->status = status;
    item->level = *(volatile DWORD*)0x17c8f0;
    item->previous = *(volatile DWORD*)0x17c8ec;
    item->registry = *(volatile DWORD*)0x17e734;
    item->stats[0] = sizeof(item->stats);
    KIMPORT(int (STDCALL *)(DWORD*), 0x12168)(item->stats);
    patch_ram_physical[i & 255][0] = physical_pages;
    patch_ram_physical[i & 255][1] = physical_count;
    patch_ram_physical[i & 255][2] = physical_overflow;
}

#define CALLER ((DWORD)__builtin_return_address(0))

int STDCALL patch_ram_virtual(void** address, DWORD zero_bits, DWORD* size, DWORD flags, DWORD protection)
{
    DWORD requested = *size;
    ++patch_ram_calls[0];
    int result = NtAllocateVirtualMemory(address, zero_bits, size, flags, protection);
    if (result < 0)
        sample(2, CALLER, requested, result);
    return result;
}

void* STDCALL patch_ram_contiguous(DWORD size)
{
    ++patch_ram_calls[1];
    void* result = KIMPORT(void* (STDCALL *)(DWORD), 0x120e0)(size);
    if (!result)
        sample(3, CALLER, size, 0);
    else
        physical_update(result, size);
    return result;
}

void* STDCALL patch_ram_contiguous_ex(DWORD size, DWORD low, DWORD high, DWORD alignment, DWORD protection)
{
    ++patch_ram_calls[2];
    void* result = KIMPORT(void* (STDCALL *)(DWORD, DWORD, DWORD, DWORD, DWORD), 0x1218c)(size, low, high, alignment, protection);
    if (!result)
        sample(4, CALLER, size, alignment);
    else
        physical_update(result, size);
    return result;
}

void STDCALL patch_ram_contiguous_free(void* address)
{
    physical_update(address, 0);
    KIMPORT(void (STDCALL *)(void*), 0x12004)(address);
}

void* STDCALL patch_ram_system(DWORD size, DWORD protection)
{
    ++patch_ram_calls[3];
    void* result = KIMPORT(void* (STDCALL *)(DWORD, DWORD), 0x12088)(size, protection);
    if (!result)
        sample(5, CALLER, size, protection);
    return result;
}

void* STDCALL patch_ram_pool(DWORD size, DWORD tag)
{
    ++patch_ram_calls[4];
    void* result = KIMPORT(void* (STDCALL *)(DWORD, DWORD), 0x121b8)(size, tag);
    if (!result)
        sample(6, CALLER, size, tag);
    return result;
}

void __attribute__((naked)) patch_ram_oom(void)
{
    __asm__ volatile(
        "pushfl; pushal; incl patch_ram_calls+20; pushl 0x17c028; "
        "pushl 44(%esp); pushl 44(%esp); pushl $7; call sample; "
        "addl $16,%esp; popal; popfl; movl 0x17c028,%eax; "
        "pushl $0x3d135; retl");
}
