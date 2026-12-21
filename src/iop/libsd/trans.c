/* libsd: the reset of the SPU2 and the transfers between the IOP and sound
   memory, by DMA and by the CPU. */

#include <kernel.h>
#include <dmacman.h>
#include <stdarg.h>
#include "sdpriv.h"

/* the number of tries before a wait for the SPU2 gives up */
#define WAIT_TRIES      0xf00

#define DMA_BLOCK_WORDS (SD_DMA_BLOCK_BYTES / 4)
#define DMA_BLOCKS(size) ((size) / SD_DMA_BLOCK_BYTES + ((size) % SD_DMA_BLOCK_BYTES > 0))
#define BLOCK_LENGTH_ALIGN 1024
#define BLOCK_POSITION(half, addr) (((half) << 24) | ((addr) & 0xffffff))
#define PORT_CHUNK_BYTES 64
#define TRANSFER_WAIT_TRIES 0x1000000

volatile u_short *Spu2Regs = (volatile u_short *)SPU2_BASE;
static volatile u_int *DmaPcr = (volatile u_int *)IOP_DPCR;
static volatile u_int *SpuDelay = (volatile u_int *)SSBUS_SPU_DELAY;
u_int VoiceTransAddr[2] = { 0, 0 };
int VoiceTransIoMode[2] = { 0, 0 };
volatile int VoiceTransStatus[2] = { 1, 1 };
static int DmaDir = 0;
static u_int DmaAddr = 0;
static int DmaBlocks = 0;

/* the block transfer of each core: the half of the buffer it is in, the
   buffer and the size of a half */
static volatile int BlockTransBuff[2];
static volatile u_int BlockTransAddr[2];
static volatile int BlockTransSize[2];

/* Resets the SPU2: both cores off and on again with their master volumes at
   zero; once their status clears, every voice is keyed off and its pitch
   modulation and noise turned off. */
int ResetSpu2(int flag)
{
	u_int count;

	SPU2_REG(SD_R_SPDIF_OUT) = 0;
	WaitSpu2(2);
	SPU2_REG(SD_R_SPDIF_OUT) = 0x8000;
	WaitSpu2(1);
	*DmaPcr |= 0xb0000;                 /* DMA channel 4 on, priority 3 */
	SD_VOL_REG(0, SD_R_MVOLL) = 0;
	SD_VOL_REG(0, SD_R_MVOLR) = 0;
	SD_VOL_REG(1, SD_R_MVOLL) = 0;
	SD_VOL_REG(1, SD_R_MVOLR) = 0;
	SD_CORE_REG(0, SD_R_ADMAS) = 0;
	SD_CORE_REG(1, SD_R_ADMAS) = 0;
	SD_CORE_REG(0, SD_R_ATTR) = 0;
	SD_CORE_REG(1, SD_R_ATTR) = 0;
	WaitSpu2(1);
	SD_CORE_REG(0, SD_R_ATTR) = SD_ATTR_ON;
	SD_CORE_REG(1, SD_R_ATTR) = SD_ATTR_ON;
	SD_VOL_REG(0, SD_R_MVOLL) = 0;
	SD_VOL_REG(0, SD_R_MVOLR) = 0;
	SD_VOL_REG(1, SD_R_MVOLL) = 0;
	SD_VOL_REG(1, SD_R_MVOLR) = 0;

	count = 0;
	while (
	    (SD_CORE_REG(0, SD_R_STATX) & SD_STATX_RESET_MASK) || (SD_CORE_REG(1, SD_R_STATX) & SD_STATX_RESET_MASK)) {
		if (++count > WAIT_TRIES) {
			printf("SPU:T/O [%s]\n", "wait (reset)");
			break;
		}
		WaitSpu2(1);
	}

	SD_CORE_REG(0, SD_R_KOFF) = 0xffff;
	SD_CORE_REG(0, SD_R_KOFF + 2) = 0xff;
	SD_CORE_REG(1, SD_R_KOFF) = 0xffff;
	SD_CORE_REG(1, SD_R_KOFF + 2) = 0xff;
	SD_CORE_REG(0, SD_R_PMON) = 0;
	SD_CORE_REG(0, SD_R_PMON + 2) = 0;
	SD_CORE_REG(1, SD_R_PMON) = 0;
	SD_CORE_REG(1, SD_R_PMON + 2) = 0;
	SD_CORE_REG(0, SD_R_NON) = 0;
	SD_CORE_REG(0, SD_R_NON + 2) = 0;
	SD_CORE_REG(1, SD_R_NON) = 0;
	SD_CORE_REG(1, SD_R_NON + 2) = 0;
	return 0;
}

