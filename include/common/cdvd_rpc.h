/* SIF commands and RPC numbers shared by the SBIOS, libcdvd and CDVDFSV. */
#ifndef CDVD_RPC_H
#define CDVD_RPC_H

#define CD_POFF_CMD 0x80000012          /* SIF command sent before power off */

/* cdvdfsv servers: the N commands (reads, seeks) complete asynchronously,
 * the S commands wait */
#define CD_SERVER_INIT          0x80000592
#define CD_SERVER_SCMD          0x80000593
#define CD_SERVER_NCMD          0x80000595
#define CD_SERVER_SEARCH        0x80000597
#define CD_SERVER_DISKREADY     0x8000059a
#define CD_SERVER_DISKREADY2    0x8000059c      /* the same, on a thread of its own */

/* requests of the S server */
#define CD_SCMD_READCLOCK       0x01
#define CD_SCMD_WRITECLOCK      0x02
#define CD_SCMD_GETDISKTYPE     0x03
#define CD_SCMD_GETERROR        0x04
#define CD_SCMD_TRAYREQ         0x05
#define CD_SCMD_RI              0x06
#define CD_SCMD_SCMD            0x0b
#define CD_SCMD_STATUS          0x0c
#define CD_SCMD_OPEN_CONFIG     0x0e
#define CD_SCMD_CLOSE_CONFIG    0x0f
#define CD_SCMD_READ_CONFIG     0x10
#define CD_SCMD_WRITE_CONFIG    0x11
#define CD_SCMD_MV              0x14
#define CD_SCMD_CTRL_ADOUT      0x15
#define CD_SCMD_BREAK           0x16
#define CD_SCMD_READ_SUBQ       0x17
#define CD_SCMD_AUTO_ADJUST     0x19
#define CD_SCMD_RM              0x1a
#define CD_SCMD_CANCEL_POFF     0x1f
#define CD_SCMD_POWEROFF        0x21
#define CD_SCMD_MMODE           0x22
#define CD_SCMD_PRIORITY        0x23
#define CD_SCMD_READ_GUID       0x24
#define CD_SCMD_TIMEOUT         0x25
#define CD_SCMD_READ_MODELID    0x26
#define CD_SCMD_DUAL_INFO       0x27
#define CD_SCMD_WRITE_WAKEUP    0x28
#define CD_SCMD_READ_WAKEUP     0x29
#define CD_SCMD_RC_BYPASS       0x30
#define CD_SCMD_REMOTE2_7       0x31
#define CD_SCMD_SEND_SCMD1D     0x32

/* requests of the N server */
#define CD_NCMD_READ            0x01
#define CD_NCMD_READ_CDDA       0x02
#define CD_NCMD_GETTOC          0x04
#define CD_NCMD_SEEK            0x05
#define CD_NCMD_STANDBY         0x06
#define CD_NCMD_STOP            0x07
#define CD_NCMD_PAUSE           0x08
#define CD_NCMD_STREAM          0x09
#define CD_NCMD_STREAM_CDDA     0x0a
#define CD_NCMD_NCMD            0x0c
#define CD_NCMD_READIOP         0x0d
#define CD_NCMD_DISKREADY       0x0e
#define CD_NCMD_READCHAIN       0x0f
#define CD_NCMD_READ_FULL       0x10
#define CD_NCMD_READ_DISK_ID    0x11
#define CD_NCMD_READ_DECODE     0x13

#endif /* CDVD_RPC_H */
