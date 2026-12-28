/* What stays as it is in the packed program goes first: the start, the unpacker and the fonts. The rest follows, far enough for the packed piece to fit between. */
ENTRY(_start)
SECTIONS{
  . = 0x400000 + SIZEOF_HEADERS;
  .raw : { KEEP(*(.boot)) *u.o(.text* .rodata*) *f.o(.rodata*) } z_raw_end = .;
  . = 0x600000;
  .text : { z_text = .; *(.text*) z_text_end = .; }
  .rodata : { *(.rodata*) } . = ALIGN(4096); z_ro_end = .;
  .data : { *(.data*) . += 128; }
  .bss : { *(.bss*) *(COMMON) }
  /DISCARD/ : { *(.comment) *(.note*) }
}
