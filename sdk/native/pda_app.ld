/* pda_app.ld — links a native app for the device (pda_native.h): one image at address 0,
 * code then data, then the zero-fill. Link with --emit-relocs: tools/mkpdabin.py turns
 * the kept relocations into app.bin's fixups. */
ENTRY(pda__entry)
SECTIONS
{
    . = 0;
    .text : {
        *(.text.pda__entry)
        *(.text .text.*)
        *(.rodata .rodata.* .srodata .srodata.*)
    }
    .data : ALIGN(8) {
        *(.data.rel.ro .data.rel.ro.*)
        *(.got.plt) *(.got)
        *(.data .data.* .sdata .sdata.*)
        . = ALIGN(4);
    }
    .bss : ALIGN(8) {
        *(.bss .bss.* .sbss .sbss.* COMMON)
        . = ALIGN(8);
    }
    .init_array : { *(.init_array*) } /* must stay empty: no constructors */
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) *(.interp) *(.fini_array*) *(.eh_frame*)
                *(.riscv.attributes) }
}
