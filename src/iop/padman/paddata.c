/*
 * The transfers with the controllers: what each port and slot sends and
 * receives, gathered into one transfer of sio2man for every slot in use.
 */

#include <sio2man.h>
#include "paddata.h"
#include "sio2cmds.h"

/* the transfer of a slot */
typedef struct {
	int active;                 /* to be sent in this frame */
	int unused_4; /* unused, but part of the layout */
	int unused_8; /* unused, but part of the layout */
	int stat70bit;              /* the bit of the port in SIO2's stat70 */
	int in_size;
	int out_size;
	u_char in_buffer[PAD_BUFFER_SIZE];
	u_char out_buffer[PAD_BUFFER_SIZE];
	u_int port_ctrl1;
	u_int port_ctrl2;
	u_int reg_data;
	int error;                  /* PAD_ERR_*, or zero on success */
} padData_t;

static int transferCount = 0;

static padData_t padData[PAD_NPORTS][PAD_NSLOTS];
static sio2_transfer_data_t sio2_td;
/* the slot asked for on each port of SIO2, then 1 for each port whose slot was selected */
static int change_slot_buffer[2][SIO2_NPORTS];
#define SIO2_BUFFER_SIZE 256
static u_char sio2_in_buffer[SIO2_BUFFER_SIZE];
static u_char sio2_out_buffer[SIO2_BUFFER_SIZE];

/* Tells whether the transfer of the queue at index failed. */
static int readStat6cBit(int index, sio2_transfer_data_t *td)
{
	return (td->stat6c & SIO2_STAT6C_FAILED(index)) != 0;
}

void pdReset(void)
{
	int i, j;

	for (i = 0; i < PAD_NPORTS; i++) {
		for (j = 0; j < PAD_NSLOTS; j++)
			padData[i][j].active = 0;
		padData[i][j].stat70bit = 0;    /* NOTE: bug: after the loop, j is 4 */
	}
	sio2_td.in = sio2_in_buffer;
	sio2_td.out = sio2_out_buffer;
}

int pdSetActive(u_int port, u_int slot, int active)
{
	int ret = padData[port][slot].active;

	padData[port][slot].active = active;
	return ret;
}

int pdIsActive(u_int port, u_int slot)
{
	return padData[port][slot].active;
}

int pdSetStat70bit(u_int port, u_int slot, int val)
{
	int ret = padData[port][slot].stat70bit;

	padData[port][slot].stat70bit = val;
	return ret;
}

int pdGetStat70bit(u_int port, u_int slot)
{
	return padData[port][slot].stat70bit;
}

/* Appends the transfer of a slot to the queue at index; returns the index after it. */
static int setupTransferData(int index, u_int port, u_int slot)
{
	int i;

	for (i = 0; i < padData[port][slot].in_size; i++) {
		sio2_td.in[sio2_td.in_size++] = padData[port][slot].in_buffer[i];
	}
	sio2_td.out_size += padData[port][slot].out_size;
	sio2_td.port_ctrl1[port].word = padData[port][slot].port_ctrl1;
	sio2_td.port_ctrl2[port].word = padData[port][slot].port_ctrl2;
	sio2_td.regdata[index].word = (padData[port][slot].reg_data & ~3) | SIO2_PORT_NR(port);
	index++;
	sio2_td.regdata[index].word = 0;
	return index;
}

/* Copies the answer of the transfer at index from the out buffer, or marks the slot's error. */
static int readSio2OutBuffer(int index, u_int port, u_int slot)
{
	int i;
	int stat;

	stat = (sio2_td.stat6c >> 13) & 1;
	if (stat == 1) {
		padData[port][slot].error = PAD_ERR_NO_REPLY;
		return 0;
	}
	if (readStat6cBit(index, &sio2_td) == 1) {
		padData[port][slot].error = PAD_ERR_NO_REPLY;
		return 0;
	}
	padData[port][slot].error = 0;
	for (i = 0; i < padData[port][slot].out_size; i++)
		padData[port][slot].out_buffer[i] = sio2_td.out[sio2_td.out_size++];
	return 1;
}

