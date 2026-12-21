/* Shared remote control state codes and EE transfer sizes. */

#ifndef IOP_RMCOMMON_H
#define IOP_RMCOMMON_H

/* worker and RPC threads */
#define RM_THREAD_PRIO      46
#define RM_STACK_SIZE       0x800

/* the handshake at shutdown */
#define RM_EV_EXIT          0x01
#define RM_EV_EXITED        0x02

/* the state of the receiver */
#define RM_STATE_DISCONN            0
#define RM_STATE_FINDRM             1
#define RM_STATE_EXECCMD            2
#define RM_STATE_STABLE             3

/* the state of a request */
#define RM_RSTATE_COMPLETE          0
#define RM_RSTATE_FAILED            1
#define RM_RSTATE_BUSY              2

/* the size of the receiver's data */
#define RM_DATA_SIZE                32

/* The driver alternates EE slots. Each transfer includes 80 bytes after the 48-byte record. */
#define RM_EE_DMA_SIZE           128

#endif /* IOP_RMCOMMON_H */