/* Sets the pair of registers of core at reg, in halfwords, to addr, an offset
   in the effect area in units of 8 bytes. */
void SetEffectAddr(int core, int reg, u_int addr)
{
	Spu2Regs[(core << SD_CORE_HSHIFT) + reg] = (addr << 2) >> 16;
	Spu2Regs[(core << SD_CORE_HSHIFT) + reg + 1] = addr << 2;
}

/* The direction of the DMA channel of core, in the delay register of its bus. */
static void SetDmaWrite(int core)
{
	SpuDelay[core << 8] = (SpuDelay[core << 8] & 0xf0ffffff) | 0x20000000;
}

static void SetDmaRead(int core)
{
	SpuDelay[core << 8] = (SpuDelay[core << 8] & 0xf0ffffff) | 0x22000000;
}

/* Spins for a moment; n is not used. */
static void Delay(int n)
{
	volatile int i, x;

	x = 13;
	for (i = 0; i < 120; i++)
		x *= 13;
}

/* Waits about n samples of the SPU2 (21 microseconds each), by sleeping, or by
   spinning inside an interrupt. */
void WaitSpu2(int n)
{
	int i;

	if (QueryIntrContext()) {
		for (i = 0; i < n; i++)
			Delay(1);
	} else {
		DelayThread(n * 21);
	}
}

/* Controls the DMA channel of a core; cmd is a DMA_* command with the core in
   bits 4 and up. */
int DmaCtrl(int cmd, ...)
{
	va_list ap;
	int core;
	int ch;
	volatile u_int *chcr;
	int ret;
	u_short attr;
	u_int arg;

	core = cmd >> 4;
	ch = core * SD_DMA_WSTRIDE;
	chcr = &SD_DMA_CHCR(core);
	ret = 0;
	va_start(ap, cmd);
	switch (cmd & 0xf) {
	case DMA_CHECK:
		attr = SD_REGS(core, SD_R_ATTR);
		if (attr & SD_ATTR_DMA_MASK)
			ret = -1;
		else if (*chcr & DMAC_CHCR_TR)
			ret = -1;
		break;
	case DMA_SET_ADDR:
		arg = va_arg(ap, u_int);
		VoiceTransAddr[core] = arg;
		SD_REGS(core, SD_R_TSA + 2) = VoiceTransAddr[core];
		SD_REGS(core, SD_R_TSA) = VoiceTransAddr[core] >> 16;
		break;
	case DMA_SETUP_WRITE:
		attr = SD_REGS(core, SD_R_ATTR);
		DmaDir = 0;
		if ((attr & SD_ATTR_DMA_MASK) || (*chcr & DMAC_CHCR_TR)) {
			ret = -1;
		} else {
			ret = 0;
			SD_REGS(core, SD_R_ATTR) = (attr & ~SD_ATTR_DMA_MASK) | SD_ATTR_DMA_WRITE;
		}
		break;
	case DMA_SETUP_READ:
		attr = SD_REGS(core, SD_R_ATTR);
		DmaDir = 1;
		if ((attr & SD_ATTR_DMA_MASK) || (*chcr & DMAC_CHCR_TR)) {
			ret = -1;
		} else {
			ret = 0;
			SD_REGS(core, SD_R_ATTR) = attr | SD_ATTR_DMA_READ;
		}
		break;
	case DMA_START:
		if (DmaDir == 1)
			SetDmaRead(core);
		else
			SetDmaWrite(core);
		arg = va_arg(ap, u_int);
		DmaAddr = arg;
		arg = va_arg(ap, u_int);
		DmaBlocks = DMA_BLOCKS(arg);
		SD_DMA_MADR_W(ch) = DmaAddr;
		SD_DMA_BCR_SIZE_W(ch) = DMA_BLOCK_WORDS;
		SD_DMA_BCR_COUNT_W(ch) = DmaBlocks;
		if (DmaDir == 1)
			*chcr = DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
		else
			*chcr = DMAC_CHCR_TR | DMAC_CHCR_BLOCK | DMAC_FROM_MEM;
		ret = DmaBlocks << SD_DMA_BLOCK_SHIFT;
		break;
	}
	va_end(ap);
	return ret;
}