/*
 * Sends the commands of a slot on both ports in one transfer, for the ports
 * whose slot could be selected. The answers follow each other in the out
 * buffer, port 0 first.
 */
static int padTransfer(u_int slot)
{
	u_int stat70;
	int val_port1 = 0, val_port0 = 0;
	int port1_start = 0, port0_start = 0;
	int trans_count = 0;

	sio2_td.in_size = 0;
	sio2_td.out_size = 0;
	sio2_td.out_dma.addr = 0;
	sio2_td.in_dma.addr = 0;
	stat70 = sio2_stat70_get();
	pdSetStat70bit(0, slot, SIO2_STAT70_PORT(stat70, 0));
	pdSetStat70bit(1, slot, SIO2_STAT70_PORT(stat70, 1));
	if (padData[0][slot].active == 1 && change_slot_buffer[1][0] == 1) {
		val_port0 = 1;
		port0_start = 0;
		trans_count = setupTransferData(0, 0, slot);
	}
	if (padData[1][slot].active == 1 && change_slot_buffer[1][1] == 1) {
		val_port1 = 1;
		port1_start = trans_count;
		trans_count = setupTransferData(trans_count, 1, slot);
	}
	if (padData[0][slot].active == 1 && change_slot_buffer[1][0] != 1)
		padData[0][slot].error = PAD_ERR_SLOT;
	if (padData[1][slot].active == 1 && change_slot_buffer[1][1] != 1)
		padData[1][slot].error = PAD_ERR_SLOT;
	if (trans_count == 0)
		return 0;
	sio2_transfer(&sio2_td);
	sio2_td.out_size = 0;
	if (val_port0 == 1) {
		readSio2OutBuffer(port0_start, 0, slot);
		sio2_td.out_size = padData[0][slot].out_size;
	}
	if (val_port1 == 1) {
		readSio2OutBuffer(port1_start, 1, slot);
		sio2_td.out_size = padData[1][slot].out_size;
	}
	return 1;
}

static inline void clearSlotRequest(void)
{
	change_slot_buffer[0][0] = -1;
	change_slot_buffer[0][1] = -1;
	change_slot_buffer[0][2] = -1;
	change_slot_buffer[0][3] = -1;
}

/* Selects the slot on the ports that have a transfer for it. */
static int mtapChangeSlot(u_int slot)
{
	clearSlotRequest();
	if (padData[0][slot].active == 0 && padData[1][slot].active == 0)
		return 0;
	if (padData[0][slot].active == 1)
		change_slot_buffer[0][0] = slot;
	if (padData[1][slot].active == 1)
		change_slot_buffer[0][1] = slot;
	sio2_mtap_change_slot(change_slot_buffer[0]);
	return 1;
}

/* Runs the transfers of all the active slots, one slot at a time, then reselects slot 0 where active. */
int pdTransfer(void)
{
	int slot;

	sio2_pad_transfer_init();
	transferCount++;
	for (slot = 0; slot < PAD_NSLOTS; slot++) {
		if (padData[0][slot].active == 1 || padData[1][slot].active == 1) {
			mtapChangeSlot(slot);
			padTransfer(slot);
		}
	}
	mtapChangeSlot(0);
	sio2_transfer_reset();
	return 1;
}

int pdSetCtrl1(u_int port, u_int slot, u_int ctrl)
{
	if (port >= PAD_NPORTS)
		return 0;
	padData[port][slot].port_ctrl1 = ctrl;
	return 1;
}

int pdSetCtrl2(u_int port, u_int slot, u_int ctrl)
{
	if (port >= PAD_NPORTS)
		return 0;
	padData[port][slot].port_ctrl2 = ctrl;
	return 1;
}

