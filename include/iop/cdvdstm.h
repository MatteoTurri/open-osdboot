/* The streaming interface between cdvdman, cdvdfsv and cdvdstm. */

#ifndef IOP_CDVDSTM_H
#define IOP_CDVDSTM_H

#include <cdvdman.h>

/* a request to the cdrom_stm device of cdvdstm */
typedef struct {
	u_int posszarg1;        /* starting sector, or buffer sectors for STM_INIT */
	u_int posszarg2;        /* the size requested, or bank count for STM_INIT */
	void *buffer;
	u_int cmdid;            /* STM_* */
	sceCdRMode rmode;
	u_int error;            /* the error of the stream, returned */
} cdstm_devctl;

/* the devctl requests of cdrom_stm */
#define STM_DEVCTL          0x4393  /* a command of the stream into IOP memory; sizes in bytes */
#define STM_DEVCTL_READ     0x4394  /* a read of posszarg2 sectors, blocking if cmdid is STM_READ */
#define STM_DEVCTL_EE       0x4396  /* a command of the stream to the EE; sizes in sectors */

#define STM_START           1
#define STM_READ            1       /* STM_DEVCTL_READ: wait until all is read */
#define STM_FETCH           2
#define STM_STOP            3
#define STM_SEEK            4
#define STM_INIT            5
#define STM_STAT            6
#define STM_PAUSE           7
#define STM_RESUME          8
#define STM_SEEKF           9

/* The sector copy shared with cdvdman. Returns the byte count. */
u_int optimized_memcpy(void *dst, const void *src, u_int n);

#endif /* IOP_CDVDSTM_H */
