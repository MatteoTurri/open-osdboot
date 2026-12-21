/* CDVDMAN: the registers of the drive. */

#ifndef CDVDREG_H
#define CDVDREG_H

#include <types.h>

static volatile u_char *const cdvdreg = (volatile u_char *)0xbf402000;

#define CDVDreg_NCOMMAND    cdvdreg[0x04]   /* the N-command to run */
#define CDVDreg_READY       cdvdreg[0x05]   /* read: the state of the N-commands */
#define CDVDreg_NDATAIN     cdvdreg[0x05]   /* write: a byte of their parameters */
#define CDVDreg_ERROR       cdvdreg[0x06]   /* read: the error of the last N-command */
#define CDVDreg_HOWTO       cdvdreg[0x06]   /* write: how the data of a read is transferred */
#define CDVDreg_ABORT       cdvdreg[0x07]   /* write 1 to stop the N-command running */
#define CDVDreg_PWOFF       cdvdreg[0x08]   /* the interrupts: read the pending ones, write those handled */
#define CDVDreg_SUBQ_CTRL   cdvdreg[0x09]   /* cleared before the Q subchannel is read */
#define CDVDreg_STATUS      cdvdreg[0x0a]   /* SCECdStat* */
#define CDVDreg_TRAY        cdvdreg[0x0b]   /* bit 0: the tray has been open */
#define CDVDreg_SUBQ_SECTOR cdvdreg[0x0c]   /* the position of the head, in BCD */
#define CDVDreg_SUBQ_SEC    cdvdreg[0x0d]
#define CDVDreg_SUBQ_MIN    cdvdreg[0x0e]
#define CDVDreg_RETRYSPD    cdvdreg[0x13]   /* low 4 bits: a speed for the retry of a failed read */
#define CDVDreg_TYPE        cdvdreg[0x0f]   /* the type of the disc */
#define CDVDreg_SCOMMAND    cdvdreg[0x16]   /* the S-command to run */
#define CDVDreg_SDATAIN     cdvdreg[0x17]   /* read: the state of the S-commands; write: a parameter byte */
#define CDVDreg_SDATAOUT    cdvdreg[0x18]   /* a byte of the reply */
#define CDVDreg_KEY(n)      cdvdreg[0x30 + (n)] /* the key of the disc, XORed with CDVDreg_KEYXOR */
#define CDVDreg_KEYSTATE    cdvdreg[0x38]   /* bit 2: the key has been read */
#define CDVDreg_KEYXOR      cdvdreg[0x39]
#define CDVDreg_DEC         cdvdreg[0x3a]   /* the decryption of the data read */

#define CDVD_TRAY_CHANGED   0x01    /* CDVDreg_TRAY */
#define CDVD_TRAY_OPEN      0x08    /* CDVD_SUBCMD_TRAYSTAT */
#define CDVD_RETRY_SPEED    0x0f    /* CDVDreg_RETRYSPD */
#define CDVD_KEY_VALID      0x04    /* CDVDreg_KEYSTATE */

/* CDVDreg_READY */
#define CDVD_READY_ERROR    0x01
#define CDVD_READY_BUSY     0x80    /* an N-command is running */
#define CDVD_READY_DRDY     0x40    /* the drive is ready */

/* CDVDreg_PWOFF */
#define CDVD_INTR_NCMD      0x01    /* an N-command has ended */
#define CDVD_INTR_OTHER     0x02
#define CDVD_INTR_POWEROFF  0x04    /* the power button has been pressed */

/* CDVDreg_SDATAIN */
#define CDVD_SDATAIN_BUSY   0x80    /* an S-command is running */
#define CDVD_SDATAIN_20     0x20
#define CDVD_SDATAIN_EMPTY  0x40    /* nothing left in the reply */

/* the CHCR of DMA channel 3 that starts a transfer of blocks from the drive */
#define CDVD_DMA_CHCR_START 0x41000200

/* CDVDreg_HOWTO encodes the DMA block length in words, zero for 32. */
#define CDVD_DMA_MODE(words) (0x80 | ((words) & 0x1f))

/* the N-commands (CDVDreg_NCOMMAND) */
#define CDVD_NCMD_NOP       0x00
#define CDVD_NCMD_01        0x01
#define CDVD_NCMD_STANDBY   0x02
#define CDVD_NCMD_STOP      0x03
#define CDVD_NCMD_PAUSE     0x04
#define CDVD_NCMD_SEEK      0x05
#define CDVD_NCMD_READ      0x06    /* sectors of a CD */
#define CDVD_NCMD_READCDDA  0x07    /* sectors of an audio CD */
#define CDVD_NCMD_READDVD   0x08    /* sectors of a DVD, with their headers */
#define CDVD_NCMD_GETTOC    0x09
#define CDVD_NCMD_0B        0x0b
#define CDVD_NCMD_READKEY   0x0c    /* the key of the disc, into CDVDreg_KEY() */
#define CDVD_NCMD_READFULL  0x0e    /* sectors of an audio CD, with their C2 error pointers */

/* the S-commands (CDVDreg_SCOMMAND) */
#define CDVD_SCMD_READSUBQ      0x02
#define CDVD_SCMD_SUBCMD        0x03    /* the first parameter byte selects one of CDVD_SUBCMD_* */
#define CDVD_SCMD_TRAYSTAT      0x05    /* clears the record of the tray having been opened */
#define CDVD_SCMD_TRAYCTRL      0x06    /* opens or closes the tray */
#define CDVD_SCMD_READCLOCK     0x08
#define CDVD_SCMD_WRITECLOCK    0x09
#define CDVD_SCMD_POWEROFF      0x0f
#define CDVD_SCMD_READILINKID   0x12
#define CDVD_SCMD_ADOUT         0x14    /* the digital audio output */
#define CDVD_SCMD_AUTOADJUST    0x16
#define CDVD_SCMD_READMODEL     0x17    /* 8 bytes of the model name, from the offset given */
#define CDVD_SCMD_CANCELPOFFRDY 0x1b
#define CDVD_SCMD_1D            0x1d
#define CDVD_SCMD_REMOTE2_7     0x1f
#define CDVD_SCMD_WRITEWAKEUP   0x21
#define CDVD_SCMD_READWAKEUP    0x22
#define CDVD_SCMD_RCBYPASS      0x24
#define CDVD_SCMD_OPENCONFIG    0x40
#define CDVD_SCMD_READCONFIG    0x41
#define CDVD_SCMD_WRITECONFIG   0x42
#define CDVD_SCMD_CLOSECONFIG   0x43

/* the subcommands of CDVD_SCMD_SUBCMD */
#define CDVD_SUBCMD_VERSION     0x00    /* the version of the mechanism controller */
#define CDVD_SUBCMD_TRAYSTAT    0x30    /* the state of the tray, also without a disc */
#define CDVD_SUBCMD_CONSOLEID   0x45    /* the ID of the console, 8 bytes */

#endif /* CDVDREG_H */