int pdSetRegData(u_int port, u_int slot, u_int reg_data)
{
	if (port >= PAD_NPORTS)
		return 0;
	padData[port][slot].reg_data = reg_data;
	return 1;
}

int pdGetError(u_int port, u_int slot)
{
	if (port >= PAD_NPORTS)
		return -1;
	return padData[port][slot].error;
}

int pdSetInSize(u_int port, u_int slot, int size)
{
	if (port >= PAD_NPORTS)
		return 0;
	padData[port][slot].in_size = size;
	return size;
}

int pdSetInBuffer(u_int port, u_int slot, int size, u_char *buf)
{
	int i;

	if (port >= PAD_NPORTS)
		return 0;
	if (size == 0)
		size = padData[port][slot].in_size;
	for (i = 0; i < size; i++)
		padData[port][slot].in_buffer[i] = buf[i];
	return size;
}

int pdSetOutSize(u_int port, u_int slot, int size)
{
	if (port >= PAD_NPORTS)
		return 0;
	padData[port][slot].out_size = size;
	return size;
}

int pdGetOutBuffer(u_int port, u_int slot, int size, u_char *buf)
{
	int i;

	if (port >= PAD_NPORTS)
		return 0;
	if (size == 0)
		size = padData[port][slot].out_size;
	for (i = 0; i < size; i++)
		buf[i] = padData[port][slot].out_buffer[i];
	return size;
}

/* Sets up the command that finds what is on a slot. */
int setupReadData(u_int port, u_int slot, u_int stat70bit)
{
	u_char buf[PAD_BUFFER_SIZE];

	pdSetCtrl1(port, slot, sio2CmdGetPortCtrl1(0, stat70bit, 0));
	pdSetCtrl2(port, slot, sio2CmdGetPortCtrl2(0, stat70bit));
	pdSetRegData(port, slot, pdGetRegData(0));
	pdSetInSize(port, slot, pdGetInSize(0));
	pdSetOutSize(port, slot, pdGetOutSize(0));
	sio2CmdSetReadData(0, buf);
	pdSetInBuffer(port, slot, 0, buf);
	return 1;
}

static int SlotCheckConnection(u_int port, u_int slot)
{
	u_int stat70;

	sio2_td.in_size = 0;
	sio2_td.out_size = 0;
	sio2_td.out_dma.addr = 0;
	sio2_td.in_dma.addr = 0;
	if (change_slot_buffer[1][port] != 1)
		return 0;
	stat70 = sio2_stat70_get();
	if (port == 0)
		pdSetStat70bit(0, slot, SIO2_STAT70_PORT(stat70, 0));
	if (port == 1)
		pdSetStat70bit(1, slot, SIO2_STAT70_PORT(stat70, 1));
	setupTransferData(0, port, slot);
	sio2_transfer(&sio2_td);
	sio2_td.out_size = 0;
	readSio2OutBuffer(0, port, slot);
	sio2_td.out_size = padData[port][slot].out_size;
	if (change_slot_buffer[1][port] != 1)    /* redundant as written */
		padData[port][slot].error = PAD_ERR_SLOT;
	return 1;
}

/* Tells whether a controller answers on the slot, on its own; the driver does not call it. */
int pdCheckConnection(u_int port, u_int slot)
{
	int ret = 0;

	sio2_pad_transfer_init();
	clearSlotRequest();
	change_slot_buffer[0][0] = slot;
	change_slot_buffer[0][1] = slot;
	sio2_mtap_change_slot(change_slot_buffer[0]);
	setupReadData(0, slot, pdGetStat70bit(0, slot));
	setupReadData(1, slot, pdGetStat70bit(1, slot));
	if (SlotCheckConnection(port, slot) == 1 && padData[port][slot].error == 0)
		ret = 1;
	clearSlotRequest();
	change_slot_buffer[0][0] = 0;
	change_slot_buffer[0][1] = 0;
	sio2_mtap_change_slot(change_slot_buffer[0]);
	sio2_transfer_reset();
	return ret;
}
