/* The ATA interface: its registers in the space of SPEED, its commands and the IDENTIFY data. */

#ifndef ATAHW_H
#define ATAHW_H

#include <types.h>
#include <speedregs.h>

/* the ATA registers, 16 bits wide in the space of SPEED */
#define ATA_R_DATA          0x40
#define ATA_R_ERROR         0x42
#define ATA_R_FEATURE       ATA_R_ERROR
#define ATA_R_NSECTOR       0x44
#define ATA_R_SECTOR        0x46
#define ATA_R_LCYL          0x48
#define ATA_R_HCYL          0x4a
#define ATA_R_SELECT        0x4c
#define ATA_R_ALT_STATUS    ATA_R_CONTROL

/* the command block from the error register on */
struct ata_taskfile {
	u_short r_error;
	u_short r_nsector;
	u_short r_sector;
	u_short r_lcyl;
	u_short r_hcyl;
	u_short r_select;
	u_short r_command;
};

#define r_feature           r_error
#define r_status            r_command

#define ATA_REGS            ((volatile struct ata_taskfile *)(SPD_REGBASE + ATA_R_ERROR))

/* status */
#define ATA_STAT_ERR        0x01
#define ATA_STAT_DRQ        0x08
#define ATA_STAT_READY      0x40
#define ATA_STAT_BUSY       0x80

/* the error register */
#define ATA_ERR_ICRC        0x80    /* CRC error of an Ultra DMA transfer */

/* select */
#define ATA_SEL_DEV1        0x10
#define ATA_SEL_LBA         0x40
#define ATA_SEL_DEV(dev)    ((dev) << 4)

/* control */
#define ATA_CTL_NIEN        0x02    /* no interrupt */
#define ATA_CTL_SRST        0x04    /* software reset */

/* the devices on the bus, 0 and 1 */
#define ATA_MAX_DEVICES     2

/* the signatures a device leaves in lcyl and hcyl after a reset */
#define ATA_SIG_LCYL        0x00    /* a disk */
#define ATA_SIG_HCYL        0x00
#define ATAPI_SIG_LCYL      0x14    /* a device of the packet command set */
#define ATAPI_SIG_HCYL      0xeb

#define ATA_SECTOR_SIZE     512
#define ATA_MAX_NSECTOR     256     /* written as 0 in nsector */

/* the commands */
#define ATA_C_NOP                               0x00
#define ATA_C_CFA_REQUEST_EXTENDED_ERROR_CODE   0x03
#define ATA_C_DEVICE_RESET                      0x08
#define ATA_C_READ_SECTOR                       0x20
#define ATA_C_WRITE_SECTOR                      0x30
#define ATA_C_WRITE_LONG                        0x32
#define ATA_C_CFA_WRITE_SECTORS_WITHOUT_ERASE   0x38
#define ATA_C_READ_VERIFY_SECTOR                0x40
#define ATA_C_SEEK                              0x70
#define ATA_C_CFA_TRANSLATE_SECTOR              0x87
#define ATA_C_SCE_SECURITY_CONTROL              0x8e    /* SCE's own, ATA_SCE_* in feature */
#define ATA_C_EXECUTE_DEVICE_DIAGNOSTIC         0x90
#define ATA_C_INITIALIZE_DEVICE_PARAMETERS      0x91
#define ATA_C_DOWNLOAD_MICROCODE                0x92
#define ATA_C_PACKET                            0xa0
#define ATA_C_IDENTIFY_PACKET_DEVICE            0xa1
#define ATA_C_SMART                             0xb0    /* ATA_S_SMART_* in feature */
#define ATA_C_CFA_ERASE_SECTORS                 0xc0
#define ATA_C_READ_MULTIPLE                     0xc4
#define ATA_C_WRITE_MULTIPLE                    0xc5
#define ATA_C_SET_MULTIPLE_MODE                 0xc6
#define ATA_C_READ_DMA_EXT                      0x25    /* 48-bit LBA */
#define ATA_C_WRITE_DMA_EXT                     0x35
#define ATA_C_READ_DMA                          0xc8
#define ATA_C_WRITE_DMA                         0xca
#define ATA_C_CFA_WRITE_MULTIPLE_WITHOUT_ERASE  0xcd
#define ATA_C_GET_MEDIA_STATUS                  0xda
#define ATA_C_MEDIA_LOCK                        0xde
#define ATA_C_MEDIA_UNLOCK                      0xdf
#define ATA_C_STANDBY_IMMEDIATE                 0xe0
#define ATA_C_IDLE_IMMEDIATE                    0xe1
#define ATA_C_STANDBY                           0xe2
#define ATA_C_IDLE                              0xe3
#define ATA_C_READ_BUFFER                       0xe4
#define ATA_C_CHECK_POWER_MODE                  0xe5
#define ATA_C_SLEEP                             0xe6
#define ATA_C_FLUSH_CACHE                       0xe7
#define ATA_C_WRITE_BUFFER                      0xe8
#define ATA_C_IDENTIFY_DEVICE                   0xec
#define ATA_C_MEDIA_EJECT                       0xed
#define ATA_C_SET_FEATURES                      0xef
#define ATA_C_SECURITY_SET_PASSWORD             0xf1
#define ATA_C_SECURITY_UNLOCK                   0xf2
#define ATA_C_SECURITY_ERASE_PREPARE            0xf3
#define ATA_C_SECURITY_ERASE_UNIT               0xf4
#define ATA_C_SECURITY_FREEZE_LOCK              0xf5
#define ATA_C_SECURITY_DISABLE_PASSWORD         0xf6
#define ATA_C_READ_NATIVE_MAX_ADDRESS           0xf8
#define ATA_C_SET_MAX_ADDRESS                   0xf9

