/*
 * OSDBOOT.ELF: the wrapper's code at 0x800000, then its data, the key and the
 * encrypted program, then the small data on a 128-byte boundary of its own, as the
 * SDK's application script lays them out. ld puts the sections not named here
 * after those like them: .reginfo after .rodata, at the end of the data.
 */
_stack = 0x00f00000;
ENTRY(_start)
SECTIONS
{
	.text 0x00800000 : {
		*(.text)
		QUAD(0)
	}
	.data ALIGN(128) : { *(.data) }
	.ctors : { *(.ctors) }
	.dtors : { *(.dtors) }
	.eh_frame : { *(.eh_frame) }
	.rodata ALIGN(128) : { *(.rodata) }
	_gp = ALIGN(128) + 0x7ff0;
	.sdata ALIGN(128) : { *(.sdata) }
	.sbss ALIGN(128) : {
		_fbss = .;
		*(.sbss)
		*(.scommon)
	}
	.bss ALIGN(128) : {
		*(.bss)
		*(COMMON)
	}
	_end = .;
}
