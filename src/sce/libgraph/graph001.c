/* libgraph: video mode, GS parameters and reset of the paths to the GS. */

#include <stddef.h>
#include <eeregs.h>
#include <eekernel.h>
#include <libgraph.h>

#define GS_IMR_MASK_ALL 0xff00
#define CRT_NOINIT_TV 0x70
#define GS_REVISION() ((*GS_CSR >> GS_CSR_REV_O) & (GS_CSR_REV_M >> GS_CSR_REV_O))
#define SET_CRT(inter, omode, ffmode) SetGsCrt((inter) & 1, (omode) & 0xff, (ffmode) & 1)

static char __ps2_libinfo__[16] = "PsIIlibgraph....";

static inline void RemoveVBlankHandler(sceGsGParam *gp)
{
	if (gp->sceGsVSCfunc) {
		DisableIntc(INTC_VBLANK_S);
		RemoveIntcHandler(INTC_VBLANK_S, gp->sceGsVSCid);
		gp->sceGsVSCfunc = NULL;
		gp->sceGsVSCid = 0;
	}
}

void sceGsResetGraph(short mode, short inter, short omode, short ffmode)
{
	sceGsGParam *gp;

	switch (mode) {
	case SCE_GS_INIT_RESET:
		gp = sceGsGetGParam();
		gp->sceGsInterMode = inter;
		gp->sceGsOutMode = omode;
		*GS_CSR = GS_CSR_RESET_M;
		gp->sceGsVersion = GS_REVISION();
		GsPutIMR(GS_IMR_MASK_ALL);
		gp->sceGsFFMode = ffmode ? SCE_GS_FRAME : SCE_GS_FIELD;
		RemoveVBlankHandler(gp);
		SET_CRT(inter, omode, ffmode);
		break;
	case SCE_GS_INIT_DRAW:
		*GS_CSR = GS_CSR_FLUSH_M;
		break;
	case SCE_GS_NOINIT:
		/* take over the video mode and interrupts without a GS reset */
		gp = sceGsGetGParam();
		gp->sceGsInterMode = inter;
		gp->sceGsOutMode = omode;
		gp->sceGsVersion = GS_REVISION();
		GsPutIMR(GS_IMR_MASK_ALL);
		gp->sceGsFFMode = ffmode ? SCE_GS_FRAME : SCE_GS_FIELD;
		RemoveVBlankHandler(gp);
		if (omode == SCE_GS_NTSC || omode == SCE_GS_PAL) {
			SET_CRT(inter, omode | CRT_NOINIT_TV, ffmode);
		} else {
			SET_CRT(inter, omode, ffmode);
		}
		break;
	case SCE_GS_INIT_DISP:
		gp = sceGsGetGParam();
		gp->sceGsInterMode = inter;
		gp->sceGsOutMode = omode;
		gp->sceGsVersion = GS_REVISION();
		gp->sceGsFFMode = ffmode ? SCE_GS_FRAME : SCE_GS_FIELD;
		SET_CRT(inter, omode, ffmode);
		break;
	}
}

sceGsGParam *sceGsGetGParam(void)
{
	static sceGsGParam gp = { SCE_GS_INTERLACE, SCE_GS_NTSC, SCE_GS_FRAME, 3, NULL, 0 };

	return &gp;
}

void sceGsResetPath(void)
{
	static u_int init_vif_regs[8] __attribute__((aligned(16))) = {
		SCE_VIF1_SET_STCYCL(4, 4, 0),
		SCE_VIF1_SET_STMASK(0),
		0, /* mask word */
		SCE_VIF1_SET_STMOD(0, 0),
		SCE_VIF1_SET_MSKPATH3(0, 0),
		SCE_VIF1_SET_BASE(0, 0),
		SCE_VIF1_SET_OFFSET(0, 0),
		SCE_VIF1_SET_ITOP(0, 0),
	};
	u_int fbrst = 0; /* redundant as written */

	*VIF1_FBRST = VIF1_FBRST_RST_M;
	*VIF1_ERR = VIF1_ERR_ME0_M;
	__asm__ __volatile__("sync.l");
	/* reset VU1: set FBRST.RS1 */
	__asm__ __volatile__("cfc2.ni %0, $vi28\n"
	                     "\tori %0, %0, 0x0200\n"
	                     "\tctc2.ni %0, $vi28\n"
	                     "\tsync.p"
	    :
	    : "r"(fbrst));
	*VIF1_FIFO = *(u_long128 *)&init_vif_regs[0];
	*VIF1_FIFO = *(u_long128 *)&init_vif_regs[4];
	*GIF_CTRL = GIF_CTRL_RST_M;
}
