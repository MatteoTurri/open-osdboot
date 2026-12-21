/* The limits and timings of the stream readers: CDVDMAN 2.27 has the IOP's
 * and CDVDFSV 2.27 the EE's, CDVDSTM has both. */
#ifndef IOP_CDVDSTREAM_H
#define IOP_CDVDSTREAM_H

#define MAX_BANKS           512
#define STREAM_INACTIVE     0x111   /* read with no active stream */

/* EE stream replies pack the sector count below the error code. */
#define STREAM_ERROR_SHIFT  16
#define STREAM_COUNT_MASK   ((1 << STREAM_ERROR_SHIFT) - 1)

/* The first completion starts filling the ring. A fast seek also resets it. */
#define STREAM_STARTING     1
#define STREAM_SEEKING      2

/* Approach a failed read one group of sectors at a time. */
#define RETRY_COUNT         3
#define RETRY_SECTORS       16
#define START_TIMEOUT_MS    15000
#define RETRY_DELAY_MS      200
#define FULL_DELAY_MS       8       /* wait for the reader to free a bank */
#define DMA_RETRY_US        500     /* wait for space in the SIF DMA queue */

#endif /* IOP_CDVDSTREAM_H */