/* Writes size bytes from iopaddr to sound memory through the port of core, 64
   bytes at a time. */
static int VoiceTransIoWrite(u_char *iopaddr, u_int size, int core)
{
	u_short *data = (u_short *)iopaddr;
	int cofs;
	u_short attr;
	int n;
	int i;
	u_int count;

	if (DmaCtrl((core << 4) | DMA_CHECK) != 0)
		return -1;
	SD_REGS(core, SD_R_TSA + 2) = VoiceTransAddr[core];
	SD_REGS(core, SD_R_TSA) = VoiceTransAddr[core] >> 16;
	cofs = core << SD_CORE_HSHIFT;
	while (size != 0) {
		n = (size > PORT_CHUNK_BYTES) ? PORT_CHUNK_BYTES : size;
		for (i = 0; i < n; i += 2)
			SD_CORE_REG_AT(cofs, SD_R_XFER_DATA) = *data++;
		attr = SD_CORE_REG_AT(cofs, SD_R_ATTR);
		SD_CORE_REG_AT(cofs, SD_R_ATTR) = (attr & ~SD_ATTR_DMA_MASK) | SD_ATTR_DMA_IO;
		count = 0;
		while (SD_CORE_REG_AT(cofs, SD_R_STATX) & SD_STATX_WRDY_M) {
			if (++count > WAIT_TRIES) {
				printf("SPU:T/O [%s]\n", "wait (wrdy H -> L)");
				break;
			}
			WaitSpu2(1);
		}
		size -= n;
	}
	attr = SD_CORE_REG_AT(cofs, SD_R_ATTR);
	SD_CORE_REG_AT(cofs, SD_R_ATTR) = attr & ~SD_ATTR_DMA_MASK;
	VoiceTransStatus[core] = 1;
	return 0;
}

/* The interrupt of the end of a DMA transfer of a core: a voice transfer ends,
   a block transfer stops or, looping, goes on with the other half. */
