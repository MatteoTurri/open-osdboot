/* osdsdrdrv: Sound server threads and priorities. */

#ifndef SDR_DRIVER_H
#define SDR_DRIVER_H

#include <kernel.h>
#include <sdr_rpc.h>

/* The low nibble selects the SPU2 core or MIDI port. */
#define SDR_OPCODE_MASK 0xfff0
#define SDR_TARGET_MASK 0x000f

#define SDR_PRIORITY 24
#define SDR_MIN_PRIORITY 9
#define SDR_MAX_PRIORITY 123

extern int main_priority, callback_thread_priority;
extern int main_thread_id, callback_thread_id, sdr_loop_id;

int sceSdrChangeThreadPriority(int main_pri, int callback_pri);
int driver_thread(void);
int rpc_thread(void);
int loop_thread(void);

int transfer0_handler(int core, void *arg);
int transfer1_handler(int core, void *arg);
int spu_handler(int core, void *arg);
int callback_thread(void);
int start_loop_timer(int *flag);
int stop_loop_timer(int *flag);

#endif
