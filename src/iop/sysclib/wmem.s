/*
 * SYSCLIB: _wmemcopy() and _wmemset(), the copy and the fill of whole words
 * that memcpy() and memset() use when the addresses and the size allow it.
 * The size n is in bytes. Process (n / 4) & 3 words individually, then
 * four words at a time.
 */

	.set	noreorder
	.set	noat
	.text

/* void *_wmemcopy(void *dest, const void *src, int n) */
	.globl	_wmemcopy
	.ent	_wmemcopy
_wmemcopy:
	addu	$2, $4, $0
	srl	$6, $6, 2		/* n in words */
	blez	$6, 3f
	nop
	addu	$8, $0, $0	/* words done */
	andi	$3, $6, 3
	beqz	$3, 2f
	nop
1:
	lw	$9, 0($5)
	addiu	$5, $5, 4
	sw	$9, 0($4)
	addiu	$4, $4, 4
	addiu	$8, $8, 1
	bne	$3, $8, 1b
	nop
	beq	$8, $6, 3f
	nop
2:
	lw	$9, 0($5)
	lw	$10, 4($5)
	lw	$11, 8($5)
	lw	$12, 12($5)
	sw	$9, 0($4)
	sw	$10, 4($4)
	sw	$11, 8($4)
	sw	$12, 12($4)
	addiu	$8, $8, 4
	addiu	$5, $5, 16
	bne	$8, $6, 2b
	addiu	$4, $4, 16
3:
	jr	$31
	nop
	.end	_wmemcopy

/* void *_wmemset(void *s, int c, int n): c is the whole word to store */
	.globl	_wmemset
	.ent	_wmemset
_wmemset:
	addu	$2, $4, $0
	srl	$6, $6, 2		/* n in words */
	blez	$6, 3f
	nop
	addu	$8, $0, $0	/* words done */
	andi	$3, $6, 3
	beqz	$3, 2f
	nop
1:
	sw	$5, 0($4)
	addiu	$4, $4, 4
	addiu	$8, $8, 1
	bne	$3, $8, 1b
	nop
	beq	$8, $6, 3f
	nop
2:
	sw	$5, 0($4)
	sw	$5, 4($4)
	sw	$5, 8($4)
	sw	$5, 12($4)
	addiu	$8, $8, 4
	bne	$8, $6, 2b
	addiu	$4, $4, 16
3:
	jr	$31
	nop
	.end	_wmemset
