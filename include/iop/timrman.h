/* timrman: the hardware timers of the IOP. */

#ifndef IOP_TIMRMAN_H
#define IOP_TIMRMAN_H

#include <types.h>

/* the counter inputs */
#define TC_SYSCLOCK         1       /* the IOP clock */
#define TC_PIXEL            2       /* the pixel clock */
#define TC_HLINE            4       /* the horizontal blank */
#define TC_HOLD             8       /* its meaning is not known */

/* GetTimerStatus reads the 16-bit mode register. GetTimerMode returns the saved mode, including any setup flag. */
#define TM_ZERO_RETURN      0x0008  /* back to zero at the compare value */
#define TM_COMPARE_INTR     0x0010
#define TM_OVERFLOW_INTR    0x0020
#define TM_REPEAT_INTR      0x0040
#define TM_EXT_SIGNAL       0x0100  /* the pixel clock or the horizontal blank */
#define TM_PRESCALE_8       0x0200  /* counters 0-2 */
#define TM_PRESCALE_8_EX    0x2000  /* counters 3-5 */
#define TM_PRESCALE_16      0x4000  /* counters 3-5 */
#define TM_PRESCALE_256     0x6000  /* counters 3-5 */
#define TM_COMPARE_REACHED  0x0800  /* status */
#define TM_OVERFLOWED       0x1000  /* status */

/* the gate of a counter, in the mode SetupHardTimer takes: bit 0 turns it on, bits 1-2 select its mode */
#define TM_NO_GATE          0x0000
#define TM_GATE_MODE_0      0x0001
#define TM_GATE_MODE_1      0x0003
#define TM_GATE_MODE_2      0x0005
#define TM_GATE_MODE_3      0x0007

typedef u_int (*TimerHandler)(void *common);

void *GetTimersTable(void);
int AllocHardTimer(int source, int size, int prescale);
int ReferHardTimer(int source, int size, int mode, int modemask);
int FreeHardTimer(int timid);
void SetTimerMode(int timid, int mode);
int GetTimerMode(int timid);
u_int GetTimerStatus(int timid);
void SetTimerCounter(int timid, u_int count);
u_int GetTimerCounter(int timid);
void SetTimerCompare(int timid, u_int compare);
u_int GetTimerCompare(int timid);
void SetHoldMode(int holdnum, int mode);
u_int GetHoldMode(int holdnum);
u_int GetHoldReg(int holdnum);
int GetHardTimerIntrCode(int timid);
int SetTimerHandler(int timid, u_int compare, TimerHandler handler, void *common);
int SetOverflowHandler(int timid, TimerHandler handler, void *common);
int SetupHardTimer(int timid, int source, int mode, int prescale);
int StartHardTimer(int timid);
int StopHardTimer(int timid);

#endif /* IOP_TIMRMAN_H */
