#ifndef VBL_H
#define VBL_H

/*
 * Vertical blank counting, waiting and screen fades.
 */

void vbl_wait(void);
void vbl_fadein(int frames);
void vbl_fadeout(int frames);
void vbl_exit(void);
void vbl_reset(void);
int vbl_getcount(void);

#endif /* VBL_H */
