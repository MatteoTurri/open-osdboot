/* libsd: the parameters, switches and addresses of the cores and voices, and
   the batches of them. */

#include <kernel.h>
#include <sif.h>
#include "sdpriv.h"

u_int BatchData;

/* Copies size bytes from iop_addr to ee_addr on the EE and waits for the end. */
static int SifDmaBatch(u_int ee_addr, void *iop_addr, u_int size)
{
	sceSifDmaData dma;
	int state;
	u_int id;

	dma.addr = ee_addr;
	dma.data = (u_int)iop_addr;
	dma.size = size;
	dma.mode = 0;
	CpuSuspendIntr(&state);
	id = sceSifSetDma(&dma, 1);
	CpuResumeIntr(state);
	while (sceSifDmaStat(id) >= 0)
		;
	if (id == 0)
		return -1;
	return 0;
}

/* Runs num commands; the result of each goes to rets unless it is NULL.
   Returns the number run, or -1 minus the index of an unknown one. */
int sceSdProcBatch(sceSdBatch *batch, u_int *rets, u_int num)
{
	u_int i;
	u_int ret;

	for (i = 0; i < num; i++) {
		ret = 0;
		switch (batch[i].func) {
		case SD_BSET_PARAM:
			sceSdSetParam(batch[i].entry, batch[i].value);
			break;
		case SD_BGET_PARAM:
			ret = sceSdGetParam(batch[i].entry);
			break;
		case SD_BSET_SWITCH:
			sceSdSetSwitch(batch[i].entry, batch[i].value);
			break;
		case SD_BGET_SWITCH:
			ret = sceSdGetSwitch(batch[i].entry);
			break;
		case SD_BSET_ADDR:
			sceSdSetAddr(batch[i].entry, batch[i].value);
			break;
		case SD_BGET_ADDR:
			ret = sceSdGetAddr(batch[i].entry);
			break;
		case SD_BSET_CORE:
			sceSdSetCoreAttr(batch[i].entry, batch[i].value);
			break;
		case SD_BGET_CORE:
			ret = sceSdGetCoreAttr(batch[i].entry);
			break;
		case SD_WRITE_IOP:
			*(u_int *)batch[i].value = batch[i].entry;
			break;
		case SD_WRITE_EE:
			BatchData = batch[i].entry;
			SifDmaBatch(batch[i].value, &BatchData, sizeof(BatchData));
			break;
		case SD_RETURN_EE:
			SifDmaBatch(batch[i].value, rets, batch[i].entry);
			break;
		default:
			return -(i + 1);
		}
		if (rets != NULL)
			rets[i] = ret;
	}
	return i;
}

/* voice 31 in the entry of an address, in the first word of a command
   (entry << 16 | func) */
#define ALL_VOICES_W    (0x7e << 16)    /* SD_VA_* sets bit 6 */

/* sceSdProcBatch(), where an entry of voice 31 stands for each voice whose bit
   is set in voice and counts once for each. Returns the count, or -1 minus the
   index of an unknown command. */
