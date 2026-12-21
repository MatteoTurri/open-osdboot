/* libcdvd: asynchronous disc stop. */

#include <eekernel.h>
#include <sifrpc.h>
#include <libcdvd.h>
#include "libcdvd_internal.h"

int sceCdStop(void)
{
	if (sceCdNcmdDiskReady() == SCECdNotReady) {
		return 0;
	}
	if (_sceCd_ncmd_prechk(CD_NFUNC_STOP) == 0) {
		return 0;
	}
	sceCdCbfunc_num = SCECdFuncStop;
	_sceCd_c_cb_sem = 1;
	if (sceSifCallRpc(&_sceCd_cd_ncmd, CD_NCMD_STOP, SIF_RPCM_NOWAIT, 0, 0, 0, 0, _sceCd_cd_callback,
	        (void *)&sceCdCbfunc_num)
	    < 0) {
		sceCdCbfunc_num = CD_CBFUNC_IDLE;
		_sceCd_c_cb_sem = 0;
		SignalSema(_sceCd_ncmd_semid);
		return 0;
	}
	return 1;
}
