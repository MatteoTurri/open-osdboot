/*
 * The launcher: started by osdboot in place of itself, it clears the memory
 * osdboot used and runs the OSD or another program from the ROM or the card.
 */

#include <eetypes.h>
#include <eekernel.h>
#include <sifdev.h>
#include <sifcmd.h>
#include <sifrpc.h>
#include <string.h>
#include "boot/cpu.h"
#include "boot/romosd.h"
#include "launcher.h"

/* where OSDSYS runs, and the end of the memory cleared before */
#define OSDSYS_BASE     0x200000
#define RAM_END         0x2000000

/* osdboot leaves the boot options at the start of the area OSDSYS runs in */
#define OPT_SKIP_MC     (*(int *)(OSDSYS_BASE + 0))
#define OPT_SKIP_HDD    (*(int *)(OSDSYS_BASE + 4))
#define OPT_SKIP_FORBID (*(int *)(OSDSYS_BASE + 8))

#define OSDSYS_ENTRY    ((void *)OSDSYS_BASE)
#define OSDSYS_PACKED   0xe00   /* the offset of the packed OSDSYS in rom0:OSDSYS */

/* the first four digits of ROMVER, packed BCD */
#define ROMVER_100      0x0100
#define ROMVER_101      0x0101
#define ROMVER_110      0x0110
#define ROMVER_120      0x0120
#define ROMVER_150      0x0150
#define ROMVER_160      0x0160

/* the patches of OSDSYS: an instruction made a nop, and the upper half of a
   branch made that of beq $0, $0, which is always taken */
#define PATCH_NOP(addr)     (*(int *)(addr) = 0)
#define PATCH_BEQ_HI(addr)  (*(short *)(addr) = 0x1000)

/* a jal from OSDSYS to the replacement LoadExecPS2 copied there */
#define LOADEXEC_ADDR   0x4f0000
#define OPCODE_MASK     0xfc000000
#define PATCH_JAL(addr) \
    (*(u_int *)(addr) = (*(u_int *)(addr) & OPCODE_MASK) | (LOADEXEC_ADDR >> 2))

#define REBOOT_IOP() do { \
    sceSifRebootIop(""); \
    while (!sceSifSyncIop()) \
        ; \
    sceSifInitRpc(0); \
    sceSifSetReg(SIF_SYSREG_SUBADDR, 0); \
} while (0)

#define APPEND_OPTIONS(args, count, skip_mc, skip_hdd, skip_forbid) { \
    if (skip_mc) { \
        (args)[(count)++] = "SkipMc"; \
    } \
    if (skip_hdd) { \
        (args)[(count)++] = "SkipHdd"; \
    } \
    if (skip_forbid) { \
        (args)[(count)++] = "SkipForbid"; \
    } \
}

/* ROMVER, then the packed OSDSYS of the ROM */
static char load_buf[0x80000] __attribute__((aligned(EE_CACHE_LINE_SIZE)));

/* LoadExecPS2 for OSDSYS 1.00 and 1.01, adding the arguments OSDSYS was given */
extern char osd100_loadexec_end[];
extern char osd101_loadexec_end[];

