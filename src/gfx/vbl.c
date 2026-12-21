/*
 * Vertical blank counting, waiting and screen fades, run from the
 * vblank interrupt.
 */

#include <eekernel.h>
#include <eeregs.h>
#include "vbl.h"
#include "gs.h"
#include "boot/dbg.h"

#define VBL_MAXWAIT     256
#define FADE_MAX        1000000

static volatile int vbl_nwait = 0;
static volatile int vbl_count = 0;
static volatile int vbl_fade_level = FADE_MAX;
static volatile int vbl_hid = -1;

static volatile int vbl_threads[VBL_MAXWAIT];
static volatile int vbl_fade_step;

static int vbl_handler(int cause)
{
	int i;

	vbl_count++;
	for (i = 0; i < vbl_nwait; i++) {
		iWakeupThread(vbl_threads[i]);
	}
	vbl_nwait = 0;
	if (vbl_fade_step != 0) {
		vbl_fade_level += vbl_fade_step;
		if (vbl_fade_level < 0) {
			vbl_fade_level = 0;
			vbl_fade_step = 0;
		} else if (vbl_fade_level > FADE_MAX) {
			vbl_fade_level = FADE_MAX;
			vbl_fade_step = 0;
		}
		*GS_PMODE = (vbl_fade_level * GS_PMODE_ALP_MAX / FADE_MAX) << GS_PMODE_ALP_SHIFT | GS_PMODE_BLEND;
	}
	ExitHandler();
	return 0;
}

static inline void vbl_init(void)
{
	if (vbl_hid == -1) {
		vbl_hid = AddIntcHandler(INTC_VBLANK_S, vbl_handler, 0);
		if (vbl_hid == -1) {
			dbg_printf("AddIntcHandler() failed!!!!\n");
		}
		EnableIntc(INTC_VBLANK_S);
	}
}

/* Sleeps until the next vertical blank. */
void vbl_wait(void)
{
	vbl_init();
	DI();
	vbl_threads[vbl_nwait++] = GetThreadId();
	EI();
	SleepThread();
}

/* Both fades use the full range to calculate the step per frame.
   Zero frames sets the level without changing the step or writing PMODE. */
void vbl_fadein(int frames)
{
	vbl_init();
	DI();
	if (frames == 0) {
		vbl_fade_level = FADE_MAX;
	} else {
		vbl_fade_step = FADE_MAX / frames;
	}
	EI();
}

void vbl_fadeout(int frames)
{
	vbl_init();
	DI();
	if (frames == 0) {
		vbl_fade_level = 0;
	} else {
		vbl_fade_step = -(FADE_MAX / frames);
	}
	EI();
}

void vbl_exit(void)
{
	int i;

	if (vbl_hid != -1) {
		RemoveIntcHandler(INTC_VBLANK_S, vbl_hid);
	}
	vbl_hid = -1;
	DisableIntc(INTC_VBLANK_S);
	for (i = 0; i < vbl_nwait; i++) {
		WakeupThread(vbl_threads[i]);
	}
	vbl_nwait = 0;
}

void vbl_reset(void)
{
	vbl_init();
	DI();
	vbl_count = 0;
	EI();
}

int vbl_getcount(void)
{
	int count;

	vbl_init();
	DI();
	count = vbl_count;
	EI();
	return count;
}
