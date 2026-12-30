OUTPUT_ARCH(mips)
ENTRY(qm_menu_hook)
/* `initializing` of the private lobby controller (work/lobby-system/native); checked by the build. */
lobby_busy = 0x08C7C648;
lobby_code = 0x08C70044;
SECTIONS {
    . = 0x08C69000;
    .mail : { *(.mail) }
    . = ALIGN(16);
    .text : { *(.text .text.*) }
    qm_code_end = .;
    . = ALIGN(16);
    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(16);
    .data : { *(.data .data.* .sdata .sdata.*) }
    .bss : { *(.bss .bss.* .sbss .sbss.* COMMON) }
    ASSERT(. <= 0x08C70000, "Quick Match code is too large")
    /DISCARD/ : { *(.pdr .comment .note.* .MIPS.abiflags .reginfo) }
}
