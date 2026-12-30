OUTPUT_ARCH(mips)
ENTRY(t6_adapter_accept)
SECTIONS {
    . = 0x08C70000;
    .text : { *(.text .text.*) }
    . = ALIGN(16);
    .rodata : { *(.rodata .rodata.*) }
    . = ALIGN(16);
    .data : { *(.data .data.*) }
    . = ALIGN(16);
    .bss : { *(.bss .bss.* COMMON) }
    ASSERT(. < 0x08C7ED00, "Controller overlaps diagnostic record")
    . = 0x08C7ED00;
    .adapter_record (NOLOAD) : { *(.adapter_record) }
    ASSERT(. <= 0x08C7F000, "Controller overlaps relocated import stubs")
    /DISCARD/ : { *(.pdr .comment .note.* .MIPS.abiflags .reginfo) }
}
