/*
 * The check of the SMAP, the Ethernet controller of the SPEED: resets it,
 * then sends one frame through its PHY in loopback and waits for it to come
 * back.
 */

#include <kernel.h>
#include <speedregs.h>
#include "dev9priv.h"

#define SMAPREG8(base, off)     (*(volatile u_char *)((base) + (off)))
#define SMAPREG16(base, off)    (*(volatile u_short *)((base) + (off)))
#define SMAPREG32(base, off)    (*(volatile u_int *)((base) + (off)))

/* SMAP registers */
#define SMAP_R_100              0x100   /* set on SPEED revisions before ES2 */
#define SMAP_BD_MODE            0x102
#define BD_SWAP               (1 << 0)
#define SMAP_INTR_CLR           0x128
#define INTR_RXEND            (1 << 5)
#define INTR_TXEND            (1 << 4)
#define INTR_TXDNV            (1 << 2)
#define SMAP_LOOPBACK_INTR (INTR_RXEND | INTR_TXEND | INTR_TXDNV)
#define INTR_BITMSK           0x7c
#define TXFIFO_RESET          (1 << 0)
#define SMAP_TXFIFO_FRAME_INC   0x1010
#define RXFIFO_RESET          (1 << 0)

#define SMAP_TXBUFBASE          0x1000
#define SMAP_TXMAXSIZE          (6 + 6 + 2 + 1500)

/* the buffer descriptors */
#define SMAP_BD_BASE_TX         0x3000
#define SMAP_BD_BASE_RX         0x3200
#define SMAP_BD_MAX_ENTRY       64

#define SMAP_BD_TX_READY        (1 << 15)
#define SMAP_BD_TX_GENFCS       (1 << 9)
#define SMAP_BD_TX_GENPAD       (1 << 8)
#define SMAP_BD_RX_EMPTY        (1 << 15)

/* the descriptors hold their fields with the bytes swapped */
#define BD_SWAP16(v)            ((u_short)(((v) >> 8) | ((v) << 8)))

struct smap_bd {
	u_short ctrl_stat;
	u_short reserved;           /* must be zero */
	u_short length;             /* of the frame, in bytes */
	u_short pointer;
};

/* the EMAC3, whose 32-bit registers are two 16-bit halves, high half first */
#define SMAP_EMAC3_BASE         0x2000
/* offsets from SMAP_EMAC3_BASE */
#define EMAC3_MODE0             0x00
#define E3_SOFT_RESET         (1 << 29)
#define E3_TXMAC_ENABLE       (1 << 28)
#define E3_RXMAC_ENABLE       (1 << 27)
#define EMAC3_MODE1             0x04
#define E3_FDX_ENABLE         (1 << 31)
#define E3_IGNORE_SQE         (1 << 24)
#define E3_MEDIA_100M         (1 << 22)
#define E3_RXFIFO_2K          (2 << 20)
#define E3_TXFIFO_1K          (1 << 18)
#define E3_TXREQ0_MULTI       (1 << 15)
#define E3_TXREQ1_SINGLE      (0 << 13)
#define SMAP_EMAC3_MODE1_DEF    (E3_FDX_ENABLE | E3_IGNORE_SQE | E3_MEDIA_100M | E3_RXFIFO_2K | E3_TXFIFO_1K \
                                 | E3_TXREQ0_MULTI | E3_TXREQ1_SINGLE)
