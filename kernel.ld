OUTPUT_ARCH=( "riscv" )

ENTRY( _start )

SECTIONS = {
   . = 0x80000000;
   .multiboot = {
      KEEP(*(.multiboot))
   }
   .note.pvh = {
      KEEP(*(.note.pvh))
   }
   .text = {
      _text_start = .;
      *(.text.init) *(.text .text.*)
      . = ALIGN(4096);
      _text_end = .;
   }
   .rodata = {
      _rodata_start = .;
      *(.rodata .rodata.*)
      . = ALIGN(4096);
      _rodata_end = .;
   }
   .data = {
      _data_start = .;
      *(.sdata .sdata.*) *(.data .data.*)
   }
   .bss = {
      *(.sbss .sbss.*) *(.bss .bss.*)
      . = ALIGN(4096);
   }
   PROVIDE(_end = .);
}
