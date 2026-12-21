/*
 * THREADMAN: the number of the lowest bit set in a word, which picks the
 * highest priority that has a thread ready. Four bits at a time, the last
 * four through a table of their lowest set bit packed in a word.
 */

	.set	noreorder
	.set	noat
	.text

/* int firstbit(u_int bits): bits must not be 0 */
	.globl	firstbit
	.ent	firstbit
firstbit:
	addiu	$2, $0, -4
1:
	sll	$7, $4, 28		/* the next four bits, at the top: 0 if none is set */
	srl	$4, $4, 4
	beqz	$7, 1b
	addi	$2, $2, 4
	srl	$4, $7, 26		/* the low three of them, times 4 */
	andi	$4, $4, 0x1c
	lui	$7, 0x0102		/* the lowest bit set in 0 to 7, a nibble each; 3 for 0, which stands for 8 */
	ori	$7, $7, 0x0103
	srlv	$7, $7, $4
	andi	$7, $7, 0xf
	add	$2, $2, $7
	jr	$31
	nop
	.end	firstbit
