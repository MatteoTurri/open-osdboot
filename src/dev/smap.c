/*
 * Bring-up and self test of the SMAP Ethernet controller of the HDD &
 * Ethernet unit: FIFO and EMAC3 resets, PHY setup, one frame sent in loopback.
 */

#include "dev9.h"
#include "boot/cpu.h"
#include "boot/dbg.h"
#include "boot/util.h"

#define SMAP_BASE           SPD_BASE
#define SMAP_LOOP_COUNT     10000

/* SMAP registers */
#define SMAP_BD_MODE        0x102
#define SMAP_INTR_CLR       0x128
#define SMAP_TXFIFO_CTRL    0x1000
#define SMAP_TXFIFO_WR_PTR  0x1004
#define SMAP_RXFIFO_CTRL    0x1030
#define SMAP_TXFIFO_DATA    0x1100
#define TXFIFO_RESET        0x01
#define RXFIFO_RESET        0x01

/* SPEED interrupt causes of the SMAP */
#define SMAP_INTR_EMAC3     0x40
#define SMAP_INTR_RXEND     0x20
#define SMAP_INTR_TXEND     0x10
#define SMAP_INTR_RXDNV     0x08    /* receive descriptor not valid */
#define SMAP_INTR_DONE      (SMAP_INTR_RXEND | SMAP_INTR_TXEND)
#define SMAP_INTR_CLR_BITS  (SMAP_INTR_DONE | SMAP_INTR_RXDNV)
#define SMAP_INTR_BITS      (SMAP_INTR_EMAC3 | SMAP_INTR_CLR_BITS)

#define SMAP_POLL_TRIES     100
#define SMAP_POLL_DELAY     1000
#define PHY_RESET_DELAY     300
#define ETH_ALEN            6

/* EMAC3 registers, 32 bits wide, high half at the lower address */
#define EMAC3_MODE0         0x2000
#define EMAC3_MODE1         0x2004
#define EMAC3_TxMODE0       0x2008
#define EMAC3_TxMODE1       0x200c
#define EMAC3_RxMODE        0x2010
#define EMAC3_INTR_STAT     0x2014
#define EMAC3_INTR_ENABLE   0x2018
#define EMAC3_ADDR_HI       0x201c
#define EMAC3_ADDR_LO       0x2020
#define EMAC3_INTER_FRAME_GAP 0x2058
#define EMAC3_STA_CTRL      0x205c
#define EMAC3_TX_THRESHOLD  0x2060
#define EMAC3_RX_WATERMARK  0x2064

#define E3_SOFT_RESET       0x20000000
#define E3_TXMAC_ENABLE     0x10000000
#define E3_RXMAC_ENABLE     0x08000000
#define E3_TX_GNP_0         0x80000000
#define E3_PHY_OP_COMP      0x8000
#define E3_PHY_READ         0x1000
#define E3_PHY_WRITE        0x2000
#define E3_PHY_ADDR_MASK    0x1f    /* and the register's */
#define E3_PHY_ADDR_SHIFT   5
#define E3_PHY_DATA_SHIFT   16

/* EMAC3 settings for the loopback test */
#define E3_INTR_CLEAR_MASK  0x03ff03fb
#define E3_TEST_MODE1       0x99640000
#define E3_TEST_RXMODE      0xff000000
#define E3_TX_LOW_REQ_SHIFT 27
#define E3_TX_URG_REQ_SHIFT 16
#define E3_TX_THRESH_SHIFT  27
#define E3_RX_LO_WATER_SHIFT 23
#define E3_RX_HI_WATER_SHIFT 7

/* PHY */
#define PHY_ADDR            1
#define PHY_BMCR            0
#define BMCR_RESET          0x8000
#define BMCR_LOOPBACK       0x4000
#define BMCR_100M           0x2000
#define BMCR_DUPLEX         0x0100

/* buffer descriptors */
#define SMAP_BD_MAX_ENTRY   64
#define SMAP_BD_TX_READY    0x8000
#define SMAP_BD_TX_GENFCS   0x0200
#define SMAP_BD_TX_GENPAD   0x0100
#define SMAP_BD_RX_EMPTY    0x8000

