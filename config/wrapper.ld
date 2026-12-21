/*
 * OSDBOOT.ELF: the wrapper's code at 0x800000, then its data (the key and the
 * encrypted program), then .bss; its stack ends at 0xf00000, below 0x01000000,
 * where it unpacks the program.
 */
_stack = 0x00f00000;
ENTRY(_start)
SECTIONS
{
	.text 0x00800000 : { *(.text) }
	.data ALIGN(128) : { *(.data) *(.rodata) }
	.bss ALIGN(16) : {
		_fbss = .;
		*(.bss)
		*(.scommon)
		*(COMMON)
		. = ALIGN(16);
	}
	_end = .;
	_gp = _fbss + 0x7ff0;
	/DISCARD/ : {
		*(.reginfo) *(.MIPS.abiflags) *(.gnu.attributes) *(.pdr) *(.mdebug*) *(.comment)
		*(.note.GNU-stack) *(.eh_frame) *(.rel.dyn) *(.ctors) *(.dtors)
	}
}