#define EMAC3_TxMODE0           0x08
#define E3_TX_GNP_0           (1 << 31)
#define EMAC3_TxMODE1           0x0c
#define E3_TX_LOW_REQ_BITSFT  27
#define E3_TX_URG_REQ_BITSFT  16
#define EMAC3_RxMODE            0x10
#define E3_RX_RX_RUNT_FRAME   (1 << 29)
#define E3_RX_RX_FCS_ERR      (1 << 28)
#define E3_RX_RX_TOO_LONG_ERR (1 << 27)
#define E3_RX_RX_IN_RANGE_ERR (1 << 26)
#define E3_RX_PROP_PF         (1 << 25)
#define E3_RX_PROMISC         (1 << 24)
#define EMAC3_INTR_STAT         0x14
#define EMAC3_INTR_ENABLE       0x18
#define E3_INTR_DEAD_0        (1 << 8)
#define E3_INTR_SQE_ERR_0     (1 << 7)
#define E3_INTR_TX_ERR_0      (1 << 6)
#define EMAC3_ADDR_HI           0x1c
#define EMAC3_ADDR_LO           0x20
#define EMAC3_PAUSE_TIMER       0x2c
#define EMAC3_INTER_FRAME_GAP   0x58
#define EMAC3_STA_CTRL          0x5c
#define E3_PHY_DATA_BITSFT    16
#define E3_PHY_OP_COMP        (1 << 15)
#define E3_PHY_READ           (1 << 12)
#define E3_PHY_WRITE          (2 << 12)
#define E3_PHY_ADDR_BITSFT    5
#define E3_PHY_REG_ADDR_MSK   0x1f
#define EMAC3_TX_THRESHOLD      0x60
#define E3_TX_THRESHLD_BITSFT 27
#define EMAC3_RX_WATERMARK      0x64
#define E3_RX_LO_WATER_BITSFT 23
#define E3_RX_HI_WATER_BITSFT 7

/* the PHY */
#define DsPHYTER_ADDRESS        1
#define DsPHYTER_BMCR           0x00
#define PHY_BMCR_RST          (1 << 15)
#define PHY_BMCR_LPBK         (1 << 14)
#define PHY_BMCR_100M         (1 << 13)
#define PHY_BMCR_DUPM         (1 << 8)

enum {
	SMAP_TX_RESET_TIMEOUT = 1,
	SMAP_RX_RESET_TIMEOUT = 2,
	SMAP_EMAC_RESET_TIMEOUT = 3,
	SMAP_PHY_READ_ERROR = 4,
	SMAP_PHY_RESET_TIMEOUT = 5,
	SMAP_LOOPBACK_TIMEOUT = 6,
};

#define SMAP_RETRY              9
#define SMAP_RETRY_DELAY        1000
#define SMAP_PHY_RETRY          100
#define SMAP_LOOPBACK_DELAY     10000

/*
 * Stores to a 16-bit register or descriptor field of the SMAP and reads it
 * back, so that the store has reached the chip before the next access.
 */
#define SMAP_WRITE_SYNC(lv, val)     ((lv) = (val), (lv))

/* the two 16-bit halves of a 32-bit word in memory (little-endian: the high half is at +2) */
#define HALF_HI(p)              (*(u_short *)((u_char *)(p) + 2))
#define HALF_LO(p)              (*(u_short *)(p))

static inline void emac3_write(u_int emac3, int reg, u_int val)
{
	SMAP_WRITE_SYNC(SMAPREG16(emac3, reg), HALF_HI(&val));
	SMAP_WRITE_SYNC(SMAPREG16(emac3, reg + 2), HALF_LO(&val));
}

static inline u_int emac3_read(u_int emac3, int reg)
{
	u_int val;

	HALF_HI(&val) = SMAPREG16(emac3, reg);
	HALF_LO(&val) = SMAPREG16(emac3, reg + 2);
	return val;
}

static int smap_phy_write(u_int emac3, int reg, u_int data)
{
	int i;

	emac3_write(emac3, EMAC3_STA_CTRL,
	    (data << E3_PHY_DATA_BITSFT) | E3_PHY_WRITE | (DsPHYTER_ADDRESS << E3_PHY_ADDR_BITSFT)
	        | (reg & E3_PHY_REG_ADDR_MSK));
	for (i = 0; i < SMAP_PHY_RETRY; i++) {
		if (emac3_read(emac3, EMAC3_STA_CTRL) & E3_PHY_OP_COMP) {
			break;
		}
		DelayThread(SMAP_RETRY_DELAY);
	}
	return i >= SMAP_PHY_RETRY;
}