/* the subcommands of SCE SECURITY CONTROL */
#define ATA_SCE_SECURITY_READ_ID        0x20
#define ATA_SCE_SECURITY_WRITE_ID       0x30
#define ATA_SCE_IDENTIFY_DRIVE          0xec
#define ATA_SCE_SECURITY_SET_PASSWORD   0xf1
#define ATA_SCE_SECURITY_UNLOCK         0xf2
#define ATA_SCE_SECURITY_ERASE_PREPARE  0xf3
#define ATA_SCE_SECURITY_ERASE_UNIT     0xf4
#define ATA_SCE_SECURITY_FREEZE_LOCK    0xf5

/* the subcommands of SMART, and the signature it takes and returns in lcyl and hcyl */
#define ATA_S_SMART_READ_DATA                   0xd0
#define ATA_S_SMART_ENABLE_DISABLE_AUTOSAVE     0xd2
#define ATA_S_SMART_SAVE_ATTRIBUTE_VALUES       0xd3
#define ATA_S_SMART_EXECUTE_OFF_LINE_IMMEDIATE  0xd4
#define ATA_S_SMART_READ_LOG                    0xd5
#define ATA_S_SMART_WRITE_LOG                   0xd6
#define ATA_S_SMART_ENABLE_OPERATIONS           0xd8
#define ATA_S_SMART_DISABLE_OPERATIONS          0xd9
#define ATA_S_SMART_RETURN_STATUS               0xda
#define ATA_SMART_LCYL      0x4f
#define ATA_SMART_HCYL      0xc2

/* SET FEATURES: set the transfer mode, given in nsector as the type ORed with the mode */
#define ATA_SETF_XFER_MODE      0x03
#define ATA_PIO0 0
#define ATA_PIO1 1
#define ATA_PIO2 2
#define ATA_PIO3 3
#define ATA_PIO4 4
#define ATA_MWDMA0 0
#define ATA_MWDMA1 1
#define ATA_MWDMA2 2
#define ATA_UDMA0 0
#define ATA_UDMA1 1
#define ATA_UDMA2 2
#define ATA_UDMA3 3
#define ATA_UDMA4 4

#define ATA_XFER_MODE_PIO       0x08
#define ATA_XFER_MODE_MWDMA     0x20
#define ATA_XFER_MODE_UDMA      0x40

/* the words of the IDENTIFY data */
#define ATA_ID_CONFIG           0       /* bit 2: the data is incomplete */
#define ATA_ID_MODEL            27      /* 40 characters, two in a word, the first in the high byte */
#define ATA_ID_MODEL_LEN        40
#define ATA_ID_CAPS             49
#define ATA_ID_VALID            53
#define ATA_ID_MWDMA            63
#define ATA_ID_PIO              64
#define ATA_ID_CMDSET2          83      /* valid when bits 15-14 are 01 */
#define ATA_CMDSET2_VALID_MASK  0xc000
#define ATA_CMDSET2_VALID       0x4000
#define ATA_CMDSET2_LBA48       0x0400
#define ATA_ID_UDMA             88
#define ATA_ID_HWRESET          93
#define ATA_ID_SECTOTAL_LO      60      /* the sectors addressable by LBA */
#define ATA_ID_SECTOTAL_HI      61
#define ATA_ID_SECURITY_STATUS  128     /* ATA_F_SEC_* */

#endif /* ATAHW_H */
