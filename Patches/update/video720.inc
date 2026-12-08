/* Retail update.xbe calls D3D CreateDevice once at 0x17831.
   Present parameters are the fifth stack argument. */
__attribute__((used, noinline)) static void configure_720p(DWORD* pp)
{
    // AvPack exported as data (kernel ordinal 356).
    if (**(const DWORD**)0x12220 != 1) return;
    typedef int (STDCALL *QuerySetting)(DWORD, DWORD*, void*, DWORD, DWORD*);
    QuerySetting query = *(QuerySetting*)0x12038; // ExQueryNonVolatileSetting
    DWORD type, size, flags, region;
    if (query(8, &type, &flags, sizeof(flags), &size) < 0 || size != sizeof(flags) ||
        (flags & 0x30000u) != 0x30000u ||
        query(0x103, &type, &region, sizeof(region), &size) < 0 || size != sizeof(region))
        return;
    DWORD standard = (region >> 8) & 0xffu;
    if (standard != 1 && standard != 2) return; // NTSC-M and NTSC-J

    pp[0] = 1280;
    pp[1] = 720;
    pp[0x10 / 4] = 0;
    // This older runtime's 720p mode table requires both widescreen and progressive.
    pp[0x28 / 4] = (pp[0x28 / 4] & ~0x20u) | 0x50u;
    pp[0x2c / 4] = 0;
    pp[0x30 / 4] = 0x80000000u;
}

__attribute__((naked)) void patch_video_device(void)
{
    __asm__ volatile("pushal\n\t"
                     "pushl 52(%esp)\n\t"
                     "call configure_720p\n\t"
                     "addl $4, %esp\n\t"
                     "popal\n\t"
                     "pushl $0x3c8c0\n\t"
                     "retl");
}
