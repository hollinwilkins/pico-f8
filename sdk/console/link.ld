/* Programs on the pico-f8 console: everything in program RAM from address 0,
   the stack growing down from the top. docs/console-hardware.md. */
ENTRY(_start)
MEMORY { RAM (rwx) : ORIGIN = 0, LENGTH = 128K }
SECTIONS {
  .text : { KEEP(*(.text.start)) *(.text*) *(.rodata*) *(.srodata*) } > RAM
  .data : { *(.data*) *(.sdata*) } > RAM
  .bss  : { . = ALIGN(4); __bss_start = .; *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(4); __bss_end = .; } > RAM
  _end = .;
  PROVIDE(_stack_top = ORIGIN(RAM) + LENGTH(RAM));
}
