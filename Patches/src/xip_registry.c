/* Moved 5960 archive registry, constructed by the retail startup routine.
   The patchers redirect every retail reference to the fixed linker address. */
__asm__(
    ".pushsection .xip_registry,\"awx\",@progbits\n"
    ".balign 16\n"
    ".globl patch_xip_registry\n"
    "patch_xip_registry:\n"
    ".zero 64 * 0x150\n"
    ".globl patch_xip_registry_guard\n"
    "patch_xip_registry_guard:\n"
    "cmpl $64, %eax\n"
    "jb 1f\n"
    "pushl $0x3d9c8\n"
    "retl\n"
    "1: imull $0x150, %eax, %eax\n"
    "pushl $0x3d9b1\n"
    "retl\n"
    ".popsection\n");
