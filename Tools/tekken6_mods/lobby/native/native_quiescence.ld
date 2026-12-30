OUTPUT_ARCH(mips)
ENTRY(t6_native_handover_empty)
SECTIONS {
    . = 0x08C78000;
    .text : { *(.text .text.*) }
    . = ALIGN(16);
    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(16);
    .data : { *(.data .data.*) }
    . = ALIGN(16);
    .bss : { *(.bss .bss.* COMMON) }
    /DISCARD/ : { *(.pdr .comment .note.* .MIPS.abiflags .reginfo) }
}
