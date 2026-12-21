/*
 * CDVDMAN: optimized_memcpy(), the copy of the data read from the disc.
 * Whole words go first one by one, up to a multiple of 12, then 12 at a
 * time; the 0 to 3 bytes left go last. A source or destination that is not
 * word-aligned is read or written with the unaligned word instructions.
 * Returns n.
 */

	.set	noreorder
	.set	noat
	.text

/* a word from the source: aligned, or not */
	.macro	LDA reg, off
	lw	\reg, \off($5)
	.endm
	.macro	LDU reg, off
	lwl	\reg, \off+3($5)
	lwr	\reg, \off($5)
	.endm

/* a word to the destination: aligned, or not */
	.macro	STA reg, off
	sw	\reg, \off($4)
	.endm
	.macro	STU reg, off
	swl	\reg, \off+3($4)
	swr	\reg, \off($4)
	.endm

/* the words of n, with the loads ld and the stores st */
	.macro	COPYWORDS ld, st
	srl	$7, $6, 2
	addiu	$1, $0, 12
	div	$0, $7, $1
	mflo	$7			/* blocks of 12 words */
	mfhi	$3			/* single words */
	beqz	$3, 2f
	nop
1:
	\ld	$2, 0
	addiu	$3, $3, -1
	\st	$2, 0
	addiu	$5, $5, 4
	bnez	$3, 1b
	addiu	$4, $4, 4
	beqz	$7, bytes
	nop
2:
	\ld	$2, 0
	\ld	$3, 4
	\ld	$8, 8
	\ld	$9, 12
	\ld	$10, 16
	\ld	$11, 20
	\ld	$12, 24
	\ld	$13, 28
	\ld	$14, 32
	\ld	$15, 36
	\ld	$24, 40
	\ld	$25, 44
	addiu	$7, $7, -1
	\st	$2, 0
	\st	$3, 4
	\st	$8, 8
	\st	$9, 12
	\st	$10, 16
	\st	$11, 20
	\st	$12, 24
	\st	$13, 28
	\st	$14, 32
	\st	$15, 36
	\st	$24, 40
	\st	$25, 44
	addiu	$5, $5, 48
	bnez	$7, 2b
	addiu	$4, $4, 48
	.endm

/* u_int optimized_memcpy(void *dst, const void *src, u_int n): dst in $4, src in $5, n in $6 */
	.globl	optimized_memcpy
	.ent	optimized_memcpy
optimized_memcpy:
	srl	$7, $6, 2
	beqz	$7, bytes
	or	$7, $4, $5
	andi	$7, $7, 3
	bnez	$7, unaligned
	nop
	COPYWORDS LDA, STA
	j	bytes
	nop

unaligned:
	andi	$7, $4, 3
	beqz	$7, oneunaligned
	andi	$7, $5, 3
	beqz	$7, oneunaligned
	nop
	COPYWORDS LDU, STU
	j	bytes
	nop

oneunaligned:
	andi	$7, $4, 3
	beqz	$7, srcunaligned
	nop
	COPYWORDS LDA, STU
	j	bytes
	nop

srcunaligned:
	COPYWORDS LDU, STA

bytes:
	andi	$3, $6, 3
	beqz	$3, 2f
	nop
1:
	lb	$2, 0($5)
	addiu	$3, $3, -1
	sb	$2, 0($4)
	addiu	$5, $5, 1
	bnez	$3, 1b
	addiu	$4, $4, 1
2:
	addu	$2, $6, $0
	jr	$31
	nop
	.end	optimized_memcpy
