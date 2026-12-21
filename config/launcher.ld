/*
 * The launcher: one section loaded at 0x00100000, where romosd_exec copies it
 * and starts it (src/launcher/crt0.s, first), then .bss, its stack and its
 * heap, all below 0x200000, where it unpacks OSDSYS.
 *
 * The LoadExecPS2 routines come last, each followed by its end: main copies a
 * routine up to there into OSDSYS, at 0x4f0000, and the arguments it passes
 * on (loadexec_args) follow it there.
 */
ENTRY(_start)

loadexec_args = 0x004f0100;
_stack_size = 0x2000;
_heap_size = 0x2000;

SECTIONS
{
	.launcher 0x00100000 : {
		build/src/launcher/crt0.s.o(.text)
		*(EXCLUDE_FILE(*/osd100.c.o */osd101.c.o) .text)
		build/src/launcher/osd100.c.o(.text)
		osd100_loadexec_end = .;
		build/src/launcher/osd101.c.o(.text)
		osd101_loadexec_end = .;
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
	.launcher_bss (NOLOAD) : {
		_fbss = .;
		*(.bss)
		*(.scommon)
		*(COMMON)
		. = ALIGN(16);
		_stack = .;
		. += _stack_size;
		_end = .;
	}
	_gp = _fbss + 0x7ff0;
	/DISCARD/ : {
		*(.reginfo) *(.MIPS.abiflags) *(.gnu.attributes) *(.pdr) *(.mdebug*) *(.comment)
		*(.note.GNU-stack) *(.eh_frame) *(.rel.dyn)
	}
}
ASSERT(_end + _heap_size <= 0x00200000, "the launcher runs into OSDSYS")
ASSERT(osd100_loadexec_end - osd100_loadexec <= 0x100, "osd100_loadexec runs into its arguments")
ASSERT(osd101_loadexec_end - osd101_loadexec <= 0x100, "osd101_loadexec runs into its arguments")