int sceSdProcBatchEx(sceSdBatch *batch, u_int *rets, u_int num, u_int voice)
{
	u_int i;
	int j;
	int cnt;
	u_int ret;

	cnt = 0;
	for (i = 0; i < num; i++, cnt++) {
		ret = 0;
		switch (batch[i].func) {
		case SD_BSET_PARAM:
			if ((batch[i].entry & SD_VOICE_MASK) != SD_VOICE_MASK) {
				sceSdSetParam(batch[i].entry, batch[i].value);
			} else {
				for (j = 0; j < SD_VOICES_PER_CORE; j++) {
					if ((1 << j) & voice) {
						cnt++;
						sceSdSetParam((batch[i].entry & ~SD_VOICE_MASK) | (j << 1),
						    batch[i].value);
					}
				}
				cnt--;
			}
			break;
		case SD_BGET_PARAM:
			if ((batch[i].entry & SD_VOICE_MASK) != SD_VOICE_MASK) {
				ret = sceSdGetParam(batch[i].entry);
			} else {
				for (j = 0; j < SD_VOICES_PER_CORE; j++) {
					if ((1 << j) & voice)
						ret = sceSdGetParam((batch[i].entry & ~SD_VOICE_MASK) | (j << 1));
					if (rets != NULL)   /* NOTE: bug: a result for every voice, in voice or not */
						rets[cnt] = ret;
					cnt++;
				}
				cnt--;
			}
			break;
		case SD_BSET_SWITCH:
			sceSdSetSwitch(batch[i].entry, batch[i].value);
			break;
		case SD_BGET_SWITCH:
			ret = sceSdGetSwitch(batch[i].entry);
			break;
		case SD_BSET_ADDR:
			if ((*(u_int *)&batch[i] & ALL_VOICES_W) != ALL_VOICES_W) {
				sceSdSetAddr(batch[i].entry, batch[i].value);
			} else {
				for (j = 0; j < SD_VOICES_PER_CORE; j++) {
					if ((1 << j) & voice) {
						cnt++;
						sceSdSetAddr((batch[i].entry & ~SD_VOICE_MASK) | (j << 1),
						    batch[i].value);
					}
				}
				cnt--;
			}
			break;
		case SD_BGET_ADDR:
			if ((*(u_int *)&batch[i] & ALL_VOICES_W) != ALL_VOICES_W) {
				ret = sceSdGetAddr(batch[i].entry);
			} else {
				for (j = 0; j < SD_VOICES_PER_CORE; j++) {
					if ((1 << j) & voice) {
						ret = sceSdGetAddr((batch[i].entry & ~SD_VOICE_MASK) | (j << 1));
						if (rets != NULL)
							rets[cnt] = ret;
						cnt++;
					}
				}
				cnt--;
			}
			break;
		case SD_BSET_CORE:
			sceSdSetCoreAttr(batch[i].entry, batch[i].value);
			break;
		case SD_BGET_CORE:
			ret = sceSdGetCoreAttr(batch[i].entry);
			break;
		case SD_WRITE_IOP:
			*(u_int *)batch[i].value = batch[i].entry;
			break;
		case SD_WRITE_EE:
			BatchData = batch[i].entry;
			SifDmaBatch(batch[i].value, &BatchData, sizeof(BatchData));
			break;
		case SD_RETURN_EE:
			SifDmaBatch(batch[i].value, rets, batch[i].entry);
			break;
		default:
			return -(i + 1);
		}
		if (rets != NULL)
			rets[cnt] = ret; /* NOTE: bug: an empty voice mask can leave cnt at -1. */
	}
	return cnt;
}

/* the register of each entry, of core 0 and voice 0, by entry >> 8 */
/* clang-format off */
static const u_int EntryRegs[] = {
	/* SD_VP_VOLL .. SD_VP_VOLXR */
	SPU2_BASE + 0x000, SPU2_BASE + 0x002, SPU2_BASE + 0x004, SPU2_BASE + 0x006,
	SPU2_BASE + 0x008, SPU2_BASE + 0x00a, SPU2_BASE + 0x00c, SPU2_BASE + 0x00e,
	/* SD_P_MMIX .. SD_P_MVOLXR */
	SPU2_BASE + SD_R_MMIX,
	SPU2_BASE + SD_R_MVOLL, SPU2_BASE + SD_R_MVOLR,
	SPU2_BASE + SD_R_EVOLL, SPU2_BASE + SD_R_EVOLR,
	SPU2_BASE + SD_R_AVOLL, SPU2_BASE + SD_R_AVOLR,
	SPU2_BASE + SD_R_BVOLL, SPU2_BASE + SD_R_BVOLR,
	SPU2_BASE + SD_R_MVOLXL, SPU2_BASE + SD_R_MVOLXR,
	/* SD_S_PMON .. SD_S_VMIXER */
	SPU2_BASE + SD_R_PMON, SPU2_BASE + SD_R_NON, SPU2_BASE + SD_R_KON,
	SPU2_BASE + SD_R_KOFF, SPU2_BASE + SD_R_ENDX,
	SPU2_BASE + SD_R_VMIXL, SPU2_BASE + SD_R_VMIXEL,
	SPU2_BASE + SD_R_VMIXR, SPU2_BASE + SD_R_VMIXER,
	/* SD_A_ESA .. SD_A_IRQA */
	SPU2_BASE + SD_R_ESA, SPU2_BASE + SD_R_EEA, SPU2_BASE + SD_R_TSA,
	SPU2_BASE + SD_R_IRQA,
	/* SD_VA_SSA .. SD_VA_NAX */
	SPU2_BASE + SD_R_VA_SSA, SPU2_BASE + SD_R_VA_LSAX, SPU2_BASE + SD_R_VA_NAX,
	/* SD_P_ATTR and the registers of a transfer */
	SPU2_BASE + SD_R_ATTR, SPU2_BASE + SD_R_TSA, SPU2_BASE + SD_R_XFER_DATA,
	SPU2_BASE + SD_R_XFER_CTRL, SPU2_BASE + SD_R_ADMAS, SPU2_BASE + SD_R_STATX,
};
/* clang-format on */