int TransInterrupt(void *data)
{
	IntrData *intr = data;
	int mode;
	int write;
	int core;
	int i;
	u_int count;
	int cofs;
	int dofs;

	mode = intr->mode;
	if (mode & INTR_READ)
		write = 0;
	else
		write = 1;
	core = mode & 0xff;
	if ((mode & INTR_BLOCK) == 0) {
		i = 0;
		while (!(SD_CORE_REG(core, SD_R_STATX) & SD_STATX_DREQ)) {
			if (++i > TRANSFER_WAIT_TRIES) {
				printf("SPU:T/O [%s]\n", "wait (SPU2_STATX_DREQ)");
				break;
			}
		}
		SD_REGS(core, SD_R_ATTR) &= ~SD_ATTR_DMA_MASK;
		count = 0;
		while (SD_REGS(core, SD_R_ATTR) & SD_ATTR_DMA_MASK) {
			if (++count > WAIT_TRIES)
				break;
		}
		iSetEventFlag(TransEventFlag[core], 1);
		if (TransIntrHandlers[core] != NULL) {
			VoiceTransStatus[core] = 1;
			TransIntrHandlers[core](core, intr->arg);
		} else if (TransCallback[core] != NULL) {
			VoiceTransStatus[core] = 1;
			TransCallback[core]();
		} else {
			VoiceTransComplete[core] = 1;
		}
	} else {
		cofs = core << SD_CORE_HSHIFT;
		dofs = core * SD_DMA_HSTRIDE;
		if ((mode & INTR_LOOP) == 0) {
			if (core == 1 && (SPU2_REG(SD_R_SPDIF_OUT) & SD_SPDIF_C1_OUT))
				SPU2_REG(SD_R_SPDIF_OUT) &= ~SD_SPDIF_MIX;
			SD_CORE_REG_AT(cofs, SD_R_ATTR) &= ~SD_ATTR_DMA_MASK;
			SD_CORE_REG_AT(cofs, SD_R_ADMAS) = 0;
			if (core == 1 && (SPU2_REG(SD_R_SPDIF_OUT) & SD_SPDIF_C1_OUT))
				SPU2_REG(SD_R_SPDIF_OUT) &= ~(SD_SPDIF_MIX | SD_SPDIF_C1_OUT);
		} else {
			BlockTransBuff[core] = 1 - BlockTransBuff[core];
			SD_DMA_MADR_AT(dofs) = BlockTransAddr[core] + BlockTransBuff[core] * BlockTransSize[core];
			SD_DMA_BCR_COUNT(core) = DMA_BLOCKS(BlockTransSize[core]);
			SD_DMA_CHCR_AT(dofs) = write | DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
		}
		if (TransIntrHandlers[core] != NULL)
			TransIntrHandlers[core](core, intr->arg);
		else if (TransCallback[core] != NULL)
			TransCallback[core]();
	}
	if (!write)
		FlushDcache();
	return 1;
}

/* Stops the block transfer of channel. Returns the half of the buffer it was
   in, in the top byte, and the address it had reached, or -1. */
int BlockTransStop(int channel)
{
	int core;
	int cofs;
	int dofs;
	u_int addr;

	core = channel & 1;
	cofs = core << SD_CORE_HSHIFT;
	dofs = core * SD_DMA_HSTRIDE;
	if (((SD_CORE_REG(core, SD_R_ADMAS) >> core) & 1) == 0)
		return -1;
	if (core == 1 && (SPU2_REG(SD_R_SPDIF_OUT) & SD_SPDIF_C1_OUT))
		SPU2_REG(SD_R_SPDIF_OUT) &= ~SD_SPDIF_MIX;
	addr = SD_DMA_MADR(core);
	SD_DMA_CHCR_AT(dofs) &= ~DMAC_CHCR_TR;
	SD_CORE_REG_AT(cofs, SD_R_ATTR) &= ~SD_ATTR_DMA_MASK;
	SD_CORE_REG_AT(cofs, SD_R_ADMAS) = 0;
	if (core == 1 && (SPU2_REG(SD_R_SPDIF_OUT) & SD_SPDIF_C1_OUT))
		SPU2_REG(SD_R_SPDIF_OUT) &= ~(SD_SPDIF_MIX | SD_SPDIF_C1_OUT);
	return BLOCK_POSITION(BlockTransBuff[core], addr);
}

u_int BlockTransStatus(int channel)
{
	u_int addr;

	addr = 0;
	if ((SD_CORE_REG(channel, SD_R_ADMAS) >> channel) & 1)
		addr = SD_DMA_MADR(channel);
	return BLOCK_POSITION(BlockTransBuff[channel], addr);
}

/* A block transfer to the sound input of a core that starts at startaddr in
   the buffer. */
