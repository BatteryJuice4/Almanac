/* pda_app.ld — links a native app for the device (pda_native.h): one image at address 0,
 * code then data, then the zero-fill; the dynamic-linking sections come last and are
 * dropped by tools/mkpdabin.py, which keeps only the R_ARM_RELATIVE fixups. */
ENTRY(pda__entry)
SECTIONS
{
    . = 0;
    .text : {
        *(.text.pda__entry)
        *(.text .text.*)
        *(.rodata .rodata.*)
    }
    .data : ALIGN(8) {
        *(.data.rel.ro .data.rel.ro.*)
        *(.got.plt) *(.got)
        *(.data .data.*)
        . = ALIGN(4);
    }
    .bss : ALIGN(8) {
        *(.bss .bss.* COMMON)
        . = ALIGN(8);
    }
    .init_array : { *(.init_array*) } /* must stay empty: no constructors */
    .dynamic : { *(.dynamic) }
    .dynsym : { *(.dynsym) }
    .dynstr : { *(.dynstr) }
    .hash : { *(.hash) }
    .gnu.hash : { *(.gnu.hash) }
    .rel.dyn : { *(.rel.dyn) *(.rel.*) }
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) *(.interp) *(.fini_array*) }
}
