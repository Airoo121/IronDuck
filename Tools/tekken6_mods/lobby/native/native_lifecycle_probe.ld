OUTPUT_ARCH(mips)
ENTRY(t6_lifecycle_root_update_eabi)
SECTIONS {
    . = 0x08C70000;
    .text : { *(.text .text.*) }
    . = ALIGN(16);
    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(16);
    .data : { *(.data .data.*) }
    . = ALIGN(16);
    .bss : { *(.bss .bss.* COMMON) }
    ASSERT(. < 0x08C7D000, "Probe payload exceeds reserved code/data region")
    . = 0x08C7E000;
    .probe_record : { *(.probe_record) }
    . = 0x08C7E100;
    .lifecycle_record : { *(.lifecycle_record) }
    ASSERT(. < 0x08C7F000, "Probe record overlaps imports")
    /DISCARD/ : { *(.pdr .comment .note.* .MIPS.abiflags .reginfo) }
}
