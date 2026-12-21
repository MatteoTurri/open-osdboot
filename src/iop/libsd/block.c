/* libsd: the block transfers, the streams between a buffer of the IOP and a
   core's sound input or output. */

#include <stdarg.h>
#include "sdpriv.h"

/* Starts, or with SD_TRANS_MODE_STOP stops, the block transfer of channel.
   SD_TRANS_MODE_WRITE_FROM takes one more argument, the address in the buffer
   where the transfer starts. A loop takes a buffer of two halves of size / 2
   bytes. A start returns the transfer size or -1. A stop returns the
   packed buffer position or -1. */
int sceSdBlockTrans(short channel, u_short mode, u_char *iopaddr, u_int size, ...)
{
	int core;
	int ret;
	va_list ap;
	u_char *startaddr;

	ret = -1;
	core = channel & 1;
	switch (mode & SD_TRANS_MODE_MASK) {
	case SD_TRANS_MODE_WRITE:
		TransIntrData[core].mode = core | INTR_BLOCK;
		if (mode & SD_BLOCK_LOOP) {
			TransIntrData[core].mode = core | INTR_LOOP | INTR_BLOCK;
			size >>= 1;
		}
		if ((channel & SD_BLOCK_C1_OUT) && core == 1)
			TransIntrData[core].mode |= INTR_C1_OUT;
		if (mode & SD_BLOCK_BOTH)
			TransIntrData[core].mode |= INTR_BOTH;
		ret = size;
		if (BlockTransWrite(iopaddr, size, channel, mode) < 0)
			ret = -1;
		break;
	case SD_TRANS_MODE_READ:
		TransIntrData[core].mode = core | INTR_BLOCK | INTR_READ;
		if (mode & SD_BLOCK_LOOP) {
			TransIntrData[core].mode = core | INTR_LOOP | INTR_BLOCK | INTR_READ;
			size >>= 1;
		}
		ret = size;
		if (BlockTransRead(iopaddr, size, core, mode) < 0)
			ret = -1;
		break;
	case SD_TRANS_MODE_WRITE_FROM:
		va_start(ap, size);
		startaddr = va_arg(ap, u_char *);
		va_end(ap);
		TransIntrData[core].mode = core | INTR_BLOCK;
		if (mode & SD_BLOCK_LOOP) {
			TransIntrData[core].mode = core | INTR_LOOP | INTR_BLOCK;
			size >>= 1;
		}
		if ((channel & SD_BLOCK_C1_OUT) && core == 1)
			TransIntrData[core].mode |= INTR_C1_OUT;
		ret = BlockTransWriteFrom(iopaddr, size, channel, mode, startaddr);
		break;
	case SD_TRANS_MODE_STOP:
		ret = BlockTransStop(core);
		break;
	}
	return ret;
}

/* Returns the half of the buffer the block transfer of channel is in, in the
   top byte, and the address it has reached. */
u_int sceSdBlockTransStatus(short channel, short flag)
{
	return BlockTransStatus(channel);
}
