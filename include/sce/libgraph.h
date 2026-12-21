/* libgraph: GS initialisation and drawing/display environments. */

#ifndef SCE_LIBGRAPH_H
#define SCE_LIBGRAPH_H

#include <eetypes.h>

#define SCE_GS_NOINTERLACE 0
#define SCE_GS_INTERLACE   1
#define SCE_GS_FIELD       0
#define SCE_GS_FRAME       1
#define SCE_GS_NTSC        2
#define SCE_GS_PAL         3

/* VESA modes: 1x 640x480, 2x 800x600, 3x 1024x768, 4x 1280x1024; DTV modes */
#define SCE_GS_VESA1A     0x1a
#define SCE_GS_VESA1B     0x1b
#define SCE_GS_VESA1C     0x1c
#define SCE_GS_VESA1D     0x1d
#define SCE_GS_VESA2A     0x2a
#define SCE_GS_VESA2B     0x2b
#define SCE_GS_VESA2C     0x2c
#define SCE_GS_VESA2D     0x2d
#define SCE_GS_VESA2E     0x2e
#define SCE_GS_VESA3B     0x3b
#define SCE_GS_VESA3C     0x3c
#define SCE_GS_VESA3D     0x3d
#define SCE_GS_VESA3E     0x3e
#define SCE_GS_VESA4A     0x4a
#define SCE_GS_VESA4B     0x4b
#define SCE_GS_DTV480P    0x50
#define SCE_GS_DTV1080I   0x51
#define SCE_GS_DTV720P    0x52

#define SCE_GS_INIT_RESET   0
#define SCE_GS_INIT_DRAW    1
#define SCE_GS_NOINIT       2
#define SCE_GS_INIT_DISP    5

#define SCE_GS_ZALWAYS  1

/* GS general purpose register addresses, as used in A+D packets */
#define SCE_GS_PRIM       0x00
#define SCE_GS_RGBAQ      0x01
#define SCE_GS_UV         0x03
#define SCE_GS_XYZ2       0x05
#define SCE_GS_TEX0_1     0x06
#define SCE_GS_TEX1_1     0x14
#define SCE_GS_XYOFFSET_1 0x18
#define SCE_GS_PRMODECONT 0x1a
#define SCE_GS_SCANMSK    0x22
#define SCE_GS_SCISSOR_1  0x40
#define SCE_GS_DTHE       0x45
#define SCE_GS_COLCLAMP   0x46
#define SCE_GS_TEST_1     0x47
#define SCE_GS_FRAME_1    0x4c
#define SCE_GS_ZBUF_1     0x4e
#define SCE_GS_TEXFLUSH   0x3f
#define SCE_GS_BITBLTBUF  0x50
#define SCE_GS_TRXPOS     0x51
#define SCE_GS_TRXREG     0x52
#define SCE_GS_TRXDIR     0x53

#define SCE_GS_PSMCT32  0
#define SCE_GS_PSMCT24  1
#define SCE_GS_PSMCT16  2

#define SCE_GS_PRIM_SPRITE 6

#define SCE_GS_SET_PMODE(en1, en2, crtmd, mmod, amod, slbg, alp) \
    ((u_long)(en1) | ((u_long)(en2) << 1) | ((u_long)(crtmd) << 2) | \
     ((u_long)(mmod) << 5) | ((u_long)(amod) << 6) | \
     ((u_long)(slbg) << 7) | ((u_long)(alp) << 8))
#define SCE_GS_SET_SMODE2(intr, ffmd, dpms) \
    ((u_long)(intr) | ((u_long)(ffmd) << 1) | ((u_long)(dpms) << 2))
/* the position as the register takes it, without the origin of the video mode */
#define SCE_GS_SET_DISPLAY(dx, dy, magh, magv, dw, dh) \
    ((u_long)(dx) | ((u_long)(dy) << 12) | ((u_long)(magh) << 23) | \
     ((u_long)(magv) << 27) | ((u_long)(dw) << 32) | ((u_long)(dh) << 44))
#define SCE_GS_SET_BGCOLOR(r, g, b) \
    ((u_long)(r) | ((u_long)(g) << 8) | ((u_long)(b) << 16))
