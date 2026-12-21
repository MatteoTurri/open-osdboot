/* libcdvd: command locks and RPC buffers shared with cdvd000. */

#ifndef LIBCDVD_INTERNAL_H
#define LIBCDVD_INTERNAL_H

#include <stddef.h>
#include <eekernel.h>
#include <libcdvd.h>
#include <sifrpc.h>
#include <cdvdfsv.h>

#define UNCACHED(p) ((void *)((u_int)(p) | 0x20000000))

#define CD_BIND_DELAY           0x100000    /* the wait between two tries to bind a server */
#define CD_SYNC_WAIT            0
#define CD_SYNC_CHECK           1
#define CD_READY_REGISTER       8           /* read the drive's READY register */
#define CD_CBFUNC_IDLE          0
#define CD_CBFUNC_SILENT        11          /* a function number whose end wakes no one */

/* The semaphore diagnostics identify EE functions separately from the IOP's RPC numbers. */
enum {
	CD_NFUNC_SEARCH = 1,
	CD_NFUNC_DISKREADY = 2,
	CD_NFUNC_STOP = 11,
	CD_NFUNC_APPLY = 14
};

enum {
	CD_SFUNC_GETDISKTYPE = 1,
	CD_SFUNC_RM = 5,
	CD_SFUNC_MV = 10,
	CD_SFUNC_READCLOCK = 15,
	CD_SFUNC_OPEN_CONFIG = 20,
	CD_SFUNC_CLOSE_CONFIG = 21,
	CD_SFUNC_READ_CONFIG = 22,
	CD_SFUNC_WRITE_CONFIG = 23,
	CD_SFUNC_APPLY = 25,
	CD_SFUNC_MMODE = 34
};

#define CD_SCMD_HEADER_SIZE      offsetof(struct cd_sreply, data)
#define CD_SCMD_DATA_SIZE        sizeof(_sceCd_scmdrdata.scmd.data)
#define CD_SCMD_BUFFER_SIZE      sizeof(struct cd_sreply)
#define CD_SCMD_SHORT_REPLY_SIZE 16

extern int SCE_CD_debug;
extern volatile int _sceCd_ncmd_semid;
extern volatile int _sceCd_scmd_semid;
extern volatile int _sceCd_c_cb_sem;
extern volatile int sceCdCbfunc_num;
extern sceSifClientData _sceCd_cd_ncmd;
extern union cd_rpc_reply _sceCd_scmdrdata;
extern u_char _sceCd_scmdsdata[CD_SCMD_BUFFER_SIZE];
extern sceSifClientData _sceCd_cd_scmd;

#define DPRINTF(args) { \
	if (SCE_CD_debug > 0) { \
		scePrintf args; \
	} \
}

#define CD_SCMD_CALL(cmd, src, len, rsize) \
    sceSifCallRpc(&_sceCd_cd_scmd, (cmd), 0, (src), (len), &_sceCd_scmdrdata, (rsize), 0, 0)
#define CD_SCMD_RESULT (*(int *)UNCACHED(&_sceCd_scmdrdata.scmd.result))
#define CD_SCMD_STAT   (*(u_int *)UNCACHED(&_sceCd_scmdrdata.scmd.stat))

void CB_DelayTh(int id, u_short time, void *sema);
int PowerOffCB(void);
void _sceCd_cd_callback(void *data);
int _sceCd_ncmd_prechk(int func);
int sceCdNcmdDiskReady(void);
int _sceCd_scmd_prechk(int func);

#endif /* LIBCDVD_INTERNAL_H */
