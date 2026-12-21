/* modhsyn: The sound log records LIBSD calls in a ring. The high bit stays set
   until the return value is available. */

#include <modhsyn.h>
#include "sound.h"

static sceHSyn_DebugInfo *sound_log = NULL;

int sceHSyn_SetDebugInfoBuffer(sceHSyn_DebugInfo *log)
{
	sound_log = log;
	if (log)
		log->readIndex = log->writeIndex = 0;
	return sceHSynNoError;
}

sceHSyn_SdCall *next_record(void)
{
	sceHSyn_SdCall *record;

	if (!sound_log)
		return NULL;
	record = &sound_log->sdCall[sound_log->writeIndex];
	if (++sound_log->writeIndex >= sound_log->infoBlkNum)
		sound_log->writeIndex = 0;
	return record;
}

/* Each call stores up to five argument words in LIBSD calling order. */
void begin_record(sceHSyn_SdCall *record, u_int command, u_int word0, u_int word1, u_int word2, u_int word3,
    u_int word4)
{
	if (record) {
		record->func = command | sceHSyn_SdCall_inProcess;
		record->arg[0] = word0;
		record->arg[1] = word1;
		record->arg[2] = word2;
		record->arg[3] = word3;
		record->arg[4] = word4;
	}
}

void end_record(sceHSyn_SdCall *record, u_int result)
{
	if (record) {
		record->retVal = result;
		record->func &= ~sceHSyn_SdCall_inProcess;
	}
}

int hsynSdInit(int flag)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdInit, flag, 0, 0, 0, 0);
	result = sceSdInit(flag);
	end_record(record, result);
	return result;
}

void hsynSdSetParam(u_short entry, u_short value)
{
	sceHSyn_SdCall *record = next_record();

	begin_record(record, sceHSyn_sceSdSetParam, entry, value, 0, 0, 0);
	sceSdSetParam(entry, value);
	end_record(record, 0);
}

u_short hsynSdGetParam(u_short entry)
{
	sceHSyn_SdCall *record = next_record();
	u_short result;

	begin_record(record, sceHSyn_sceSdGetParam, entry, 0, 0, 0, 0);
	result = sceSdGetParam(entry);
	end_record(record, result);
	return result;
}

void hsynSdSetSwitch(u_short entry, u_int value)
{
	sceHSyn_SdCall *record = next_record();

	begin_record(record, sceHSyn_sceSdSetSwitch, entry, value, 0, 0, 0);
	sceSdSetSwitch(entry, value);
	end_record(record, 0);
}

u_int hsynSdGetSwitch(u_short entry)
{
	sceHSyn_SdCall *record = next_record();
	u_int result;

	begin_record(record, sceHSyn_sceSdGetSwitch, entry, 0, 0, 0, 0);
	result = sceSdGetSwitch(entry);
	end_record(record, result);
	return result;
}

void hsynSdSetAddr(u_short entry, u_int value)
{
	sceHSyn_SdCall *record = next_record();

	begin_record(record, sceHSyn_sceSdSetAddr, entry, value, 0, 0, 0);
	sceSdSetAddr(entry, value);
	end_record(record, 0);
}

u_int hsynSdGetAddr(u_short entry)
{
	sceHSyn_SdCall *record = next_record();
	u_int result;

	begin_record(record, sceHSyn_sceSdGetAddr, entry, 0, 0, 0, 0);
	result = sceSdGetAddr(entry);
	end_record(record, result);
	return result;
}

void hsynSdSetCoreAttr(u_short entry, u_short value)
{
	sceHSyn_SdCall *record = next_record();

	begin_record(record, sceHSyn_sceSdSetCoreAttr, entry, value, 0, 0, 0);
	sceSdSetCoreAttr(entry, value);
	end_record(record, 0);
}

u_short hsynSdNote2Pitch(u_short center_note, u_short center_fine, u_short note, short fine)
{
	sceHSyn_SdCall *record = next_record();
	u_short result;

	begin_record(record, sceHSyn_sceSdNote2Pitch, center_note, center_fine, note, fine, 0);
	result = sceSdNote2Pitch(center_note, center_fine, note, fine);
	end_record(record, result);
	return result;
}

u_short hsynSdPitch2Note(u_short center_note, u_short center_fine, u_short pitch)
{
	sceHSyn_SdCall *record = next_record();
	u_short result;

	begin_record(record, sceHSyn_sceSdPitch2Note, center_note, center_fine, pitch, 0, 0);
	result = sceSdPitch2Note(center_note, center_fine, pitch);
	end_record(record, result);
	return result;
}

int hsynSdProcBatch(sceSdBatch *batch, u_int *rets, u_int num)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdProcBatch, (u_int)batch, (u_int)rets, num, 0, 0);
	result = sceSdProcBatch(batch, rets, num);
	end_record(record, result);
	return result;
}

int hsynSdProcBatchEx(sceSdBatch *batch, u_int *rets, u_int num, u_int voice)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdProcBatchEx, (u_int)batch, (u_int)rets, num, voice, 0);
	result = sceSdProcBatchEx(batch, rets, num, voice);
	end_record(record, result);
	return result;
}

int hsynSdVoiceTrans(short channel, u_short mode, u_char *iopaddr, u_char *spuaddr, u_int size)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdVoiceTrans, channel, mode, (u_int)iopaddr, (u_int)spuaddr, size);
	result = sceSdVoiceTrans(channel, mode, iopaddr, spuaddr, size);
	end_record(record, result);
	return result;
}

int hsynSdBlockTrans(short channel, u_short mode, u_char *iopaddr, u_int size)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdBlockTrans, channel, mode, (u_int)iopaddr, size, 0);
	result = sceSdBlockTrans(channel, mode, iopaddr, size);
	end_record(record, result);
	return result;
}

int hsynSdVoiceTransStatus(short channel, short flag)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdVoiceTransStatus, channel, flag, 0, 0, 0);
	result = sceSdVoiceTransStatus(channel, flag);
	end_record(record, result);
	return result;
}

u_int hsynSdBlockTransStatus(short channel, short flag)
{
	sceHSyn_SdCall *record = next_record();
	u_int result;

	begin_record(record, sceHSyn_sceSdBlockTransStatus, channel, flag, 0, 0, 0);
	result = sceSdBlockTransStatus(channel, flag);
	end_record(record, result);
	return result;
}

int hsynSdSetEffectAttr(int core, sceSdEffectAttr *attr)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdSetEffectAttr, core, (u_int)attr, 0, 0, 0);
	result = sceSdSetEffectAttr(core, attr);
	end_record(record, result);
	return result;
}

void hsynSdGetEffectAttr(int core, sceSdEffectAttr *attr)
{
	sceHSyn_SdCall *record = next_record();

	begin_record(record, sceHSyn_sceSdGetEffectAttr, core, (u_int)attr, 0, 0, 0);
	sceSdGetEffectAttr(core, attr);
	end_record(record, 0);
}

int hsynSdClearEffectWorkArea(int core, int channel, int effect_mode)
{
	sceHSyn_SdCall *record = next_record();
	int result;

	begin_record(record, sceHSyn_sceSdClearEffectWorkArea, core, channel, effect_mode, 0, 0);
	result = sceSdClearEffectWorkArea(core, channel, effect_mode);
	end_record(record, result);
	return result;
}
