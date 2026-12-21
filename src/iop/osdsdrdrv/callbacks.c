/* osdsdrdrv: SPU2 interrupts and transfer notifications to the EE. */

#include <sif.h>
#include <sifrpc.h>
#include <stdio.h>
#include <timrman.h>
#include "driver.h"
#include "sound.h"

#define BIND_DELAY 10000
#define LOOP_SCANLINES 256

static struct sdr_event event;
sceSifClientData rpc_client;
int sound_tick_timer_id;

void callback_loop(void)
{
	while (1) {
		if (event.mode) {
			sceSifCallRpc(&rpc_client, 0, 0, &event, sizeof(event), NULL, 0, NULL, NULL);
			event.mode = 0;
		}
		SleepThread();
	}
	return;
}

int transfer0_callback(void *arg)
{
	event.mode = SDR_EVENT_DMA0_CALLBACK;
	iWakeupThread(callback_thread_id);
	return 1;
}

int transfer1_callback(void *arg)
{
	event.mode = SDR_EVENT_DMA1_CALLBACK;
	iWakeupThread(callback_thread_id);
	return 1;
}

int spu_callback(void *arg)
{
	event.mode = SDR_EVENT_IRQ_CALLBACK;
	iWakeupThread(callback_thread_id);
	return 1;
}

int transfer0_handler(int core, void *arg)
{
	event.mode = SDR_EVENT_DMA0;
	iWakeupThread(callback_thread_id);
	return 1;
}

int transfer1_handler(int core, void *arg)
{
	event.mode = SDR_EVENT_DMA1;
	iWakeupThread(callback_thread_id);
	return 1;
}

int spu_handler(int core, void *arg)
{
	event.mode = SDR_EVENT_SPU2;
	event.voice_bit = core;
	iWakeupThread(callback_thread_id);
	return 1;
}

int callback_thread(void)
{
	int delay;

	event.mode = 0;
	while (1) {
		if (sceSifBindRpc(&rpc_client, SDR_CB_SERVER, 0) < 0) {
			printf("error \n");
			while (1)
				;
		}
		delay = BIND_DELAY;
		while (--delay != -1)
			;
		if (rpc_client.serve)
			break;
	}
	callback_loop();
	return 0;
}

int loop_thread(void)
{
	printf("sce_osd_sdr_loop\n");
	for (;;) {
		SleepThread();
		update_sound();
	}
	return 0;
}

int loop_interrupt(void *arg)
{
	u_int count, status;

	status = GetTimerStatus(sound_tick_timer_id);
	if (status & TM_COMPARE_REACHED) {
		*(int *)arg = 1;
		count = GetTimerCounter(sound_tick_timer_id); /* redundant as written */
	}
	iWakeupThread(sdr_loop_id);
	return 1;
}

int start_loop_timer(int *flag)
{
	sound_tick_timer_id = AllocHardTimer(TC_HLINE, 16, 1);
	if (sound_tick_timer_id < 0)
		return -1;
	if (RegisterIntrHandler(GetHardTimerIntrCode(sound_tick_timer_id), HTYPE_C, loop_interrupt, flag) < 0)
		return -1; /* NOTE: bug: leaks the timer. */
	SetTimerCompare(sound_tick_timer_id, LOOP_SCANLINES);
	SetTimerMode(sound_tick_timer_id, TM_EXT_SIGNAL | TM_REPEAT_INTR | TM_COMPARE_INTR | TM_ZERO_RETURN);
	if (EnableIntr(GetHardTimerIntrCode(sound_tick_timer_id)))
		return -1; /* NOTE: bug: leaves the timer and handler allocated. */
	return sound_tick_timer_id;
}

int stop_loop_timer(int *flag)
{
	if (ReleaseIntrHandler(GetHardTimerIntrCode(sound_tick_timer_id)) < 0)
		return -1;
	if (FreeHardTimer(sound_tick_timer_id))
		return -1;
	return 0;
}
