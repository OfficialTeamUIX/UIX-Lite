/* The patch code: one section added after the last retail section. */
ENTRY(patch_start)
SECTIONS
{
	. = 0x001fe000;
	.text   : { *(EXCLUDE_FILE (*ftp_tune.o *level_reclaim.o *ram_trace.o) .text*) }
	.rodata : { *(EXCLUDE_FILE (*ftp_tune.o *level_reclaim.o *ram_trace.o) .rodata*) }
	.data   : {
		*(EXCLUDE_FILE (*ftp_tune.o *level_reclaim.o *ram_trace.o) .data*)
		*(EXCLUDE_FILE (*ftp_tune.o *level_reclaim.o *ram_trace.o) .bss*)
		*(EXCLUDE_FILE (*ftp_tune.o *level_reclaim.o *ram_trace.o) COMMON)
	}
	/* Keep optional helpers after the established payload so they cannot move
	   the working hook functions and global data. */
	.ftp_tune : {
		*ftp_tune.o(.text*)
		*ftp_tune.o(.rodata*)
		*ftp_tune.o(.data*)
		*ftp_tune.o(.bss*)
		*ftp_tune.o(COMMON)
	}
	/* The standalone and VXP patchers both write these absolute operands. */
	ASSERT(. <= 0x00240000, "payload overlaps fixed XIP registry")
	.xip_registry 0x00240000 : { KEEP(*(.xip_registry)) }
	.level_reclaim : {
		*level_reclaim.o(.text* .rodata* .data* .bss* COMMON)
	}
	.ram_trace : {
		*ram_trace.o(.text* .rodata* .data* .bss* COMMON)
	}
	/DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.llvm_addrsig) }
}
