/* vblank: waiting for the vertical blank. */

#ifndef IOP_VBLANK_H
#define IOP_VBLANK_H

void WaitVblankStart(void);

/* the edges of the vertical blank a handler is called at */
#define VB_START            0
#define VB_END              1

/* handlers called at the start or the end of the vertical blank, by priority */
int RegisterVblankHandler(int edge, int priority, int (*handler)(void *), void *arg);
int ReleaseVblankHandler(int edge, int (*handler)(void *));

#endif /* IOP_VBLANK_H */