int BlockTransWriteFrom(u_char *iopaddr, u_int size, int channel, u_int mode, u_char *startaddr)
{
	int core;
	int cofs;
	int dofs;
	u_short attr;
	u_short bits;
	int offset;
	int rest;

	core = channel & 1;
	attr = SD_CORE_REG(core, SD_R_ATTR);
	cofs = core << SD_CORE_HSHIFT;
	dofs = core * SD_DMA_HSTRIDE;
	if (attr & SD_ATTR_DMA_MASK)
		return -1;
	if (SD_DMA_CHCR_AT(dofs) & DMAC_CHCR_TR)
		return -1;
	if (startaddr == NULL)
		startaddr = iopaddr;
	offset = startaddr - iopaddr;
	BlockTransAddr[core] = (u_int)iopaddr;
	BlockTransBuff[core] = 0;
	BlockTransSize[core] = size;
	if (offset >= size) {
		if ((mode & SD_BLOCK_LOOP) == 0)
			return -1;
		BlockTransBuff[core]++;
		offset -= size;
	}
	rest = size - offset;
	if (rest % BLOCK_LENGTH_ALIGN > 0) {
		rest = (rest / BLOCK_LENGTH_ALIGN + 1) * BLOCK_LENGTH_ALIGN;
		startaddr = iopaddr + (BlockTransBuff[core] * size + (size - rest));
	}
	if ((channel & SD_BLOCK_C1_OUT) && core == 1)
		SPU2_REG(SD_R_SPDIF_OUT) |= SD_SPDIF_C1_OUT;
	attr = SD_CORE_REG_AT(cofs, SD_R_ATTR);
	SD_CORE_REG_AT(cofs, SD_R_ATTR) = attr & ~SD_ATTR_DMA_MASK;
	SD_CORE_REG_AT(cofs, SD_R_TSA) = 0;
	SD_CORE_REG_AT(cofs, SD_R_TSA + 2) = 0;
	if (mode & SD_BLOCK_BOTH)
		SD_CORE_REG_AT(cofs, SD_R_ADMAS) = 3;
	else
		SD_CORE_REG_AT(cofs, SD_R_ADMAS) = 1 << core;
	SetDmaWrite(core);
	SD_DMA_MADR_AT(dofs) = (u_int)startaddr;
	SD_DMA_BCR_SIZE_AT(dofs) = DMA_BLOCK_WORDS;
	SD_DMA_BCR_COUNT_AT(dofs) = DMA_BLOCKS(rest);
	if ((channel & SD_BLOCK_C1_OUT) && core == 1) {
		bits = channel & SD_BLOCK_MEM_DRY;
		if (channel & SD_BLOCK_MEM_WET)
			bits |= SD_BLOCK_MEM_WET;
		SPU2_REG(SD_R_SPDIF_OUT) |= bits;
	}
	SD_DMA_CHCR_AT(dofs) = DMAC_CHCR_TR | DMAC_CHCR_BLOCK | DMAC_FROM_MEM;
	return size;
}

/* A block transfer to the sound input of a core. */
int BlockTransWrite(u_char *iopaddr, u_int size, int channel, u_int mode)
{
	int core;
	int cofs;
	int dofs;
	u_short attr;
	u_short bits;

	core = channel & 1;
	attr = SD_CORE_REG(core, SD_R_ATTR);
	cofs = core << SD_CORE_HSHIFT;
	dofs = core * SD_DMA_HSTRIDE;
	if (attr & SD_ATTR_DMA_MASK)
		return -1;
	if (SD_DMA_CHCR_AT(dofs) & DMAC_CHCR_TR)
		return -1;
	BlockTransAddr[core] = (u_int)iopaddr;
	BlockTransBuff[core] = 0;
	BlockTransSize[core] = size;
	if ((channel & SD_BLOCK_C1_OUT) && core == 1)
		SPU2_REG(SD_R_SPDIF_OUT) |= SD_SPDIF_C1_OUT;
	attr = SD_CORE_REG_AT(cofs, SD_R_ATTR);
	SD_CORE_REG_AT(cofs, SD_R_ATTR) = attr & ~SD_ATTR_DMA_MASK;
	SD_CORE_REG_AT(cofs, SD_R_TSA) = 0;
	SD_CORE_REG_AT(cofs, SD_R_TSA + 2) = 0;
	if (mode & SD_BLOCK_BOTH)
		SD_CORE_REG_AT(cofs, SD_R_ADMAS) = 3;
	else
		SD_CORE_REG_AT(cofs, SD_R_ADMAS) = 1 << core;
	SetDmaWrite(core);
	SD_DMA_MADR_AT(dofs) = (u_int)iopaddr;
	SD_DMA_BCR_SIZE_AT(dofs) = DMA_BLOCK_WORDS;
	SD_DMA_BCR_COUNT_AT(dofs) = DMA_BLOCKS(BlockTransSize[core]);
	if ((channel & SD_BLOCK_C1_OUT) && core == 1) {
		bits = channel & SD_BLOCK_MEM_DRY;
		if (channel & SD_BLOCK_MEM_WET)
			bits |= SD_BLOCK_MEM_WET;
		SPU2_REG(SD_R_SPDIF_OUT) |= bits;
	}
	SD_DMA_CHCR_AT(dofs) = DMAC_CHCR_TR | DMAC_CHCR_BLOCK | DMAC_FROM_MEM;
	return size;
}

