/* IOP processor and bus registers. */

#ifndef IOP_IOPREGS_H
#define IOP_IOPREGS_H

#include <types.h>

/* the processor of a PlayStation 2 IOP, from this revision on */
#define PRID_IOP2           0x10

/* the IOP's control of SBUS, the bus between the IOP and the EE */
#define IOP_SBUS_CTRL       ((volatile u_int *)0xbf801450)
#define SBUS_CTRL_EE_INTR   0x02    /* setting and clearing it raises an interrupt on the EE */
#define SBUS_CTRL_PS1_MODE  0x08    /* the IOP runs as the processor of a PlayStation */

#define IOP_SIF_SMFLG       ((volatile u_int *)0xbd000030)  /* flags from the IOP to the EE */
#define IOP_POST2_ADDR      0xbf802070

#define PHYS(addr)          ((u_int)(addr) & 0x1fffffff)

#define GetGP()             ({ u_int gp; __asm__ volatile ("move %0, $gp" : "=r" (gp)); gp; })
#define SetGP(gp)           __asm__ volatile ("move $gp, %0" : : "r" (gp))
#define BREAK()             __asm__ ("break 1")

#endif /* IOP_IOPREGS_H */
