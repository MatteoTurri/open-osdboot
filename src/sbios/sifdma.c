/* The SBIOS calls on SIF DMA. */

#include "sif.h"

int sbcall_sifinit(void *arg)
{
	return sceSifInit();
}

int sbcall_sifexit(void *arg)
{
	sceSifExit();
	return 0;
}

int sbcall_sifsetdma(struct sb_sifsetdma_arg *arg)
{
	return sceSifSetDma(arg->sdd, arg->len);
}

int sbcall_sifdmastat(struct sb_sifdmastat_arg *arg)
{
	return sceSifDmaStat(arg->id);
}

int sbcall_sifsetdchain(void *arg)
{
	sceSifSetDChain();
	return 0;
}

int sbcall_sifdma_reserved21(void *arg)
{
	return 0;
}

int sbcall_sifdma_reserved22(void *arg)
{
	return 0;
}

int sbcall_sifdma_reserved23(void *arg)
{
	return 0;
}