#define SCE_GS_SET_FRAME(fbp, fbw, psm, fbmsk) \
    ((u_long)(fbp) | ((u_long)(fbw) << 16) | ((u_long)(psm) << 24) | \
     ((u_long)(fbmsk) << 32))
#define SCE_GS_SET_ZBUF(zbp, psm, zmsk) \
    ((u_long)(zbp) | ((u_long)(psm) << 24) | ((u_long)(zmsk) << 32))
#define SCE_GS_SET_XYOFFSET(ofx, ofy) \
    ((u_long)(ofx) | ((u_long)(ofy) << 32))
#define SCE_GS_SET_SCISSOR(scax0, scax1, scay0, scay1) \
    ((u_long)(scax0) | ((u_long)(scax1) << 16) | ((u_long)(scay0) << 32) | \
     ((u_long)(scay1) << 48))
#define SCE_GS_SET_TEST(ate, atst, aref, afail, date, datm, zte, ztst) \
    ((u_long)(ate) | ((u_long)(atst) << 1) | ((u_long)(aref) << 4) | \
     ((u_long)(afail) << 12) | ((u_long)(date) << 14) | \
     ((u_long)(datm) << 15) | ((u_long)(zte) << 16) | ((u_long)(ztst) << 17))
#define SCE_GS_SET_PRMODECONT(ac) ((u_long)(ac))
#define SCE_GS_SET_SCANMSK(msk)   ((u_long)(msk))
#define SCE_GS_SET_COLCLAMP(clamp) ((u_long)(clamp))
#define SCE_GS_SET_DTHE(dthe)     ((u_long)(dthe))
#define SCE_GS_SET_RGBAQ(r, g, b, a, q) \
    ((u_long)(r) | ((u_long)(g) << 8) | ((u_long)(b) << 16) | \
     ((u_long)(a) << 24) | ((u_long)(q) << 32))
#define SCE_GS_SET_XYZ(x, y, z) \
    ((u_long)(x) | ((u_long)(y) << 16) | ((u_long)(z) << 32))
#define SCE_GS_SET_UV(u, v) \
    ((u_long)(u) | ((u_long)(v) << 16))
#define SCE_GS_SET_PRIM(prim, iip, tme, fge, abe, aa1, fst, ctxt, fix) \
    ((u_long)(prim) | ((u_long)(iip) << 3) | ((u_long)(tme) << 4) | \
     ((u_long)(fge) << 5) | ((u_long)(abe) << 6) | ((u_long)(aa1) << 7) | \
     ((u_long)(fst) << 8) | ((u_long)(ctxt) << 9) | ((u_long)(fix) << 10))
#define SCE_GS_SET_TEX0(tbp, tbw, psm, tw, th, tcc, tfx, cbp, cpsm, csm, csa, cld) \
    ((u_long)(tbp) | ((u_long)(tbw) << 14) | ((u_long)(psm) << 20) | \
     ((u_long)(tw) << 26) | ((u_long)(th) << 30) | ((u_long)(tcc) << 34) | \
     ((u_long)(tfx) << 35) | ((u_long)(cbp) << 37) | ((u_long)(cpsm) << 51) | \
     ((u_long)(csm) << 55) | ((u_long)(csa) << 56) | ((u_long)(cld) << 61))
#define SCE_GS_SET_TEX1(lcm, mxl, mmag, mmin, mtba, l, k) \
    ((u_long)(lcm) | ((u_long)(mxl) << 2) | ((u_long)(mmag) << 5) | \
     ((u_long)(mmin) << 6) | ((u_long)(mtba) << 9) | ((u_long)(l) << 19) | \
     ((u_long)(k) << 32))
#define SCE_GS_SET_BITBLTBUF(sbp, sbw, spsm, dbp, dbw, dpsm) \
    ((u_long)(sbp) | ((u_long)(sbw) << 16) | ((u_long)(spsm) << 24) | \
     ((u_long)(dbp) << 32) | ((u_long)(dbw) << 48) | ((u_long)(dpsm) << 56))
