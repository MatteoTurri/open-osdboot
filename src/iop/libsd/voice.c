/* libsd: the transfers of a voice's waveform to and from sound memory. */

#include <kernel.h>
#include "sdpriv.h"

/* Returns the byte count or -1 on failure. DMA writes round the count up
   to a whole block. Reads always use DMA and return the requested size. */
int sceSdVoiceTrans(short channel, u_short mode, u_char *iopaddr, u_char *spuaddr, u_int size)
{
	int core;
	int ret;

	core = channel & 1;
	ret = -1;
	if (VoiceTransStatus[core] == 1) {
		if (QueryIntrContext())
			iClearEventFlag(TransEventFlag[core], ~1);
		else
			ClearEventFlag(TransEventFlag[core], ~1);
		sceSdSetAddr(SD_A_TSA | core, (u_int)spuaddr);
		VoiceTransAddr[core] = ((int)spuaddr >> 1) & ~7;
		if ((mode & SD_TRANS_BY_IO) == 0)
			VoiceTransIoMode[core] = 0;
		else
			VoiceTransIoMode[core] = 1;
		VoiceTransStatus[core] = 0;
		if ((mode & SD_TRANS_MODE_MASK) == SD_TRANS_MODE_WRITE) {
			TransIntrData[core].mode = core;
			ret = VoiceTransWrite(core, iopaddr, size);
		} else if ((mode & SD_TRANS_MODE_MASK) == SD_TRANS_MODE_READ) {
			TransIntrData[core].mode = core | INTR_READ;
			ret = VoiceTransRead(core, iopaddr, size);
		}
		if (ret < 0)
			VoiceTransStatus[core] = 1;
	}
	return ret;
}

/* Returns 1 when no transfer runs on channel, 0 while one runs; with
   SD_TRANS_STATUS_WAIT, waits for its end, or returns -1 inside an interrupt. */
int sceSdVoiceTransStatus(short channel, short flag)
{
	u_long bits;

	if (VoiceTransIoMode[channel] == 1 || VoiceTransStatus[channel] == 1)
		return 1;
	if (flag == SD_TRANS_STATUS_WAIT) {
		if (QueryIntrContext())
			return -1;
		WaitEventFlag(TransEventFlag[channel], 1, WEF_AND, &bits);
		ClearEventFlag(TransEventFlag[channel], ~1);
		VoiceTransComplete[channel] = 0;
		VoiceTransStatus[channel] = 1;
	} else if (VoiceTransComplete[channel]) {
		VoiceTransComplete[channel] = 0;
		VoiceTransStatus[channel] = 1;
	}
	return VoiceTransStatus[channel];
}
