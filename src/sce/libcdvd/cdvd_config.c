/* libcdvd: access to the configuration blocks of the mechacon (NVRAM):
 * sceCdOpenConfig, then sceCdReadConfig or sceCdWriteConfig, then
 * sceCdCloseConfig. */

#include <string.h>
#include <eekernel.h>
#include <sifrpc.h>
#include <libcdvd.h>
#include "libcdvd_internal.h"

#define CD_CONFIG_BLOCK_SIZE 15 /* CDVDMAN handles the checksum byte */
#define CD_CONFIG_MAX_BLOCKS ((int)CD_SCMD_DATA_SIZE / CD_CONFIG_BLOCK_SIZE)
#define CD_CONFIG(mode, block, nblocks) (((mode) & 0xff) | ((block) & 0xff) << 8 | ((nblocks) & 0xff) << 16)

extern int cd_nrec;                     /* block count requested at open */

int sceCdOpenConfig(int block, int mode, int nblocks, u_int *stat)
{
	u_int *arg = (u_int *)_sceCd_scmdsdata;
	int ret;

	if (nblocks > CD_CONFIG_MAX_BLOCKS) {
		return 0;
	}
	if (_sceCd_scmd_prechk(CD_SFUNC_OPEN_CONFIG) == 0) {
		return 0;
	}
	cd_nrec = nblocks;
	*arg = CD_CONFIG(mode, block, nblocks);
	sceSifWriteBackDCache(arg, sizeof(*arg));
	if (CD_SCMD_CALL(CD_SCMD_OPEN_CONFIG, arg, sizeof(*arg), CD_SCMD_HEADER_SIZE) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	*stat = CD_SCMD_STAT;
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

int sceCdCloseConfig(u_int *stat)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_CLOSE_CONFIG) == 0) {
		return 0;
	}
	if (CD_SCMD_CALL(CD_SCMD_CLOSE_CONFIG, 0, 0, CD_SCMD_HEADER_SIZE) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	cd_nrec = 0;
	*stat = CD_SCMD_STAT;
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

/* Copies all requested blocks even on a short read. Returns the count read. */
int sceCdReadConfig(void *buffer, u_int *stat)
{
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_READ_CONFIG) == 0) {
		return 0;
	}
	if (CD_SCMD_CALL(CD_SCMD_READ_CONFIG, 0, 0, CD_SCMD_BUFFER_SIZE) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	*stat = CD_SCMD_STAT;
	ret = CD_SCMD_RESULT;
	memcpy(buffer, UNCACHED(_sceCd_scmdrdata.scmd.data), cd_nrec * CD_CONFIG_BLOCK_SIZE);
	SignalSema(_sceCd_scmd_semid);
	return ret;
}

int sceCdWriteConfig(const void *buffer, u_int *stat)
{
	void *arg = _sceCd_scmdsdata;
	int ret;

	if (_sceCd_scmd_prechk(CD_SFUNC_WRITE_CONFIG) == 0) {
		return 0;
	}
	memcpy(arg, buffer, cd_nrec * CD_CONFIG_BLOCK_SIZE);
	sceSifWriteBackDCache(arg, CD_SCMD_DATA_SIZE);
	if (CD_SCMD_CALL(CD_SCMD_WRITE_CONFIG, arg, CD_SCMD_DATA_SIZE, CD_SCMD_HEADER_SIZE) < 0) {
		SignalSema(_sceCd_scmd_semid);
		return 0;
	}
	*stat = _sceCd_scmdrdata.scmd.stat;                     /* redundant as written */
	*stat = CD_SCMD_STAT;
	ret = CD_SCMD_RESULT;
	SignalSema(_sceCd_scmd_semid);
	return ret;
}
