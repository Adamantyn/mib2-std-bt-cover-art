/* wablob.ld - places our code in the adapter program's address space above the stock image (US PQ 0478 adapter: stock .bss ends 0x20f94c; addresses found by instruction match with the 0605 file, ParseMessage identical for 601 words).
 *   code: .text + .rodata at 0x300000,  data: .data + .bss at 0x310000 (the picture buffer, 256 KB, is .bss)
 * .salhooks (hook records, see src/wa.h) stays a non-alloc section: read by mk_wa.py, never loaded. */
INCLUDE wa_imports_us0478.ld
wa_hiflog = 0x1224cc;            /* the adapter's own log function: (HifLib *this, int level, const char *fmt, ...) */
wa_parse_resume = 0x17fa38;      /* HifLib::ParseMessage, second instruction */
PHDRS
{
    code PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}
SECTIONS
{
    . = 0x300000;
    .text   : { *(.text .text.*) } :code
    .rodata : { *(.rodata .rodata.*) } :code
    ASSERT(. <= 0x310000, "code segment too large")
    . = 0x310000;
    .data : { *(.data .data.*) } :data
    .bss  : { *(.bss .bss.*) *(COMMON) } :data
    ASSERT(. <= 0x400000, "data segment too large")
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) *(.eh_frame*) }
}