/* the register of entry: the core in bit 0, the voice in bits 1 to 5 */
#define ENTRY_REG(entry) \
    (((volatile u_short *)(EntryRegs[(entry) >> 8] \
                           + ((entry) & 1) * (SD_CORE_STRIDE - (((entry) & 0x80) >> 7) * 0x3d8))) \
     [((entry) & SD_VOICE_MASK) << 2])
/* a switch, a bit for each voice in two registers */
#define SWITCH_REG(entry, n) \
    (((volatile u_short *)EntryRegs[(entry) >> 8] + (((entry) & 1) << SD_CORE_HSHIFT))[n])
/* an address, a pair of registers, 12 bytes for each voice */
#define ADDR_REGS(entry) \
    ((volatile u_short *)(EntryRegs[(entry) >> 8] + (((entry) & 1) << 10) + ((entry) & SD_VOICE_MASK) * 6))

void sceSdSetParam(u_short entry, u_short value)
{
	ENTRY_REG(entry) = value;
}

u_short sceSdGetParam(u_short entry)
{
	return ENTRY_REG(entry);
}

void sceSdSetSwitch(u_short entry, u_int value)
{
	SWITCH_REG(entry, 0) = value;
	SWITCH_REG(entry, 1) = (value >> 16) & 0xff;
}

u_int sceSdGetSwitch(u_short entry)
{
	return SWITCH_REG(entry, 0) | (SWITCH_REG(entry, 1) << 16);
}

/* Sets an address in bytes; that of SD_A_EEA is the top of the effect area,
   its low part fixed. */
void sceSdSetAddr(u_short entry, u_int value)
{
	volatile u_short *reg;

	reg = ADDR_REGS(entry);
	reg[0] = value >> 17;
	if ((entry & SD_ENTRY_MASK) != SD_A_EEA)
		reg[1] = (value >> 1) & 0xfff8;
}

/* Returns an address in bytes. The addresses a voice moves on are read twice. */
u_int sceSdGetAddr(u_short entry)
{
	volatile u_short *reg;
	u_int hi, lo;
	u_int hi2, lo2;

	lo = 0x1ffff;
	reg = ADDR_REGS(entry);
	hi = reg[0] << 17;
	if ((entry & SD_ENTRY_MASK) != SD_A_EEA) {
		lo = reg[1] << 1;
		if ((entry & SD_ENTRY_MASK) == (SD_VA_LSAX & SD_ENTRY_MASK)
		    || (entry & SD_ENTRY_MASK) == (SD_VA_NAX & SD_ENTRY_MASK)) {
			hi2 = reg[0] << 17;
			lo2 = reg[1] << 1;
			if (hi != hi2 || lo == lo2) {
				hi = hi2;
				lo = lo2;
			}
		}
	}
	return hi | lo;
}
