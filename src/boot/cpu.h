#ifndef CPU_H
#define CPU_H

/*
 * The CP0 Status register, and the caches flushed before the jump into
 * the kernel.
 */

#define EE_CACHE_LINE_SIZE      64
#define EE_QUADWORD_SHIFT       4
#define EE_QUADWORD_SIZE        (1 << EE_QUADWORD_SHIFT)

/* Status bits */
#define SR_IE           0x00000001      /* interrupts enabled */
#define SR_KSU_USER     0x00000010      /* user mode */

/* cleared together for kernel mode with interrupts off */
#define SR_KERNEL_DI    (SR_KSU_USER | SR_IE)

int cpu_get_status(void);
int cpu_set_status(int sr);

void icache_flush(void);
void dcache_flush(void);

#endif /* CPU_H */