/* A block transfer from the sound output of a core; bits 8 to 11 of mode
   select the output, bits 12 to 15 go to SD_R_XFER_CTRL. */
int BlockTransRead(u_char *iopaddr, u_int size, int channel, u_int mode)
{
	int core;
	int dofs;
	u_short attr;

	core = channel & 1;
	attr = SD_CORE_REG(core, SD_R_ATTR);
	dofs = core * SD_DMA_HSTRIDE;
	if (attr & SD_ATTR_DMA_MASK)
		return -1;
	if (SD_DMA_CHCR_AT(dofs) & DMAC_CHCR_TR)
		return -1;
	BlockTransAddr[core] = (u_int)iopaddr;
	BlockTransBuff[core] = 0;
	BlockTransSize[core] = size;
	attr = SD_CORE_REG(core, SD_R_ATTR);
	SD_CORE_REG(core, SD_R_ATTR) = attr & ~SD_ATTR_DMA_MASK;
	SD_CORE_REG(core, SD_R_TSA) = 0;
	SD_CORE_REG(core, SD_R_TSA + 2) = ((mode & 0xf00) << 1) + 0x400;
	SD_CORE_REG(core, SD_R_XFER_CTRL) = (mode & 0xf000) >> 11;
	WaitSpu2(3);
	SD_CORE_REG(core, SD_R_ADMAS) = 4;
	SetDmaRead(core);
	SD_DMA_MADR_AT(dofs) = (u_int)iopaddr;
	SD_DMA_BCR_SIZE(core) = DMA_BLOCK_WORDS;
	SD_DMA_BCR_COUNT(core) = DMA_BLOCKS(BlockTransSize[core]);
	SD_DMA_CHCR_AT(dofs) = DMAC_CHCR_TR | DMAC_CHCR_BLOCK;
	return size;
}

/* Starts the transfer of a voice's waveform to sound memory, by DMA or by the
   CPU. */
int VoiceTransWrite(int core, u_char *iopaddr, u_int size)
{
	if (VoiceTransIoMode[core] == 0) {
		if (DmaCtrl((core << 4) | DMA_CHECK) != 0)
			return -1;
		DmaCtrl((core << 4) | DMA_SET_ADDR, VoiceTransAddr[core]);
		DmaCtrl((core << 4) | DMA_SETUP_WRITE);
		size = DmaCtrl((core << 4) | DMA_START, iopaddr, size);
	} else {
		if (VoiceTransIoWrite(iopaddr, size, core) != 0)
			return -1;
	}
	return size;
}

int VoiceTransRead(int core, u_char *iopaddr, u_int size)
{
	if (DmaCtrl((core << 4) | DMA_CHECK) != 0)
		return -1;
	DmaCtrl((core << 4) | DMA_SET_ADDR, VoiceTransAddr[core]);
	DmaCtrl((core << 4) | DMA_SETUP_READ);
	DmaCtrl((core << 4) | DMA_START, iopaddr, size);
	return size;
}