static int smap_phy_read(u_int emac3, int reg, u_int *data)
{
	int i;
	u_int val = 0;

	emac3_write(emac3, EMAC3_STA_CTRL,
	    E3_PHY_READ | (DsPHYTER_ADDRESS << E3_PHY_ADDR_BITSFT) | (reg & E3_PHY_REG_ADDR_MSK));
	for (i = 0; i < SMAP_PHY_RETRY; i++) {
		/* the completion bit is only trusted once it has been seen three times */
		if (emac3_read(emac3, EMAC3_STA_CTRL) & E3_PHY_OP_COMP) {
			if (emac3_read(emac3, EMAC3_STA_CTRL) & E3_PHY_OP_COMP) {
				val = emac3_read(emac3, EMAC3_STA_CTRL);
				if (val & E3_PHY_OP_COMP) {
					break;
				}
			}
		}
		DelayThread(SMAP_RETRY_DELAY);
	}
	if (i >= SMAP_PHY_RETRY) {
		return 1;
	}
	*data = val >> E3_PHY_DATA_BITSFT;
	return 0;
}

/*
 * Returns 0 when the SMAP works or the SPEED has none, else the number of the
 * step that failed.
 */
int smap_device_probe(void)
{
	u_int smap, emac3;
	volatile struct smap_bd *bd;
	u_int val;
	int i;

	smap = SPD_REGBASE;
	emac3 = smap + SMAP_EMAC3_BASE;
	if (!(SMAPREG16(smap, SPD_R_REV_3) & SPD_CAPS_SMAP)) {
		return 0;
	}

	SMAPREG8(smap, SMAP_TXFIFO_CTRL) = TXFIFO_RESET;
	i = SMAP_RETRY;
	while (1) {
		if (!(SMAPREG8(smap, SMAP_TXFIFO_CTRL) & TXFIFO_RESET)) {
			break;
		}
		if (i <= 0) {
			return SMAP_TX_RESET_TIMEOUT;
		}
		DelayThread(SMAP_RETRY_DELAY);
		i--;
	}
	SMAPREG8(smap, SMAP_RXFIFO_CTRL) = RXFIFO_RESET;
	i = SMAP_RETRY;
	while (1) {
		if (!(SMAPREG8(smap, SMAP_RXFIFO_CTRL) & RXFIFO_RESET)) {
			break;
		}
		if (i <= 0) {
			return SMAP_RX_RESET_TIMEOUT;
		}
		DelayThread(SMAP_RETRY_DELAY);
		i--;
	}
	emac3_write(emac3, EMAC3_MODE0, E3_SOFT_RESET);
	i = SMAP_RETRY;
	while (1) {
		if (!(emac3_read(emac3, EMAC3_MODE0) & E3_SOFT_RESET)) {
			break;
		}
		if (i <= 0) {
			return SMAP_EMAC_RESET_TIMEOUT;
		}
		DelayThread(SMAP_RETRY_DELAY);
		i--;
	}

	if (SMAPREG16(smap, SPD_R_REV_1) >= SPD_REV_ES2) {
		SMAPREG8(smap, SMAP_BD_MODE) = BD_SWAP;
	}
	bd = (volatile struct smap_bd *)(smap + SMAP_BD_BASE_TX);
	for (i = 0; i < SMAP_BD_MAX_ENTRY; i++) {
		SMAP_WRITE_SYNC(bd->ctrl_stat, 0);
		SMAP_WRITE_SYNC(bd->reserved, 0);
		SMAP_WRITE_SYNC(bd->length, 0);
		SMAP_WRITE_SYNC(bd->pointer, 0);
		bd++;
	}
	bd = (volatile struct smap_bd *)(smap + SMAP_BD_BASE_RX);
	for (i = 0; i < SMAP_BD_MAX_ENTRY; i++) {
		SMAP_WRITE_SYNC(bd->ctrl_stat, BD_SWAP16(SMAP_BD_RX_EMPTY));
		SMAP_WRITE_SYNC(bd->reserved, 0);
		SMAP_WRITE_SYNC(bd->length, 0);
		SMAP_WRITE_SYNC(bd->pointer, 0);
		bd++;
	}
	SMAPREG16(smap, SMAP_INTR_CLR) = INTR_BITMSK;
	if (SMAPREG16(smap, SPD_R_REV_1) < SPD_REV_ES2) {
		SMAPREG8(smap, SMAP_R_100) = 1;
	}

	emac3_write(emac3, EMAC3_MODE1, SMAP_EMAC3_MODE1_DEF);
	emac3_write(emac3, EMAC3_TxMODE1, (7 << E3_TX_LOW_REQ_BITSFT) | (15 << E3_TX_URG_REQ_BITSFT));
	emac3_write(emac3, EMAC3_RxMODE,
	    E3_RX_RX_RUNT_FRAME | E3_RX_RX_FCS_ERR | E3_RX_RX_TOO_LONG_ERR | E3_RX_RX_IN_RANGE_ERR | E3_RX_PROP_PF
	        | E3_RX_PROMISC);
	emac3_write(emac3, EMAC3_INTR_STAT, E3_INTR_DEAD_0 | E3_INTR_SQE_ERR_0 | E3_INTR_TX_ERR_0);
	emac3_write(emac3, EMAC3_INTR_ENABLE, E3_INTR_DEAD_0 | E3_INTR_SQE_ERR_0 | E3_INTR_TX_ERR_0);
	emac3_write(emac3, EMAC3_ADDR_HI, 0);
	emac3_write(emac3, EMAC3_ADDR_LO, 0);
	emac3_write(emac3, EMAC3_PAUSE_TIMER, 0xffff);
	emac3_write(emac3, EMAC3_INTER_FRAME_GAP, 4);
	emac3_write(emac3, EMAC3_TX_THRESHOLD, 12 << E3_TX_THRESHLD_BITSFT);
	emac3_write(emac3, EMAC3_RX_WATERMARK, (16 << E3_RX_LO_WATER_BITSFT) | (128 << E3_RX_HI_WATER_BITSFT));

	smap_phy_write(emac3, DsPHYTER_BMCR, PHY_BMCR_RST);
	i = SMAP_RETRY;
	while (1) {
		if (smap_phy_read(emac3, DsPHYTER_BMCR, &val)) {
			return SMAP_PHY_READ_ERROR;
		}
		if (!(val & PHY_BMCR_RST)) {
			break;
		}
		if (i <= 0) {
			return SMAP_PHY_RESET_TIMEOUT;
		}
		DelayThread(SMAP_RETRY_DELAY);
		i--;
	}
	smap_phy_write(emac3, DsPHYTER_BMCR, PHY_BMCR_LPBK | PHY_BMCR_100M | PHY_BMCR_DUPM);
	DelayThread(SMAP_LOOPBACK_DELAY);
	emac3_write(emac3, EMAC3_MODE0, E3_TXMAC_ENABLE | E3_RXMAC_ENABLE);

	bd = (volatile struct smap_bd *)(smap + SMAP_BD_BASE_TX);
	val = SMAPREG16(smap, SMAP_TXFIFO_WR_PTR) + SMAP_TXBUFBASE;
	for (i = 0; i < SMAP_TXMAXSIZE; i += 4) {
		SMAPREG32(smap, SMAP_TXFIFO_DATA) = i;
	}
	SMAP_WRITE_SYNC(bd->length, BD_SWAP16(SMAP_TXMAXSIZE));
	SMAP_WRITE_SYNC(bd->pointer, BD_SWAP16((u_short)val));
	SMAPREG8(smap, SMAP_TXFIFO_FRAME_INC) = 0;
	SMAP_WRITE_SYNC(bd->ctrl_stat, BD_SWAP16(SMAP_BD_TX_READY | SMAP_BD_TX_GENFCS | SMAP_BD_TX_GENPAD));
	emac3_write(emac3, EMAC3_TxMODE0, E3_TX_GNP_0);

	i = SMAP_RETRY;
	while (1) {
		val = SMAPREG16(smap, SPD_R_INTR_STAT);
		if ((val & SMAP_LOOPBACK_INTR) == SMAP_LOOPBACK_INTR) {
			break;
		}
		if (i <= 0) {
			return SMAP_LOOPBACK_TIMEOUT;
		}
		DelayThread(SMAP_RETRY_DELAY);
		i--;
	}
	emac3_write(emac3, EMAC3_MODE0, E3_SOFT_RESET);
	return 0;
}
