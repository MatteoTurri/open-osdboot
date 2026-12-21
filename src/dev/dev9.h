#ifndef DEV9_H
#define DEV9_H

/*
 * The DEV9 expansion device: its power-up and type (dev9.c), the SPEED
 * chip on it, and the self test of its Ethernet controller (smap.c).
 */

/* the device types dev9_type() returns, from the revision of the DEV9 controller */
#define DEV9_TYPE_PCMCIA1   1   /* an early PCMCIA controller */
#define DEV9_TYPE_PCMCIA    2
#define DEV9_TYPE_EXPBAY    3

/* dev9_probe(): the PC card type for the kernel */
#define DEV9_CARD_NONE      0
#define DEV9_CARD_HDD_ETHER 0x100   /* the HDD & Ethernet unit */
#define DEV9_CARD_UNKNOWN   0xffff

/* the registers of the SPEED chip and of the SMAP, uncached; in the
   PCMCIA slot, the card's attribute memory until the card is set up */
#define SPD_BASE            0xb4000000

/* SPEED registers */
#define SPD_R_REV           0x02
#define SPD_R_20            0x20
#define SPD_R_INTR_STAT     0x28
#define SPD_R_INTR_ENA      0x2a
#define SPD_R_IF_CTRL       0x64
#define SPD_R_66            0x66
#define SPD_R_PIO_MODE      0x70
#define SPD_R_MWDMA_MODE    0x72
#define SPD_R_UDMA_MODE     0x74

int dev9_type(void);
int dev9_probe(int type);

void smap_write16(int off, unsigned short v);
int smap_phy_write(unsigned int phy, unsigned int reg, unsigned short data);
int smap_loopback_test(void);
int smap_test(void);

#endif /* DEV9_H */
