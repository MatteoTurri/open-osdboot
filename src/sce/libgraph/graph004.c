/* libgraph: display settings for read circuit 1 on GS revision 1 and circuit 2 otherwise. */

#include <eeregs.h>
#include <libgraph.h>

void sceGsPutDispEnv(sceGsDispEnv *disp)
{
	if (sceGsGetGParam()->sceGsVersion == 1) {
		*GS_PMODE = *(u_long *)&disp->pmode;
		*GS_DISPFB1 = *(u_long *)&disp->dispfb;
		*GS_DISPLAY1 = *(u_long *)&disp->display;
		*GS_EXTDATA = *(u_long *)&disp->bgcolor;
	} else {
		*GS_PMODE = *(u_long *)&disp->pmode;
		*GS_SMODE2 = *(u_long *)&disp->smode2;
		*GS_DISPFB2 = *(u_long *)&disp->dispfb;
		*GS_DISPLAY2 = *(u_long *)&disp->display;
		*GS_BGCOLOR = *(u_long *)&disp->bgcolor;
	}
}
