/* atad: the ATA driver used by the HDD partition driver. */

#ifndef IOP_ATAD_H
#define IOP_ATAD_H

#include <types.h>

enum {
	ATA_DEVICE_DISK,
	ATA_DEVICE_ATAPI,
	ATA_DEVICE_UNKNOWN
};

/* what sceAtaInit() found on each of the two devices */
typedef struct {
	int exists;
	int has_packet;         /* ATA_DEVICE_* */
	u_int total_sectors;
	u_int security_status;  /* word 128 of the IDENTIFY data, ATA_F_SEC_* */
} ata_devinfo_t;

/* security_status */
#define ATA_F_SEC_ENABLED   0x02    /* a password is set */
#define ATA_F_SEC_LOCKED    0x04

/* the errors of the functions below */
#define ATA_RES_ERR_NOTREADY    -501
#define ATA_RES_ERR_TIMEOUT     -502
#define ATA_RES_ERR_IO          -503
#define ATA_RES_ERR_NODATA      -504
#define ATA_RES_ERR_NODEV       -505
#define ATA_RES_ERR_CMD         -506
#define ATA_RES_ERR_LOCKED      -509
#define ATA_RES_ERR_ICRC        -510    /* the data was corrupted on the cable */

#define ATA_PASSWORD_SIZE   32      /* the password of sceAtaSecurityUnLock() */

/* the dir of sceAtaDmaTransfer() */
#define ATA_DIR_READ        0
#define ATA_DIR_WRITE       1

ata_devinfo_t *sceAtaInit(int device);
int sceAtaSoftReset(void);
int sceAtaExecCmd(void *buf, u_int blkcount, u_short feature, u_short nsector, u_short sector, u_short lcyl,
    u_short hcyl, u_short select, u_short command);
int sceAtaWaitResult(void);
int sceAtaGetError(void);
int sceAtaDmaTransfer(int device, void *buf, u_int lba, u_int nsectors, int dir);
int sceAtaSecuritySetPassword(int device, void *password);
int sceAtaSecurityUnLock(int device, void *password);
int sceAtaSecurityEraseUnit(int device);
int sceAtaIdle(int device, int period);
int sceAtaGetSceId(int device, void *data);
int sceAtaSmartReturnStatus(int device);
int sceAtaSmartSaveAttr(int device);
int sceAtaFlushCache(int device);

#endif /* IOP_ATAD_H */
