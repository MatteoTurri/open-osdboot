/* osdsdrdrv: Sound RPC dispatch and LIBSD requests from the EE. */

#include <libsd.h>
#include <sif.h>
#include <sifrpc.h>
#include <stdio.h>
#include <timrman.h>
#include "driver.h"
#include "midi.h"
#include "sound.h"

/* The uninstalled automatic DMA callback counts up to four interrupts. */
static volatile int autodma_count = 0;
static int autodma_busy = 0; /* unused, but part of the layout */
u_int rpc_buffer[SDR_PACKET_SIZE / sizeof(u_int)];
int sound_loop_pending;

static int rpc_reserved[4]; /* unused, but part of the layout */
u_char *spu2_autodma_buf; /* unused, but part of the layout */
int spu2_autodma_size; /* unused, but part of the layout */

void *dispatch_rpc(u_int command, void *data, int size);
void *sound_command(u_int command, int *args, int size);

int autodma_callback(void *arg)
{
	switch (autodma_count) {
	case 0:
	case 1:
	case 2:
	case 3:
		autodma_count++;
		break;
	}
	return 0;
}

int rpc_thread(void)
{
	sceSifQueueData queue;
	sceSifServeData server;

	CpuEnableIntr();
	EnableIntr(INUM_DMA_4);
	EnableIntr(INUM_DMA_7);
	EnableIntr(INUM_SPU2);
	sceSifSetRpcQueue(&queue, GetThreadId());
	sceSifRegisterRpc(&server, SDR_SERVER, dispatch_rpc, rpc_buffer, NULL, NULL, &queue);
	sceSifRpcLoop(&queue);
	return 0;
}

void *dispatch_rpc(u_int command, void *data, int size)
{
	if (!(command & SDR_MIDI))
		return sound_command(command, data, size);
	else
		return midi_command(command, data, size);
}

#define CALLBACK_STACK_SIZE 0x800
#define UNKNOWN_COMMAND "SDR driver error: unknown command %x %x \n"

