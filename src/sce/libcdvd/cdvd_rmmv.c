/* libcdvd: console model name and mechacon version. */

#include <string.h>
#include <eekernel.h>
#include <sifrpc.h>
#include <libcdvd.h>
#include "libcdvd_internal.h"

#define CD_MODEL_NAME_SIZE 16
#define CD_MECHACON_VERSION_SIZE 4

int sceCdRM(char *buffer, u_int *stat)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_RM) == 0) {
		return 0;
	}
	if (CD_SCMD_CALL(CD_SCMD_RM, 0, 0, CD_SCMD_HEADER_SIZE + CD_MODEL_NAME_SIZE) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	memcpy(buffer, UNCACHED(_sceCd_scmdrdata.scmd.data), CD_MODEL_NAME_SIZE);
	*stat = CD_SCMD_STAT;
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

int sceCdMV(u_char *buffer, u_int *stat)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_MV) == 0) {
		return 0;
	}
	if (CD_SCMD_CALL(CD_SCMD_MV, 0, 0, CD_SCMD_SHORT_REPLY_SIZE) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	memcpy(buffer, UNCACHED(_sceCd_scmdrdata.scmd.data), CD_MECHACON_VERSION_SIZE);
	*stat = CD_SCMD_STAT;
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}
