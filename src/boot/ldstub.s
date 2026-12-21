/*
 * ld_stub: copied by ld_boot into the boot header at the bottom of kernel
 * memory and called there with that header, once the kernel image is in
 * place. It clears the kernel's .bss and jumps to its entry point with the
 * three arguments of the header.
 */

	.set	noat
	.set	noreorder

/* struct boot_header (loader.c) */
	.equ	BH_ENTRY, 0
	.equ	BH_BSS_START, 4
	.equ	BH_BSS_END, 8
	.equ	BH_ARG, 12

	.data
	.globl	ld_stub
ld_stub:
	move	$8, $4
	lw	$5, BH_BSS_START($8)
	lw	$6, BH_BSS_END($8)
	sw	$0, 0($5)
1:
	addiu	$5, $5, 4
	sltu	$1, $5, $6
	nop
	nop
	nop
	bnel	$1, $0, 1b
	sw	$0, 0($5)

	lw	$4, BH_ARG + 0($8)
	lw	$5, BH_ARG + 4($8)
	lw	$6, BH_ARG + 8($8)
	lw	$8, BH_ENTRY($8)
	jr	$8
	nop
	.globl	ld_stub_end
ld_stub_end:
