#ifndef DISPENV_H
#define DISPENV_H

/*
 * Display and double buffer environments of the GS for the VESA and DTV
 * display modes, after the libgraph defaults.
 */

#include <libgraph.h>

void gs_def_dispenv(sceGsDispEnv *disp, short psm, short w, short h, short dx, short dy);
void gs_def_dbuff(sceGsDBuff *db, short psm, short w, short h, short ztest, short zpsm, short clear);

#endif /* DISPENV_H */