void *sound_command(u_int command, int *args, int size)
{
	static int result[2] = { 0 }; /* NOTE: bug: the EE requests 16 or 64 bytes from this eight-byte reply. */
	struct ThreadParam thread;
	int opcode, core;

	result[0] = 0;
	opcode = command & SDR_OPCODE_MASK;
	core = command & SDR_TARGET_MASK;
	if (opcode != SDR_SD_SET_EFFECT_ATTR && opcode != SDR_SD_GET_EFFECT_ATTR && core) {
		printf(UNKNOWN_COMMAND, command, opcode);
		reset_sound();
		return result;
	}
	switch (opcode) {
	case SDR_SD_INIT:
		result[0] = sceSdInit(args[1]);
		break;
	case SDR_SD_SET_PARAM:
		sceSdSetParam(args[1], args[2]);
		break;
	case SDR_SD_SET_SWITCH:
		sceSdSetSwitch(args[1], args[2]);
		break;
	case SDR_SD_SET_ADDR:
		sceSdSetAddr(args[1], args[2]);
		break;
	case SDR_SD_SET_CORE_ATTR:
		sceSdSetCoreAttr(args[1], args[2]);
		break;
	case SDR_SD_GET_PARAM:
		result[0] = sceSdGetParam(args[1]);
		break;
	case SDR_SD_GET_SWITCH:
		result[0] = sceSdGetSwitch(args[1]);
		break;
	case SDR_SD_GET_ADDR:
		result[0] = sceSdGetAddr(args[1]);
		break;
	case SDR_SD_GET_CORE_ATTR:
		result[0] = sceSdGetCoreAttr(args[1]);
		break;
	case SDR_SD_NOTE2PITCH:
		result[0] = sceSdNote2Pitch(args[1], args[2], args[3], args[4]);
		break;
	case SDR_SD_PITCH2NOTE:
		result[0] = sceSdPitch2Note(args[1], args[2], args[3]);
		break;
	case SDR_SD_PROC_BATCH:
		result[0] = sceSdProcBatch((sceSdBatch *)args[1], (u_int *)args[2], args[3]);
		break;
	case SDR_SD_PROC_BATCH_EX:
		result[0] = sceSdProcBatchEx((sceSdBatch *)args[1], (u_int *)args[2], args[3], args[4]);
		break;
	case SDR_SD_VOICE_TRANS:
		result[0] = sceSdVoiceTrans(args[1], args[2], (u_char *)args[3], (u_char *)args[4], args[5]);
		break;
	case SDR_SD_BLOCK_TRANS:
		result[0] = sceSdBlockTrans(args[1], args[2], (u_char *)args[3], args[4], args[5]);
		break;
	case SDR_SD_VOICE_TRANS_STATUS:
		result[0] = sceSdVoiceTransStatus(args[1], args[2]);
		break;
	case SDR_SD_BLOCK_TRANS_STATUS:
		result[0] = sceSdBlockTransStatus(args[1], args[2]);
		break;
	case SDR_SD_SET_TRANS_INTR_HANDLER:
		if (!args[1])
			result[0] = (int)sceSdSetTransIntrHandler(0, transfer0_handler, NULL);
		else
			result[0] = (int)sceSdSetTransIntrHandler(1, transfer1_handler, NULL);
		break;
	case SDR_SD_SET_SPU2_INTR_HANDLER:
		result[0] = (int)sceSdSetSpu2IntrHandler(spu_handler, NULL);
		break;
	case SDR_SD_SET_EFFECT_ATTR:
		result[0] = sceSdSetEffectAttr(command & SDR_TARGET_MASK, (sceSdEffectAttr *)args);
		break;
	case SDR_SD_GET_EFFECT_ATTR:
		sceSdGetEffectAttr(command & SDR_TARGET_MASK,
		    (sceSdEffectAttr *)result); /* NOTE: bug: writes 20 bytes into eight. */
		break;
	case SDR_SD_CLEAR_EFFECT_WORK_AREA:
		result[0] = sceSdClearEffectWorkArea(args[1], args[2], args[3]);
		break;
	case SDR_SD_CHANGE_THREAD_PRIORITY:
		result[0] = sceSdrChangeThreadPriority(args[1], args[2]);
		break;
	case SDR_CB_INIT:
		thread.attr = TH_C;
		thread.entry = (void (*)())callback_thread;
		thread.initPriority = callback_thread_priority;
		thread.stackSize = CALLBACK_STACK_SIZE;
		thread.option = 0;
		callback_thread_id = CreateThread(&thread);
		StartThread(callback_thread_id, 0);
		break;
	case SDR_ST_INIT:
		stop_loop_timer(&sound_loop_pending);
		init_sound(args[1]);
		break;
	case SDR_ST_QUIT:
		stop_loop_timer(&sound_loop_pending);
		reset_sound();
		break;
	case SDR_ST_CALLED_VSYNC:
		update_sound();
		break;
	case SDR_ST_SET_TRANSFER_CALLBACK:
		break;
	case SDR_ST_VAB_OPEN:
		result[0] = transfer_samples((u_char *)args[1], (u_int *)args[2], args[3]);
		break;
	case SDR_ST_VAB_OPEN_FAKE_BODY:
		result[0] = register_samples((u_int *)args[1], args[2]);
		break;
	case SDR_ST_VAB_OPEN_COMPLETED:
		wait_transfer();
		break;
	case SDR_ST_VAB_CLOSE:
		result[0] = release_samples(args[1]);
		break;
	case SDR_ST_BGM_OPEN:
		result[0] = register_sequence(args[1], (u_int *)args[2]);
		break;
	case SDR_ST_SET_TICK_MODE:
		set_tick_rate(args[1]);
		break;
	case SDR_ST_BGM_CLOSE:
		result[0] = release_sequence(args[1]);
		break;
	case SDR_ST_SET_REVERB_TYPE:
		set_effect_mode(args[1], args[2]);
		break;
	case SDR_ST_SET_REVERB_DEPTH:
		set_effect_depth(args[1], args[2], args[3]);
		break;
	case SDR_ST_SET_REVERB_DELAYTIME:
		set_effect_delay(args[1], args[2]);
		break;
	case SDR_ST_SET_REVERB_FEEDBACK:
		set_effect_feedback(args[1], args[2]);
		break;
	case SDR_ST_GET_SLOT_STATUS:
		result[0] = voice_mask(args[1]);
		break;
	case SDR_ST_SET_SB_CLEAR:
		clear_samples(args[1]);
		break;
	case SDR_ST_SET_MASTER_VOL:
		set_master_volume(args[1], args[2], args[3]);
		break;
	case SDR_ST_SET_BGM_VOL:
		result[0] = set_sequence_volume(args[1], args[2]);
		break;
	case SDR_ST_BGM_PLAY:
		result[0] = play_bgm(args[1]);
		break;
	case SDR_ST_BGM_STOP:
		result[0] = control_bgm(args[1], args[2], args[3]);
		break;
	case SDR_ST_SET_BGM_TEMPO:
		set_tempo(args[1], args[2]);
		break;
	case SDR_ST_GET_BGM_TEMPO:
		result[0] = get_tempo(args[1]);
		break;
	case SDR_ST_GET_BGM_STATUS:
		result[0] = sequence_status(args[1]);
		break;
	case SDR_ST_GET_BGM_CH_STATUS:
		result[0] = bgm_channel_status(args[1], args[2], args[3]);
		break;
	case SDR_ST_SET_TH_INTR_START:
		result[0] = start_loop_timer(&sound_loop_pending);
		break;
	case SDR_ST_SET_TH_INTR_END:
		result[0] = stop_loop_timer(&sound_loop_pending);
		break;
	case SDR_ST_DMA_WRITE:
		result[0] = write_samples((u_char *)args[1], (u_char *)args[2], args[3]);
		break;
	case SDR_ST_DMA_READ:
		result[0] = read_samples((u_char *)args[1], (u_char *)args[2], args[3]);
		break;
	case SDR_ST_SE_PLAY:
		result[0] = play_sample(args[1], args[2]);
		break;
	case SDR_ST_SET_SE_VOL:
		result[0] = set_sample_volume(args[1], args[2]);
		break;
	case SDR_ST_SET_EFFECT_ENABLE:
		enable_effect(args[1], args[2]);
		break;
	case SDR_ST_SET_SPDIF_MODE:
		set_spdif(args[1]);
		break;
	default:
		printf(UNKNOWN_COMMAND, command, opcode);
		reset_sound();
		break;
	}
	return result;
}
