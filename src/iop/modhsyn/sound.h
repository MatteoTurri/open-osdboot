/* modhsyn: LIBSD calls recorded in the synthesizer debug log. */

#ifndef HSYN_SOUND_H
#define HSYN_SOUND_H

#include <libsd.h>

int hsynSdInit(int flag);
void hsynSdSetParam(u_short entry, u_short value);
u_short hsynSdGetParam(u_short entry);
void hsynSdSetSwitch(u_short entry, u_int value);
u_int hsynSdGetSwitch(u_short entry);
void hsynSdSetAddr(u_short entry, u_int value);
u_int hsynSdGetAddr(u_short entry);
void hsynSdSetCoreAttr(u_short entry, u_short value);
u_short hsynSdNote2Pitch(u_short center_note, u_short center_fine, u_short note, short fine);
u_short hsynSdPitch2Note(u_short center_note, u_short center_fine, u_short pitch);
int hsynSdProcBatch(sceSdBatch *batch, u_int *rets, u_int num);
int hsynSdProcBatchEx(sceSdBatch *batch, u_int *rets, u_int num, u_int voice);
int hsynSdVoiceTrans(short channel, u_short mode, u_char *iopaddr, u_char *spuaddr, u_int size);
int hsynSdBlockTrans(short channel, u_short mode, u_char *iopaddr, u_int size);
int hsynSdVoiceTransStatus(short channel, short flag);
u_int hsynSdBlockTransStatus(short channel, short flag);
int hsynSdSetEffectAttr(int core, sceSdEffectAttr *attr);
void hsynSdGetEffectAttr(int core, sceSdEffectAttr *attr);
int hsynSdClearEffectWorkArea(int core, int channel, int effect_mode);

#endif
