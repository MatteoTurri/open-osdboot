/* libsd: the functions called on an interrupt of the SPU2. */

#include "sdpriv.h"

/* Sets the callback of the IRQ address, returns the one it replaces. */
IntrCallback sceSdSetIRQCallback(IntrCallback cb)
{
	IntrCallback old;

	old = IRQCallback;
	IRQCallback = cb;
	return old;
}

/* Sets the handler of the interrupts of the SPU2 and the argument it is given,
   returns the handler it replaces. */
sceSdSpu2IntrHandler sceSdSetSpu2IntrHandler(sceSdSpu2IntrHandler func, void *arg)
{
	sceSdSpu2IntrHandler old;

	old = Spu2IntrHandler;
	Spu2IntrHandler = func;
	Spu2IntrHandlerArg = arg;
	return old;
}
