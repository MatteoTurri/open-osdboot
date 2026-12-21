#ifndef MODULE_H
#define MODULE_H

/*
 * The module images: the IOP is rebooted with an image set built into
 * osdboot, and the EE side of the set is located for the loader.
 */

struct boot_param;

/* the image sets module_reboot_iop() takes */
#define MODULE_RESET    1   /* the plain IOP reset image */
#define MODULE_ENTRY    2   /* the set named by the selected entry */

void module_default(struct boot_param *bp);
int module_reboot_iop(struct boot_param *bp, int type);
int module_load_ee(struct boot_param *bp);
void ohci_reset(void);

#endif /* MODULE_H */