/* Two MAC addresses, type or length, and payload. The controller adds the FCS. */
#define TEST_FRAME_SIZE     (2 * ETH_ALEN + 2 + 1500)
#define TXFIFO_WR_PTR_MASK  0xffc   /* word-aligned byte offset */

struct smap_bd {
	unsigned short ctrl_stat;
	unsigned short reserved;
	unsigned short length;      /* frame length in bytes */
	unsigned short pointer;     /* frame address in SMAP memory */
};

/* the descriptor tables and the start of the transmit buffer, in the memory
   of the SMAP */
#define SMAP_BD_TX_BASE     0x3000
#define SMAP_BD_RX_BASE     0x3200
#define SMAP_TXBUF_BASE     0x1000

volatile struct smap_bd *smap_txbd = (volatile struct smap_bd *)(SMAP_BASE + SMAP_BD_TX_BASE);
volatile struct smap_bd *smap_rxbd = (volatile struct smap_bd *)(SMAP_BASE + SMAP_BD_RX_BASE);
unsigned short smap_txbuf = SMAP_TXBUF_BASE;

/* The registers are reached in kernel mode with interrupts off: the CP0
   Status to switch to around each access, and the one to return to. */
static unsigned int smap_status;
static unsigned int smap_kstatus;

static unsigned char smap_read8(int off)
{
	unsigned char v;

	cpu_set_status(smap_kstatus);
	v = *(volatile unsigned char *)(SMAP_BASE + off);
	cpu_set_status(smap_status);
	return v;
}

static void smap_write8(int off, unsigned char v)
{
	cpu_set_status(smap_kstatus);
	*(volatile unsigned char *)(SMAP_BASE + off) = v;
	cpu_set_status(smap_status);
}

static unsigned short smap_read16(int off)
{
	unsigned short v;

	cpu_set_status(smap_kstatus);
	v = *(volatile unsigned short *)(SMAP_BASE + off);
	cpu_set_status(smap_status);
	return v;
}

void smap_write16(int off, unsigned short v)
{
	cpu_set_status(smap_kstatus);
	*(volatile unsigned short *)(SMAP_BASE + off) = v;
	cpu_set_status(smap_status);
}

static void smap_write32(int off, unsigned int v)
{
	cpu_set_status(smap_kstatus);
	*(volatile unsigned int *)(SMAP_BASE + off) = v;
	cpu_set_status(smap_status);
}

static unsigned int smap_emac3_read(int off)
{
	unsigned int hi;

	hi = smap_read16(off);
	return hi << 16 | smap_read16(off + 2);
}

static void smap_emac3_write(int off, unsigned int v)
{
	smap_write16(off, v >> 16);
	smap_write16(off + 2, v & 0xffff);
}

static int smap_phy_read(unsigned int phy, unsigned int reg)
{
	int i;
	unsigned int v;

	for (i = SMAP_LOOP_COUNT; i; i--) {
		v = smap_emac3_read(EMAC3_STA_CTRL);
		if (v & E3_PHY_OP_COMP) {
			break;
		}
	}
	if (i == 0) {
		dbg_printf("smap: read phy: busy\n");
		return -1;
	}
	smap_emac3_write(EMAC3_STA_CTRL,
	    (phy & E3_PHY_ADDR_MASK) << E3_PHY_ADDR_SHIFT | (reg & E3_PHY_ADDR_MASK) | E3_PHY_READ);
	for (i = SMAP_LOOP_COUNT; i; i--) {
		v = smap_emac3_read(EMAC3_STA_CTRL);
		if (v & E3_PHY_OP_COMP) {
			break;
		}
	}
	if (i == 0) {
		dbg_printf("smap: read phy: write address busy, val = %x\n", v);
		return -1;
	}
	return smap_emac3_read(EMAC3_STA_CTRL) >> E3_PHY_DATA_SHIFT;
}

