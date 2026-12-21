/* What the two halves of SIFCMD share. */

#ifndef SIFCMDPRIV_H
#define SIFCMDPRIV_H

/* the bits of the system status flag the EE's SIF_CMDC_INIT_CMD sets */
#define STATUS_CMD_INIT     0x100   /* the EE has set up its SIF commands */
#define STATUS_RPC_INIT     0x800   /* the EE has set up its RPC */

#endif /* SIFCMDPRIV_H */
