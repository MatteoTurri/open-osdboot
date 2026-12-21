/*
 * The start of the SBIOS: the kernel finds the entry and the signature in
 * the first two words, ld_boot fills in the two after them before it
 * relocates the image, and sbios() looks up each call by its number
 * (<asm/ps2/sbcall.h>) in the table that follows; a zero slot is no call.
 */

	.text
	.globl	sbios_subaddr
	.globl	sbios_machtype
	.globl	sbios_table

	.word	sbios			/* the entry: sbios(func, arg) */
	.word	0x62325350		/* "PS2b" */
sbios_subaddr:
	.word	0			/* the IOP's buffer of SIF commands */
sbios_machtype:
	.word	0			/* 0 a PlayStation 2, 1 a T10000 */
	.word	0, 0, 0, 0

sbios_table:
	/* 0-15: the SBIOS itself */
	.word	sbcall_getver
	.word	sbcall_halt
	.word	sbcall_setdve
	.word	sbcall_putchar
	.word	sbcall_getchar
	.word	sbcall_setgscrt
	.word	sbcall_setrgbyc
	.fill	9, 4, 0

	/* 16-31: SIF DMA */
	.word	sbcall_sifinit
	.word	sbcall_sifexit
	.word	sbcall_sifsetdma
	.word	sbcall_sifdmastat
	.word	sbcall_sifsetdchain
	.word	sbcall_sifdma_reserved21
	.word	sbcall_sifdma_reserved22
	.word	sbcall_sifdma_reserved23
	.fill	8, 4, 0

	/* 32-47: SIF commands */
	.word	sbcall_sifinitcmd
	.word	sbcall_sifexitcmd
	.word	sbcall_sifsendcmd
	.word	sbcall_sifcmdintrhdlr
	.word	sbcall_sifaddcmdhandler
	.word	sbcall_sifremovecmdhandler
	.word	sbcall_sifsetcmdbuffer
	.word	sbcall_sifcmd_reserved39
	.word	sbcall_sifcmd_reserved40
	.word	sbcall_sifcmd_reserved41
	.word	sbcall_sifcmd_reserved42
	.fill	5, 4, 0

	/* 48-63: SIF RPC */
	.word	sbcall_sifinitrpc
	.word	sbcall_sifexitrpc
	.word	sbcall_sifgetotherdata
	.word	sbcall_sifbindrpc
	.word	sbcall_sifcallrpc
	.word	sbcall_sifcheckstatrpc
	.word	sbcall_sifsetrpcqueue
	.word	sbcall_sifregisterrpc
	.word	sbcall_sifremoverpc
	.word	sbcall_sifremoverpcqueue
	.word	sbcall_sifgetnextrequest
	.word	sbcall_sifexecrequest
	.fill	4, 4, 0

	/* 64-79: the IOP heap */
	.word	sbcall_iophinit
	.word	sbcall_iophalloc
	.word	sbcall_iophfree
	.fill	13, 4, 0

	/* 80-111: the pads */
	.word	sbcall_padinit
	.word	sbcall_padend
	.word	sbcall_padportopen
	.word	sbcall_padportclose
	.word	sbcall_padsetmainmode
	.word	sbcall_padsetactdirect
	.word	sbcall_padsetactalign
	.word	sbcall_padinfopressmode
	.word	sbcall_padenterpressmode
	.word	sbcall_padexitpressmode
	.word	sbcall_padread
	.word	sbcall_padgetstate
	.word	sbcall_padgetreqstate
	.word	sbcall_padinfoact
	.word	sbcall_padinfocomb
	.word	sbcall_padinfomode
	.fill	16, 4, 0

	/* 112-143: the sound */
	.word	sbcall_soundinit
	.word	sbcall_soundend
	.word	sbcall_soundgreg
	.word	sbcall_soundsreg
	.word	sbcall_soundgcoreattr
	.word	sbcall_soundscoreattr
	.word	sbcall_soundtrans
	.word	sbcall_soundtransstat
	.word	sbcall_soundtranscallback
	.fill	2, 4, 0
	.word	sbcall_soundremote
	.fill	20, 4, 0

	/* 144-175: the memory cards */
	.word	sbcall_mcinit
	.word	sbcall_mcopen
	.word	sbcall_mcmkdir
	.word	sbcall_mcclose
	.word	sbcall_mcseek
	.word	sbcall_mcread
	.word	sbcall_mcwrite
	.word	sbcall_mcgetinfo
	.word	sbcall_mcgetdir
	.word	sbcall_mcformat
	.word	sbcall_mcdelete
	.word	sbcall_mcflush
	.word	sbcall_mcsetfileinfo
	.word	sbcall_mcrename
	.word	sbcall_mcunformat
	.word	sbcall_mcgetentspace
	.word	sbcall_mccall
	.fill	15, 4, 0

	/* 176-207: the CD/DVD drive */
	.word	sbcall_cdvdinit
	.word	sbcall_cdvdreset
	.word	sbcall_cdvdready
	.word	sbcall_cdvdread
	.word	sbcall_cdvdstop
	.word	sbcall_cdvdgettoc
	.word	sbcall_cdvdreadrtc
	.word	sbcall_cdvdwritertc
	.word	sbcall_cdvdmmode
	.word	sbcall_cdvdgeterror
	.word	sbcall_cdvdgettype
	.word	sbcall_cdvdtrayreq
	.word	sbcall_cdvdpowerhook
	.word	sbcall_cdvddastream
	.word	sbcall_cdvdreadsubq
	.word	sbcall_cdvdopenconfig
	.word	sbcall_cdvdcloseconfig
	.word	sbcall_cdvdreadconfig
	.word	sbcall_cdvdwriteconfig
	.word	sbcall_cdvdrcbyctl
	.fill	12, 4, 0

	/* 208-255: the remote controls */
	.word	sbcall_remoconinit
	.word	sbcall_remoconend
	.word	sbcall_remoconportopen
	.word	sbcall_remoconportclose
	.word	sbcall_remoconread
	.word	sbcall_remocon2init
	.word	sbcall_remocon2end
	.word	sbcall_remocon2portopen
	.word	sbcall_remocon2portclose
	.word	sbcall_remocon2read
	.word	sbcall_remocon2irfeature
	.fill	37, 4, 0
