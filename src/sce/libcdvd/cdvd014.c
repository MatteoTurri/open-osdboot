/* libcdvd: disc type reported by the drive. */

#include <eekernel.h>
#include <sifrpc.h>
#include <libcdvd.h>
#include "libcdvd_internal.h"

int sceCdGetDiskType(void)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_GETDISKTYPE) == 0) {
		return 0;
	}
	if (CD_SCMD_CALL(CD_SCMD_GETDISKTYPE, 0, 0, sizeof(ret)) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}
