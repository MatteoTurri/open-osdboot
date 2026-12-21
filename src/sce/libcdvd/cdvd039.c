/* libcdvd: real-time clock of the drive. */

#include <string.h>
#include <eekernel.h>
#include <sifrpc.h>
#include <libcdvd.h>
#include "libcdvd_internal.h"

int sceCdReadClock(sceCdCLOCK *rtc)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_READCLOCK) == 0) {
		return 0;
	}
	DPRINTF(("Libcdvd call Clock read 1\n"));
	if (CD_SCMD_CALL(CD_SCMD_READCLOCK, 0, 0, CD_SCMD_SHORT_REPLY_SIZE) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	memcpy(rtc, UNCACHED(&_sceCd_scmdrdata.rtc.clock), sizeof(sceCdCLOCK));
	DPRINTF(("Libcdvd call Clock read 2\n"));
	ret = *(int *)UNCACHED(&_sceCd_scmdrdata.rtc.result);
	SignalSema(_sceCd_scmd_semid);
	return ret;
}
