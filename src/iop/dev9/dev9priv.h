/* What the parts of the DEV9 driver share: the DEV9 controller and the functions of each part. */

#ifndef DEV9PRIV_H
#define DEV9PRIV_H

#include <types.h>
#include <dev9.h>

/* the DEV9 controllers dev9type tells apart */
#define DEV9_TYPE_PCMCIA    0       /* CXD9566, the PCMCIA slot */
#define DEV9_TYPE_EXPBAY    1       /* CXD9611, the expansion bay */

/* On CXD9566, writing CSTC1 and CSTC2 back clears the card status changes.
   The slot interrupt uses 147E on CXD9566 and 1466 on CXD9611. */
#define DEV9_REG(addr)      (*(volatile u_short *)(addr))
#define DEV9_R_1460         0xbf801460  /* bits 0-1: what the card window shows, PCIC_1460_* */
#define DEV9_R_1462         0xbf801462  /* the card status, CARD_STAT_* */
#define DEV9_R_1464         0xbf801464  /* CXD9566: CSTC1 */
#define DEV9_R_1466         0xbf801466  /* CXD9566: CSTC2 */
#define DEV9_R_1468         0xbf801468
#define DEV9_R_146A         0xbf80146a
#define DEV9_R_POWER        0xbf80146c
/* DEV9_R_REV, 0xbf80146e, is in dev9.h. */
#define DEV9_R_1474         0xbf801474  /* SSBUS mode */
#define DEV9_R_1476         0xbf801476
#define DEV9_R_147A         0xbf80147a
#define DEV9_R_147C         0xbf80147c
#define DEV9_R_147E         0xbf80147e

/* TIMR at 147E on the slot and 1466 on the expansion bay */
#define DEV9_INTR_MASKED    1
#define DEV9_INTR_ENABLED   0

/* dev9_set_stat selects 0x43 on the slot and 0x03 on the expansion bay. */
#define DEV9_STAT_BIT(n)    (1 << (n))
#define DEV9_STAT_SPEED     (DEV9_STAT_BIT(8) | DEV9_STAT_BIT(1) | DEV9_STAT_BIT(0))
#define EXPBAY_STAT_MASK    0x3f

/* DEV9_R_1460 */
#define PCIC_WINDOW_MASK    0x03
#define PCIC_1460_SPD       1       /* the SPEED registers */
#define PCIC_1460_ATTR      2       /* the attribute memory of the card */

/* DEV9_R_1462 */
#define CARD_CD_INSERTED    0x0000
#define CARD_CD_LOW_BIT     0x0001
#define CARD_CD_HIGH_BIT    0x0002
#define CARD_STAT_CD        (CARD_CD_LOW_BIT | CARD_CD_HIGH_BIT)
#define CARD_CD_ABSENT      CARD_STAT_CD
#define CARD_VS_BOTH_LOW    0x0000
#define CARD_STAT_VS1       0x0004  /* the voltage sense pins */
#define CARD_STAT_VS2       0x0008
#define CARD_STAT_READY     0x0080
#define CARD_STAT_POWER_OK  0x0100

/* SSBUS mode in volts, independent of the PCIC_VCC_* codes */
#define SSBUS_3V            3
#define SSBUS_5V            5
#define SSBUS_MODE_MASK     7
#define SSBUS_3V_START      1
#define SSBUS_5V_END        7

/* DEV9_R_POWER */
#define DEV9_POWER_SUPPLY_MASK 0x3c
#define DEV9_POWER_BIT0     0x01
#define DEV9_POWER_BIT1     0x02
#define DEV9_POWER_BIT4     0x10
#define EXPBAY_POWER_START  0x04
#define DEV9_POWER_VCC_3V   0x0004
#define DEV9_POWER_VCC_5V   0x0008

/* the SSBUS configuration of the DEV9 area */
#define SSBUS_REG(addr)     (*(volatile u_int *)(addr))
#define SSBUS_DEV3_DELAY    0xbf801418
#define SSBUS_DEV9_DELAY    0xbf80141c
#define SSBUS_COM_DELAY     0xbf801420

#define DEV3_DELAY_ATTR     0x1a00bb
#define DEV3_PROBE_DELAY    0xe01a3043
#define DEV9_PROBE_DELAY    0xef1a3043
#define SSBUS_COMMON_DELAY  0x51011

extern int dev9type;
extern dev9_intr_cb_t p_dev9_intr_cb;

/* the export table of the library dev9 */
extern struct _iop_library _exp_dev9;

/* dev9.c */
void dev9_set_1460(int val);
void dev9_set_stat(int stat);
int dev9_ssbus_mode(int voltage);
int dev9_device_probe(void);
int dev9_device_reset(void);
int dev9_card_find_manfid(u_int manfid);
void dev9_set_intr_cb(dev9_intr_cb_t cb);

/* speed.c */
int dev9_init(void);
int speed_device_init(void);

/* pcmcia.c */
void pcic_set_1460(int val);
void pcmcia_set_stat(int stat);
int pcic_ssbus_mode(int voltage);
int pcmcia_device_probe(void);
int pcmcia_device_reset(void);
void pcmcia_card_stop(void);
int pcmcia_card_find_manfid(u_int manfid);
int pcmcia_init(void);

/* expbay.c */
void expbay_set_stat(int stat);
int expbay_device_probe(void);
int expbay_device_reset(void);
void expbay_card_stop(void);
int expbay_init(void);

/* smap.c */
int smap_device_probe(void);

/*
 * A debug build (make DEBUG=1) sends the messages to the log osdboot shows
 * (Dev9Log), with more of them: DPRINTF. Elsewhere DPRINTF leaves nothing,
 * not even an empty block, so that the code is the same as without it.
 */
#include "debug_build.h"
#if OSDBOOT_DEBUG
#define printf          Dev9Log
#define DPRINTF(args)   Dev9Log args
#else
#define DPRINTF(args)
#endif

#endif /* DEV9PRIV_H */
