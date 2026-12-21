/* libsd: the functions called at the end of a transfer. */

#include "sdpriv.h"

IntrCallback volatile TransCallback[2];

/* Sets the callback of the end of a transfer on channel, returns the one it replaces. */
IntrCallback sceSdSetTransCallback(u_short channel, IntrCallback cb)
{
	IntrCallback old;

	old = TransCallback[channel];
	TransCallback[channel] = cb;
	return old;
}

/* Sets the handler of the end of a transfer on channel and the argument it is
   given, returns the handler it replaces. */
sceSdTransIntrHandler sceSdSetTransIntrHandler(int channel, sceSdTransIntrHandler func, void *arg)
{
	sceSdTransIntrHandler old;

	old = TransIntrHandlers[channel];
	TransIntrHandlers[channel] = func;
	TransIntrData[channel].arg = arg;
	return old;
}