#define SCE_GS_SET_TRXPOS(ssax, ssay, dsax, dsay, dir) \
    ((u_long)(ssax) | ((u_long)(ssay) << 16) | ((u_long)(dsax) << 32) | \
     ((u_long)(dsay) << 48) | ((u_long)(dir) << 59))
#define SCE_GS_SET_TRXREG(rrw, rrh) \
    ((u_long)(rrw) | ((u_long)(rrh) << 32))
#define SCE_GS_SET_TRXDIR(xdr) ((u_long)(xdr))

/* GS privileged registers of the display (two 32-bit halves) */
typedef struct {
	unsigned int EN1 : 1;
	unsigned int EN2 : 1;
	unsigned int CRTMD : 3;
	unsigned int MMOD : 1;
	unsigned int AMOD : 1;
	unsigned int SLBG : 1;
	unsigned int ALP : 8;
	unsigned int p0 : 16;
	unsigned int p1;
} tGS_PMODE;

typedef struct {
	unsigned int INT : 1;
	unsigned int FFMD : 1;
	unsigned int DPMS : 2;
	unsigned int p0 : 28;
	unsigned int p1;
} tGS_SMODE2;

typedef struct {
	unsigned int FBP : 9;
	unsigned int FBW : 6;
	unsigned int PSM : 5;
	unsigned int p0 : 12;
	unsigned int DBX : 11;
	unsigned int DBY : 11;
	unsigned int p1 : 10;
} tGS_DISPFB2;

typedef struct {
	unsigned int DX : 12;
	unsigned int DY : 11;
	unsigned int MAGH : 4;
	unsigned int MAGV : 2;
	unsigned int p0 : 3;
	unsigned int DW : 12;
	unsigned int DH : 11;
	unsigned int p1 : 9;
} tGS_DISPLAY2;

typedef struct {
	unsigned int R : 8;
	unsigned int G : 8;
	unsigned int B : 8;
	unsigned int p0 : 8;
	unsigned int p1;
} tGS_BGCOLOR;

typedef struct {
	u_long OFX : 16;
	u_long pad16 : 16;
	u_long OFY : 16;
	u_long pad48 : 16;
} sceGsXyoffset;

typedef struct {
	u_long FBP : 9;
	u_long pad09 : 7;
	u_long FBW : 6;
	u_long pad22 : 2;
	u_long PSM : 6;
	u_long pad30 : 2;
	u_long FBMSK : 32;
} sceGsFrame;

typedef struct {
	u_long AC : 1;
	u_long pad01 : 63;
} sceGsPrmodecont;

typedef struct {
	u_long CLAMP : 1;
	u_long pad01 : 63;
} sceGsColclamp;

typedef struct {
	u_long DTHE : 1;
	u_long pad01 : 63;
} sceGsDthe;

typedef struct {
	short sceGsInterMode;
	short sceGsOutMode;
	short sceGsFFMode;
	short sceGsVersion;
	volatile int (*sceGsVSCfunc)(int);
	int sceGsVSCid;
} sceGsGParam;

typedef struct {
	tGS_PMODE pmode;
	tGS_SMODE2 smode2;
	tGS_DISPFB2 dispfb;
	tGS_DISPLAY2 display;
	tGS_BGCOLOR bgcolor;
} sceGsDispEnv;

/* A+D packet: each register value is followed by its address */
typedef struct {
	sceGsFrame frame1;
	u_long frame1addr;
	u_long zbuf1;
	u_long zbuf1addr;
	sceGsXyoffset xyoffset1;
	u_long xyoffset1addr;
	u_long scissor1;
	u_long scissor1addr;
	sceGsPrmodecont prmodecont;
	u_long prmodecontaddr;
	sceGsColclamp colclamp;
	u_long colclampaddr;
	sceGsDthe dthe;
	u_long dtheaddr;
	u_long test1;
	u_long test1addr;
} sceGsDrawEnv1;

/* sprite covering the area, drawn with the depth test set to always pass */
typedef struct {
	u_long testa;
	u_long testaaddr;
	u_long prim;
	u_long primaddr;
	u_long rgbaq;
	u_long rgbaqaddr;
	u_long xyz2a;
	u_long xyz2aaddr;
	u_long xyz2b;
	u_long xyz2baddr;
	u_long testb;
	u_long testbaddr;
} sceGsClear;