int main(int argc, char *argv[])
{
	sceExecData ed;
	char *args[LOADEXEC_MAXARGS];
	int skip_mc, skip_hdd, skip_forbid;
	int fd;
	int ver;
	int region;
	int i;

	skip_mc = OPT_SKIP_MC;
	skip_hdd = OPT_SKIP_HDD;
	skip_forbid = OPT_SKIP_FORBID;
	/* move the stack below the launcher */
	__asm__ volatile("lui $sp, 0x000f");
	clear_memory((u_long128 *)OSDSYS_BASE, (u_long128 *)RAM_END);

	fd = sceOpen("rom0:ROMVER", SCE_RDONLY);
	sceRead(fd, load_buf, ROMOSD_VER_SIZE);
	sceClose(fd);
	ver = (load_buf[0] - '0') << 12 | (load_buf[1] - '0') << 8 | (load_buf[2] - '0') << 4 | (load_buf[3] - '0');
	region = load_buf[ROMVER_REGION];

	if (ver <= ROMVER_160) {
		if (ver == ROMVER_100 || ver == ROMVER_101) {
			sceSifLoadElf("rom0:OSDSYS", &ed);
		} else if (ver != ROMVER_110 && ver != ROMVER_120 && ver != ROMVER_150 && ver != ROMVER_160) {
			/* unknown: let the OSD start by itself */
			i = 0;
			goto copy_test;
		} else {
			fd = sceOpen("rom0:OSDSYS", SCE_RDONLY);
			sceLseek(fd, OSDSYS_PACKED, SCE_SEEK_SET);
			sceRead(fd, load_buf, sizeof(load_buf));
			sceClose(fd);
			unpack((u_char *)load_buf, OSDSYS_ENTRY);
		}
		goto patch;

		/* an OSD that is not patched: pass it the arguments and the options */
copy:
		args[i] = argv[i];
		i++;
copy_test:
		if (i < argc)
			goto copy;
		APPEND_OPTIONS(args, i, skip_mc, skip_hdd, skip_forbid);
		sceSifExitCmd();
		ExecOSD(i, args);

patch:
		switch (ver) {
		case ROMVER_100:
			/* "The DVD player could not be started." */
			strcpy((char *)0x28b9b0,
			    "DVD\203v\203\214\201[\203\204\201[\202\252\213N\223\256"
			    "\202\305\202\253\202\334\202\271\202\361\202\305\202\265\202\275\201B");
			strcpy((char *)0x28b770, "/BIEXEC-SYSTEM/osd110.elf");
			strcpy((char *)0x28b790, "-x mc%d:/BIEXEC-SYSTEM/osd110.elf");
			strcpy((char *)0x28b8a0, "osd110.elf");
			PATCH_JAL(0x204ad0);
			memcpy((void *)LOADEXEC_ADDR, osd100_loadexec, osd100_loadexec_end - (char *)osd100_loadexec);
			if (skip_mc) {
				PATCH_NOP(0x204ea0);
			}
			if (skip_forbid) {
				PATCH_NOP(0x204e88);
				PATCH_NOP(0x204e98);
			}
			REBOOT_IOP();
			break;
		case ROMVER_101:
			PATCH_JAL(0x204b28);
			memcpy((void *)LOADEXEC_ADDR, osd101_loadexec, osd101_loadexec_end - (char *)osd101_loadexec);
			if (skip_mc) {
				PATCH_NOP(0x204e88);
			}
			if (skip_forbid) {
				PATCH_NOP(0x204ee8);
				PATCH_NOP(0x204ef8);
			}
			REBOOT_IOP();
			break;
		case ROMVER_110:
			if (skip_mc) {
				PATCH_NOP(0x206ebc);
			}
			if (skip_hdd) {
				PATCH_NOP(0x206ed0);
				PATCH_BEQ_HI(0x206eda);
			}
			if (skip_forbid) {
				PATCH_NOP(0x207058);
				PATCH_NOP(0x207068);
			}
			break;
		case ROMVER_120:
			if (region != 'J') {
				if (skip_mc) {
					PATCH_NOP(0x20744c);
				}
				if (skip_hdd) {
					PATCH_NOP(0x207460);
					PATCH_BEQ_HI(0x20746a);
				}
				if (skip_forbid) {
					PATCH_NOP(0x2075e8);
					PATCH_NOP(0x2075f8);
				}
			} else {
				if (skip_mc) {
					PATCH_NOP(0x2074d4);
				}
				if (skip_hdd) {
					PATCH_NOP(0x2074e8);
					PATCH_BEQ_HI(0x2074f2);
				}
				if (skip_forbid) {
					PATCH_NOP(0x207670);
					PATCH_NOP(0x207680);
				}
			}
			break;
		case ROMVER_150:
			if (skip_mc) {
				PATCH_NOP(0x20773c);
			}
			if (skip_hdd) {
				PATCH_NOP(0x207750);
				PATCH_BEQ_HI(0x20775a);
			}
			if (skip_forbid) {
				PATCH_NOP(0x2078e8);
				PATCH_NOP(0x2078f8);
			}
			break;
		case ROMVER_160:
			if (skip_mc) {
				PATCH_NOP(0x20764c);
			}
			if (skip_hdd) {
				PATCH_BEQ_HI(0x207656);
			}
			if (skip_forbid) {
				PATCH_NOP(0x207838);
				PATCH_NOP(0x207848);
			}
			break;
		}

		args[0] = "rom0:OSDSYS";
		for (i = 0; i < argc; i++) {
			args[i + 1] = argv[i];
		}
		FlushCache(WRITEBACK_DCACHE);
		FlushCache(INVALIDATE_ICACHE);
		sceSifExitRpc();
		ExecPS2(OSDSYS_ENTRY, 0, argc + 1, args);
	} else {
		/* a later OSD takes the options itself */
		for (i = 0; i < argc; i++) {
			args[i] = argv[i];
		}
		APPEND_OPTIONS(args, i, skip_mc, skip_hdd, skip_forbid);
		sceSifExitCmd();
		ExecOSD(i, args);
	}

	return 0;
}

/* Clears [start, end) and flushes the caches. The length must be a multiple of 128 bytes. */
void clear_memory(u_long128 *start, u_long128 *end)
{
	while (start < end) {
		start[0] = 0;
		start[1] = 0;
		start[2] = 0;
		start[3] = 0;
		start[4] = 0;
		start[5] = 0;
		start[6] = 0;
		start[7] = 0;
		start += 8;
	}
	FlushCache(WRITEBACK_DCACHE);
	FlushCache(INVALIDATE_ICACHE);
}
