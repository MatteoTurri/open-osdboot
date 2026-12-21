/* Target configuration for libgcc2.c on the EE: 32-bit words,
   little-endian, 64-bit long long and long double.  */

#include "ansidecl.h"

#define BITS_PER_UNIT 8
#define MIN_UNITS_PER_WORD 4
#define UNITS_PER_WORD 4
#define WORDS_BIG_ENDIAN 0
#define LONG_LONG_TYPE_SIZE 64
#define LONG_DOUBLE_TYPE_SIZE 64

/* DWARF 2 frame unwind information, in .eh_frame; the EE has 122 hard
   registers.  */
#define DWARF2_UNWIND_INFO 1
#define EH_FRAME_SECTION_ASM_OP ".section\t.eh_frame,\"aw\""
#define FIRST_PSEUDO_REGISTER 122

/* Threads are the EE kernel's (gthr-default.h).  */
#define HAVE_GTHR_DEFAULT 1