/* GIF tag */
typedef struct {
	u_long NLOOP : 15;
	u_long EOP : 1;
	u_long pad16 : 16;
	u_long id : 14;
	u_long PRE : 1;
	u_long PRIM : 11;
	u_long FLG : 2;
	u_long NREG : 4;
	u_long REGS0 : 4;
	u_long REGS1 : 4;
	u_long REGS2 : 4;
	u_long REGS3 : 4;
	u_long REGS4 : 4;
	u_long REGS5 : 4;
	u_long REGS6 : 4;
	u_long REGS7 : 4;
	u_long REGS8 : 4;
	u_long REGS9 : 4;
	u_long REGS10 : 4;
	u_long REGS11 : 4;
	u_long REGS12 : 4;
	u_long REGS13 : 4;
	u_long REGS14 : 4;
	u_long REGS15 : 4;
} sceGifTag __attribute__((aligned(16)));

#define SCE_GIF_CLEAR_TAG(tp) (*(u_long128 *)(tp) = (u_long128)0)
#define SCE_GIF_PACKED_AD 0x0e
#define SCE_GIF_PACKED    0
#define SCE_GIF_IMAGE     2
#define SCE_GIF_SET_TAG(nloop, eop, pre, prim, flg, nreg) \
    ((u_long)(nloop) | ((u_long)(eop) << 15) | ((u_long)(pre) << 46) | \
     ((u_long)(prim) << 47) | ((u_long)(flg) << 58) | ((u_long)(nreg) << 60))

/* VIF1 codes */
#define SCE_VIF1_SET_STCYCL(wl, cl, irq) \
    ((u_int)(cl) | ((u_int)(wl) << 8) | ((u_int)0x01 << 24) | ((u_int)(irq) << 31))
#define SCE_VIF1_SET_OFFSET(offset, irq) \
    ((u_int)(offset) | ((u_int)0x02 << 24) | ((u_int)(irq) << 31))
#define SCE_VIF1_SET_BASE(base, irq) \
    ((u_int)(base) | ((u_int)0x03 << 24) | ((u_int)(irq) << 31))
#define SCE_VIF1_SET_ITOP(itop, irq) \
    ((u_int)(itop) | ((u_int)0x04 << 24) | ((u_int)(irq) << 31))
#define SCE_VIF1_SET_STMOD(stmod, irq) \
    ((u_int)(stmod) | ((u_int)0x05 << 24) | ((u_int)(irq) << 31))
#define SCE_VIF1_SET_MSKPATH3(msk, irq) \
    ((u_int)(msk) | ((u_int)0x06 << 24) | ((u_int)(irq) << 31))
#define SCE_VIF1_SET_STMASK(irq) (((u_int)0x20 << 24) | ((u_int)(irq) << 31))

/* double buffer: the display and drawing environments of both frames */
typedef struct {
	sceGsDispEnv disp[2];
	sceGifTag giftag0;
	sceGsDrawEnv1 draw0;
	sceGsClear clear0;
	sceGifTag giftag1;
	sceGsDrawEnv1 draw1;
	sceGsClear clear1;
} sceGsDBuff;

void sceGsResetGraph(short mode, short inter, short omode, short ffmode);
sceGsGParam *sceGsGetGParam(void);
void sceGsResetPath(void);
void sceGsSetDefDispEnv(sceGsDispEnv *disp, short psm, short w, short h, short dx, short dy);
void sceGsPutDispEnv(sceGsDispEnv *disp);
short sceGszbufaddr(short psm, short w, short h);
int sceGsSetDefDrawEnv(sceGsDrawEnv1 *draw, short psm, short w, short h, short ztest, short zpsm);
int sceGsSetDefClear(sceGsClear *cp, short ztest, short x, short y, short w, short h, u_char r, u_char g, u_char b,
    u_char a, u_int z);
int sceGsPutDrawEnv(sceGifTag *giftag);
int sceGsSyncPath(int mode, u_short timeout);

#endif /* SCE_LIBGRAPH_H */