int smap_phy_write(unsigned int phy, unsigned int reg, unsigned short data)
{
	int i;
	unsigned int v;

	for (i = SMAP_LOOP_COUNT; i; i--) {
		if (smap_emac3_read(EMAC3_STA_CTRL) & E3_PHY_OP_COMP) {
			break;
		}
	}
	if (i == 0) {
		dbg_printf("smap: write phy: busy\n");
		return -1;
	}
	v = data << E3_PHY_DATA_SHIFT | E3_PHY_WRITE | (phy & E3_PHY_ADDR_MASK) << E3_PHY_ADDR_SHIFT
	    | (reg & E3_PHY_ADDR_MASK);
	smap_emac3_write(EMAC3_STA_CTRL, v);
	for (i = SMAP_LOOP_COUNT; i; i--) {
		v = smap_emac3_read(EMAC3_STA_CTRL);
		if (v & E3_PHY_OP_COMP) {
			break;
		}
	}
	if (i == 0) {
		dbg_printf("smap: write phy: write data busy, val = %x\n", v);
		return -1;
	}
	return 0;
}

static int smap_fifo_reset(void)
{
	int i;
	int error;

	error = 0;
	smap_write8(SMAP_TXFIFO_CTRL, TXFIFO_RESET);
	smap_write8(SMAP_RXFIFO_CTRL, RXFIFO_RESET);
	for (i = SMAP_LOOP_COUNT; i; i--) {
		if (!(smap_read8(SMAP_TXFIFO_CTRL) & TXFIFO_RESET)) {
			break;
		}
	}
	if (i == 0) {
		error = -1;
		dbg_printf("smap: Txfifo reset is in progress\n");
	}
	for (i = SMAP_LOOP_COUNT; i; i--) {
		if (!(smap_read8(SMAP_RXFIFO_CTRL) & RXFIFO_RESET)) {
			break;
		}
	}
	if (i == 0) {
		error = -2;
		dbg_printf("smap: Rxfifo reset is in progress\n");
	}
	return error;
}

static void smap_intr_init(void)
{
	smap_write16(SPD_R_INTR_ENA, smap_read16(SPD_R_INTR_ENA) & ~SMAP_INTR_BITS);
	smap_write16(SMAP_INTR_CLR, SMAP_INTR_CLR_BITS);
	smap_write8(SMAP_BD_MODE, 0);
}

static int smap_emac3_reset(void)
{
	int i;
	unsigned int v;

	v = 0; /* redundant as written */
	smap_emac3_write(EMAC3_MODE0, E3_SOFT_RESET);
	for (i = SMAP_POLL_TRIES; i; i--) {
		v = smap_emac3_read(EMAC3_MODE0);
		if (!(v & E3_SOFT_RESET)) {
			break;
		}
		delay(SMAP_POLL_DELAY);
	}
	if (i == 0) {
		dbg_printf("smap: emac3 reset is in progress,reg(0x%08x)\n", v);
		return -1;
	}
	return 0;
}

static void smap_emac3_init(unsigned char *mac)
{
	smap_emac3_write(EMAC3_INTR_ENABLE, 0);
	smap_emac3_write(EMAC3_INTR_STAT, E3_INTR_CLEAR_MASK);
	smap_emac3_write(EMAC3_MODE1, E3_TEST_MODE1);
	smap_emac3_write(EMAC3_ADDR_HI, mac[0] << 8 | mac[1]);
	smap_emac3_write(EMAC3_ADDR_LO, mac[2] << 24 | mac[3] << 16 | mac[4] << 8 | mac[5]);
	smap_emac3_write(EMAC3_INTER_FRAME_GAP, 4);
	smap_emac3_write(EMAC3_RxMODE, E3_TEST_RXMODE);
	smap_emac3_write(EMAC3_TxMODE1, (7 << E3_TX_LOW_REQ_SHIFT) | (15 << E3_TX_URG_REQ_SHIFT));
	smap_emac3_write(EMAC3_TX_THRESHOLD, 12 << E3_TX_THRESH_SHIFT);
	smap_emac3_write(EMAC3_RX_WATERMARK, (16 << E3_RX_LO_WATER_SHIFT) | (128 << E3_RX_HI_WATER_SHIFT));
}

