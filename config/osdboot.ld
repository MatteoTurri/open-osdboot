/*
 * osdboot: one section loaded at 0x01000000, where the wrapper unpacks it and
 * jumps to its start (src/crt0.s, first), then .bss. The program takes the
 * memory from 4 MB (kernel_area, where the kernel it boots is loaded) up to
 * its stack; the heap runs from the end of .bss to the stack.
 */
ENTRY(_start)

kernel_area = 0x00400000;
_stack = 0x01e80000;
_stack_size = 0x80000;
_heap_size = -1;

SECTIONS
{
	.main 0x01000000 : {
		build/src/crt0.s.o(.text)
		*(.text)
		*(.data)
		/* the constructor and destructor lists __main walks, with no entries */
		__CTOR_LIST__ = .;
		LONG(-1) *(.ctors) LONG(0)
		__DTOR_LIST__ = .;
		LONG(-1) *(.dtors) LONG(0)
		__EH_FRAME_BEGIN__ = .;
		LONG(0)
		*(.rodata)
		. = ALIGN(16);
	}
	.main_bss (NOLOAD) : {
		_fbss = .;
		*(.bss)
		*(.scommon)
		*(COMMON)
		. = ALIGN(16);
		_end = .;
	}
	_gp = _fbss + 0x7ff0;
	/DISCARD/ : {
		*(.reginfo) *(.MIPS.abiflags) *(.gnu.attributes) *(.pdr) *(.mdebug*) *(.comment)
		*(.note.GNU-stack) *(.eh_frame) *(.rel.dyn)
	}
}
ASSERT(_end <= _stack, "osdboot runs into its stack")
