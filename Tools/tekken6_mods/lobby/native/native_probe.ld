OUTPUT_ARCH(mips)
ENTRY(t6_probe_root_update_eabi)
SECTIONS {
    . = 0x08C70000;
    .text : { *(.text .text.*) }
    . = ALIGN(16);
    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(16);
    .data : { *(.data .data.*) }
    . = ALIGN(16);
    .bss : { *(.bss .bss.* COMMON) }
    ASSERT(. < 0x08C7E000,"Probe payload overlaps fixed observation record")
    .probe_record 0x08C7E000 (NOLOAD) : { *(.probe_record) }
    ASSERT(. < 0x08C7F000,"Probe record overlaps extended PSP imports")
    /DISCARD/ : { *(.pdr .comment .note.* .MIPS.abiflags .reginfo) }
}