static int smap_phy_reset(void)
{
	int i;
	unsigned short v;

	v = 0; /* redundant as written */
	smap_phy_write(PHY_ADDR, PHY_BMCR, BMCR_RESET);
	delay(PHY_RESET_DELAY);
	for (i = SMAP_LOOP_COUNT; i; i--) {
		v = smap_phy_read(PHY_ADDR, PHY_BMCR);
		if (!(v & BMCR_RESET)) {
			break;
		}
		delay(PHY_RESET_DELAY);
	}
	if (i == 0) {
		dbg_printf("smap: PHY reset not complete(BMCR=0x%x)\n", v);
		return -1;
	}
	return 0;
}

static void smap_phy_loopback(void)
{
	smap_phy_write(PHY_ADDR, PHY_BMCR, BMCR_LOOPBACK | BMCR_100M | BMCR_DUPLEX);
	delay(SMAP_POLL_DELAY);
}

static void smap_emac3_enable(void)
{
	smap_emac3_write(EMAC3_MODE0, E3_TXMAC_ENABLE | E3_RXMAC_ENABLE);
}

static void smap_txbd_init(void)
{
	volatile struct smap_bd *bd = smap_txbd;
	int i;

	cpu_set_status(smap_kstatus);
	for (i = 0; i < SMAP_BD_MAX_ENTRY; i++, bd++) {
		bd->ctrl_stat = 0;
		bd->reserved = 0;
		bd->length = 0;
		bd->pointer = 0;
	}
	cpu_set_status(smap_status);
}

static void smap_rxbd_init(void)
{
	volatile struct smap_bd *bd = smap_rxbd;
	int i;

	cpu_set_status(smap_kstatus);
	for (i = 0; i < SMAP_BD_MAX_ENTRY; i++, bd++) {
		bd->ctrl_stat = SMAP_BD_RX_EMPTY;
		bd->reserved = 0;
		bd->length = 0;
		bd->pointer = 0;
	}
	cpu_set_status(smap_status);
}

/* Checks transmit and receive completion without comparing the frame data. */
int smap_loopback_test(void)
{
	volatile struct smap_bd *bd = smap_txbd;
	int i;
	unsigned short stat;

	stat = 0; /* redundant as written */
	smap_write16(SMAP_TXFIFO_WR_PTR, smap_txbuf & TXFIFO_WR_PTR_MASK);
	for (i = 0; i < TEST_FRAME_SIZE; i += 4) {
		smap_write32(SMAP_TXFIFO_DATA, i);
	}
	smap_write16(SMAP_INTR_CLR, SMAP_INTR_CLR_BITS);
	cpu_set_status(smap_kstatus);
	bd->length = TEST_FRAME_SIZE;
	bd->pointer = smap_txbuf;
	bd->ctrl_stat = SMAP_BD_TX_READY | SMAP_BD_TX_GENFCS | SMAP_BD_TX_GENPAD;
	cpu_set_status(smap_status);
	smap_emac3_write(EMAC3_TxMODE0, E3_TX_GNP_0);
	for (i = SMAP_POLL_TRIES; i; i--) {
		stat = smap_read16(SPD_R_INTR_STAT);
		if ((stat & SMAP_INTR_DONE) == SMAP_INTR_DONE) {
			break;
		}
		delay(SMAP_POLL_DELAY);
	}
	if (i == 0) {
		dbg_printf("smap: intr status(0x%04x) error\n", stat);
		return -1;
	}
	return 0;
}

/* Returns -1 for a FIFO reset timeout, -2 for EMAC3, -3 for the PHY
   and -4 for a frame timeout. */
int smap_test(void)
{
	unsigned char mac[ETH_ALEN];
	int i;

	smap_status = cpu_get_status();
	smap_kstatus = smap_status & ~SR_KERNEL_DI;
	if (smap_fifo_reset() < 0) {
		return -1;
	}
	if (smap_emac3_reset() < 0) {
		return -2;
	}
	smap_intr_init();
	for (i = 0; i < ETH_ALEN; i++) {
		mac[i] = 0;
	}
	smap_emac3_init(mac);
	if (smap_phy_reset() < 0) {
		return -3;
	}
	smap_phy_loopback();
	smap_emac3_enable();
	smap_txbd_init();
	smap_rxbd_init();
	if (smap_loopback_test() < 0) {
		return -4;
	}
	smap_emac3_reset();
	return 0;
}
