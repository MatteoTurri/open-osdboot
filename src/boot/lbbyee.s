/*
 * lbbyee_stub: IOP code, LOADFILE's buffer load (load_buffer, loadfile.c)
 * without its messages. iop_patch (reboot.c) copies it into IOP memory and
 * makes LOADFILE's dispatcher call it for that request. Its object is used as
 * assembled, its .text followed by its .data: iop_patch writes the two calls
 * and the address of the data itself, with the addresses of the running
 * modload and of the copy.
 *
 * It is called with LOADFILE's request (the module's address, the length of
 * its arguments and the arguments), loads the module from memory and starts
 * it, and returns its two results.
 */

	.set	noat
	.set	noreorder

/* the request of a buffer load (Request in loadfile.c) */
	.equ	REQ_ADDR, 0
	.equ	REQ_ARGLEN, 4
	.equ	REQ_ARGS, 0x104

/* the stub's data: the id of the module, or the error, the result of its
   start, and the name it is started with */
	.equ	DATA_ID, 0
	.equ	DATA_RESULT, 4
	.equ	DATA_NAME, 8

	.text
	.globl	lbbyee
	.ent	lbbyee
lbbyee:
	addiu	$29, $29, -40
	sw	$16, 24($29)
	sw	$31, 32($29)
	move	$16, $4
	lw	$4, REQ_ADDR($4)
	jal	LoadModuleBuffer
	sw	$17, 28($29)
	lui	$17, %hi(lbbyee_data)
	bltz	$2, 1f
	ori	$17, $17, %lo(lbbyee_data)

	move	$4, $2
	addiu	$5, $17, DATA_NAME
	lw	$6, REQ_ARGLEN($16)
	addiu	$7, $16, REQ_ARGS
	addiu	$8, $17, DATA_RESULT
	jal	StartModule
	sw	$8, 16($29)
1:
	sw	$2, DATA_ID($17)
	move	$2, $17
	lw	$31, 32($29)
	lw	$17, 28($29)
	lw	$16, 24($29)
	jr	$31
	addiu	$29, $29, 40
	.end	lbbyee

	.data
lbbyee_data:
	.word	0, 0
	.asciz	"LBbyEE"
