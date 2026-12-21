/* loadcore: the import tables, the boot parameters and the functions the loader's files share. */

#ifndef LOADCORE_LCPRIV_H
#define LOADCORE_LCPRIV_H

#include <types.h>
#include <execfmt.h>
#include <loadcore.h>
#include <iopboot.h>

/* the first word of an export table that is not linked, and of an import table */
#define EXPORT_MAGIC    0x41c00000
#define IMPORT_MAGIC    0x41e00000

/* the instructions of a stub: "jr $ra" or "j <export>", then "addiu $0, $0, <index>" */
#define JR_RA           0x03e00008
#define OP_J            2
#define OP_ADDIU        9
#define STUB_OPCODE(insn) ((insn) >> 26)
#define STUB_JUMP(addr) ((OP_J << 26) | (((u_int)(addr) >> 2) & MIPS_TARGET_MASK))

/* flags of a library */
#define LIB_NOAUTOLINK  0x01    /* only linked on request */

/* flags of an import table */
#define IMP_LOCKED      0x01    /* stays with its library when a newer minor version registers */
#define IMP_LINKED      0x02
#define IMP_PENDING     0x04    /* set outside the loader; linking the table clears it */
#define IMP_STATE       0x07    /* 0: not linked, and free to be */

#endif /* LOADCORE_LCPRIV_H */
