/* wablob.ld - places our code in the adapter program's address space above the stock image (eu0478plus adapter: stock image ends 0x210014; addresses found by instruction match with the 0605 file).
 *   code: .text + .rodata at 0x300000,  data: .data + .bss at 0x310000 (the picture buffer, 256 KB, is .bss)
 * .salhooks (hook records, see src/wa.h) stays a non-alloc section: read by mk_wa.py, never loaded. */
INCLUDE wa_imports_eu0478plus.ld
wa_hiflog = 0x1234fc;            /* the adapter's own log function: (HifLib *this, int level, const char *fmt, ...) */
wa_parse_resume = 0x152084;      /* HifLib::ParseMessage, second instruction */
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
