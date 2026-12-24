/* Program .COM: wszystko od 0x100, na końcu dane zerowane przez start.s. */
ENTRY(start)
SECTIONS
{
    .com 0x100 : { *start.o(.text.start) *(.text .text.*) *(.rdata .rdata* .rodata*) *(.data .data.*) . = ALIGN(16); }
    .bss . : { bss_start = .; *(.bss .bss.*) *(COMMON) . = ALIGN(16); end = .; }
    /DISCARD/ : { *(.eh_frame*) *(.comment) *(.drectve) *(.note*) }
}
