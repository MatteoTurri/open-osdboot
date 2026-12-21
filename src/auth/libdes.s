/*
 * libdes: DES on 64-bit registers, its permutations, S-boxes and key
 * schedule, and a base64 encoder.
 */

	.set	noat
	.set	noreorder

	.text

/* u_long des_ip(u_long block): the initial permutation, as five swaps of bit groups */
	.align	4
	.globl	des_ip
	.ent	des_ip
des_ip:
	dsll32	$9, $4, 0		/* $8: the high word, $9: the low one */
	dsrl32	$8, $4, 0
	dsrl32	$9, $9, 0
	lui	$11, 0x0f0f
	dsrl	$10, $8, 4
	ori	$11, $11, 0x0f0f
	xor	$10, $10, $9
	and	$10, $10, $11
	dsll	$12, $10, 4
	ori	$11, $0, 0xffff
	xor	$8, $8, $12
	xor	$9, $9, $10
	dsrl	$10, $8, 16
	xor	$10, $10, $9
	and	$10, $10, $11
	lui	$11, 0x3333
	dsll	$12, $10, 16
	xor	$9, $9, $10
	xor	$8, $8, $12
	dsrl	$10, $9, 2
	ori	$11, $11, 0x3333
	xor	$10, $10, $8
	and	$10, $10, $11
	dsll	$12, $10, 2
	lui	$11, 0x00ff
	xor	$9, $9, $12
	xor	$8, $8, $10
	dsrl	$10, $9, 8
	ori	$11, $11, 0x00ff
	xor	$10, $10, $8
	and	$10, $10, $11
	lui	$11, 0x5555
	dsll	$12, $10, 8
	xor	$8, $8, $10
	xor	$9, $9, $12
	dsrl	$10, $8, 1
	ori	$11, $11, 0x5555
	xor	$10, $10, $9
	and	$10, $10, $11
	dsll	$12, $10, 1
	xor	$8, $8, $12
	xor	$9, $9, $10
	dsll32	$8, $8, 0
	jr	$31
	or	$2, $8, $9
	.end	des_ip

/* u_long des_fp(u_long block): the final permutation, the swaps of des_ip in reverse */
	.align	4
	.globl	des_fp
	.ent	des_fp
des_fp:
	dsll32	$8, $4, 0		/* $8: the low word, $9: the high one */
	dsrl32	$9, $4, 0
	dsrl32	$8, $8, 0
	lui	$11, 0x5555
	dsrl	$10, $9, 1
	ori	$11, $11, 0x5555
	xor	$10, $10, $8
	and	$10, $10, $11
	lui	$11, 0x00ff
	dsll	$12, $10, 1
	xor	$8, $8, $10
	xor	$9, $9, $12
	dsrl	$10, $8, 8
	ori	$11, $11, 0x00ff
	xor	$10, $10, $9
	and	$10, $10, $11
	dsll	$12, $10, 8
	lui	$11, 0x3333
	xor	$8, $8, $12
	xor	$9, $9, $10
	dsrl	$10, $8, 2
	ori	$11, $11, 0x3333
	xor	$10, $10, $9
	and	$10, $10, $11
	dsll	$12, $10, 2
	xor	$9, $9, $10
	xor	$8, $8, $12
	dsrl	$10, $9, 16
	ori	$11, $0, 0xffff
	xor	$10, $10, $8
	and	$10, $10, $11
	dsll	$12, $10, 16
	lui	$11, 0x0f0f
	xor	$9, $9, $12
	xor	$8, $8, $10
	dsrl	$10, $9, 4
	ori	$11, $11, 0x0f0f
	xor	$10, $10, $8
	and	$10, $10, $11
	dsll	$12, $10, 4
	xor	$8, $8, $10
	xor	$9, $9, $12
	dsll32	$9, $9, 0
	jr	$31
	or	$2, $8, $9
	.end	des_fp

/* u_long des_expand(u_long r): the expansion of the high word to 48 bits, a table entry for each bit set */
	.align	4
	.globl	des_expand
	.ent	des_expand
des_expand:
	lui	$9, %hi(des_expand_tab)
	addiu	$9, $9, %lo(des_expand_tab)
	addiu	$8, $9, 32 * 8
	move	$2, $0
	dsrl32	$4, $4, 0
	.align	3
1:					/* four bits a pass */
	ld	$14, 0($9)
	andi	$10, $4, 0x1
	ld	$15, 8($9)
	dsrl	$4, $4, 1
	ld	$24, 16($9)
	andi	$11, $4, 0x1
	ld	$25, 24($9)
	dsrl	$4, $4, 1
	move	$3, $0
	andi	$12, $4, 0x1
	move	$5, $0
	dsrl	$4, $4, 1
	move	$6, $0
	andi	$13, $4, 0x1
	move	$7, $0
	dsrl	$4, $4, 1
	movn	$3, $14, $10
	movn	$5, $15, $11
	movn	$6, $24, $12
	movn	$7, $25, $13
	addiu	$9, $9, 4 * 8
	or	$2, $2, $3
	or	$2, $2, $5
	or	$2, $2, $6
	bne	$8, $9, 1b
	or	$2, $2, $7
	jr	$31
	nop
	.end	des_expand

/* u_long des_perm(u_long x): the permutation P of the high word, a table entry for each bit set */
	.align	4
	.globl	des_perm
	.ent	des_perm
des_perm:
	lui	$9, %hi(des_perm_tab)
	addiu	$9, $9, %lo(des_perm_tab)
	addiu	$8, $9, 32 * 4
	move	$2, $0
	dsrl32	$4, $4, 0
	.align	3
1:					/* four bits a pass */
	lw	$14, 0($9)
	andi	$10, $4, 0x1
	lw	$15, 4($9)
	dsrl	$4, $4, 1
	lw	$24, 8($9)
	andi	$11, $4, 0x1
	lw	$25, 12($9)
	dsrl	$4, $4, 1
	move	$3, $0
	andi	$12, $4, 0x1
	move	$5, $0
	dsrl	$4, $4, 1
	move	$6, $0
	andi	$13, $4, 0x1
	move	$7, $0
	dsrl	$4, $4, 1
	movn	$3, $14, $10
	movn	$5, $15, $11
	movn	$6, $24, $12
	movn	$7, $25, $13
	addiu	$9, $9, 4 * 4
	or	$2, $2, $3
	or	$2, $2, $5
	or	$2, $2, $6
	bne	$8, $9, 1b
	or	$2, $2, $7
	jr	$31
	dsll32	$2, $2, 0		/* into the high word */
	.end	des_perm

/* u_long des_sbox(u_long x): the eight S-boxes on the 48 low bits, the result in the high word */
	.align	4
	.globl	des_sbox
	.ent	des_sbox
des_sbox:
	lui	$10, %hi(des_sbox_tab)
	addiu	$10, $10, %lo(des_sbox_tab)
	andi	$11, $4, 0x3f		/* six bits for each box, four out */
	dsrl	$4, $4, 6
	addu	$11, $11, $10
	move	$2, $0
	lbu	$12, 0($11)
	andi	$11, $4, 0x3f
	dsll32	$12, $12, 0
	addu	$11, $11, $10
	or	$2, $2, $12
	dsrl	$4, $4, 6
	lbu	$12, 64($11)
	andi	$11, $4, 0x3f
	dsll32	$12, $12, 4
	addu	$11, $11, $10
	or	$2, $2, $12
	dsrl	$4, $4, 6
	lbu	$12, 128($11)
	andi	$11, $4, 0x3f
	dsll32	$12, $12, 8
	addu	$11, $11, $10
	or	$2, $2, $12
	dsrl	$4, $4, 6
	lbu	$12, 192($11)
	andi	$11, $4, 0x3f
	dsll32	$12, $12, 12
	addu	$11, $11, $10
	or	$2, $2, $12
	dsrl	$4, $4, 6
	lbu	$12, 256($11)
	andi	$11, $4, 0x3f
	dsll32	$12, $12, 16
	addu	$11, $11, $10
	or	$2, $2, $12
	dsrl	$4, $4, 6
	lbu	$12, 320($11)
	andi	$11, $4, 0x3f
	dsll32	$12, $12, 20
	addu	$11, $11, $10
	or	$2, $2, $12
	dsrl	$4, $4, 6
	lbu	$12, 384($11)
	andi	$11, $4, 0x3f
	dsll32	$12, $12, 24
	addu	$11, $11, $10
	or	$2, $2, $12
	lbu	$12, 448($11)
	dsll32	$12, $12, 28
	jr	$31
	or	$2, $2, $12
	.end	des_sbox

/* void des_setkey(u_long ks[16], u_long key): the 16 round keys of a key */
	.align	4
	.globl	des_setkey
	.ent	des_setkey
des_setkey:
	li	$8, 56			/* PC1: 56 bits */
	li	$9, 1
	lui	$10, %hi(des_pc1_tab)
	addiu	$10, $10, %lo(des_pc1_tab)
	dsll32	$11, $9, 31
	move	$2, $0
	.align	3
1:
	lbu	$12, 0($10)
	dsllv	$12, $9, $12
	and	$12, $5, $12
	move	$13, $0
	movn	$13, $11, $12
	or	$2, $2, $13
	addiu	$8, $8, -1
	addiu	$10, $10, 0x1
	bnez	$8, 1b
	dsrl	$11, $11, 1
	dsrl32	$24, $2, 4		/* C */
	lui	$6, 0x0fff
	dsrl	$25, $2, 8		/* D */
	ori	$6, $6, 0xffff
	and	$25, $25, $6
	li	$3, 16			/* the rounds */
	.align	3
2:					/* rounds 1, 2, 9 and 16 rotate by one, the others by two */
	sltiu	$2, $3, 0xf
	beqz	$2, 3f
	li	$2, 8
	beq	$2, $3, 3f
	li	$2, 1
	beq	$2, $3, 3f
	srl	$12, $24, 26
	srl	$13, $25, 26
	sll	$24, $24, 2
	sll	$25, $25, 2
	andi	$12, $12, 0x3
	b	4f
	andi	$13, $13, 0x3
3:
	srl	$12, $24, 27
	srl	$13, $25, 27
	sll	$24, $24, 1
	sll	$25, $25, 1
	andi	$12, $12, 0x1
	andi	$13, $13, 0x1
4:
	or	$24, $24, $12
	or	$25, $25, $13
	and	$24, $24, $6
	and	$25, $25, $6
	dsll32	$5, $24, 4
	dsll	$10, $25, 8
	or	$5, $5, $10
	li	$8, 48			/* PC2: 48 bits */
	lui	$10, %hi(des_pc2_tab)
	addiu	$10, $10, %lo(des_pc2_tab)
	dsll32	$11, $9, 31
	move	$2, $0
	.align	3
5:
	lbu	$12, 0($10)
	dsllv	$12, $9, $12
	and	$12, $5, $12
	move	$13, $0
	movn	$13, $11, $12
	or	$2, $2, $13
	addiu	$8, $8, -1
	addiu	$10, $10, 0x1
	bnez	$8, 5b
	dsrl	$11, $11, 1
	addiu	$3, $3, -1
	sd	$2, 0($4)
	bnez	$3, 2b
	addiu	$4, $4, 0x8
	jr	$31
	nop
	.end	des_setkey

/* int base64_encode(char *dst, const u_char *src, int len): returns the length of the string written */
	.align	4
	.globl	base64_encode
	.ent	base64_encode
base64_encode:
	beqz	$6, 2f
	move	$2, $0
	lui	$8, %hi(base64_chars)
	addiu	$8, $8, %lo(base64_chars)
	li	$9, '='		/* the pad of a short group */
1:					/* three bytes in, four characters out */
	lbu	$10, 0($5)
	sltiu	$14, $6, 0x2
	lbu	$11, 1($5)
	sltiu	$15, $6, 0x3
	lbu	$12, 2($5)
	sll	$10, $10, 16
	movn	$11, $0, $14
	movn	$12, $0, $15
	sll	$11, $11, 8
	or	$10, $10, $12
	or	$10, $10, $11
	andi	$13, $10, 0x3f
	srl	$12, $10, 6
	srl	$11, $10, 12
	srl	$10, $10, 18
	andi	$11, $11, 0x3f
	addu	$10, $10, $8
	addu	$11, $11, $8
	lbu	$10, 0($10)
	andi	$12, $12, 0x3f
	lbu	$11, 0($11)
	addu	$12, $12, $8
	addu	$13, $13, $8
	lbu	$12, 0($12)
	lbu	$13, 0($13)
	movn	$12, $9, $14
	sb	$10, 0($4)
	movn	$13, $9, $15
	sb	$11, 1($4)
	addiu	$5, $5, 0x3
	sb	$12, 2($4)
	addiu	$6, $6, -3
	sb	$13, 3($4)
	addiu	$2, $2, 0x4
	bgtz	$6, 1b
	addiu	$4, $4, 0x4
2:
	jr	$31
	sb	$0, 0($4)		/* the string ends */
	.end	base64_encode

/* The tables, each on a line of the data cache. */
	.rdata
	.align	6
des_expand_tab:			/* the bits each bit of the high word goes to */
	.dword	0x8000000000020000
	.dword	0x0000000000040000
	.dword	0x0000000000080000
	.dword	0x0000000000500000
	.dword	0x0000000000a00000
	.dword	0x0000000001000000
	.dword	0x0000000002000000
	.dword	0x0000000014000000
	.dword	0x0000000028000000
	.dword	0x0000000040000000
	.dword	0x0000000080000000
	.dword	0x0000000500000000
	.dword	0x0000000a00000000
	.dword	0x0000001000000000
	.dword	0x0000002000000000
	.dword	0x0000014000000000
	.dword	0x0000028000000000
	.dword	0x0000040000000000
	.dword	0x0000080000000000
	.dword	0x0000500000000000
	.dword	0x0000a00000000000
	.dword	0x0001000000000000
	.dword	0x0002000000000000
	.dword	0x0014000000000000
	.dword	0x0028000000000000
	.dword	0x0040000000000000
	.dword	0x0080000000000000
	.dword	0x0500000000000000
	.dword	0x0a00000000000000
	.dword	0x1000000000000000
	.dword	0x2000000000000000
	.dword	0x4000000000010000

	.align	6
des_perm_tab:			/* the bit each bit of the S-boxes' output goes to */
	.word	0x00000800, 0x00020000, 0x00000020, 0x08000000
	.word	0x02000000, 0x00000400, 0x00100000, 0x00000001
	.word	0x00002000, 0x00200000, 0x00000008, 0x10000000
	.word	0x20000000, 0x00000080, 0x00040000, 0x01000000
	.word	0x80000000, 0x00400000, 0x00001000, 0x00000040
	.word	0x04000000, 0x00000004, 0x00010000, 0x00000100
	.word	0x00004000, 0x40000000, 0x00000010, 0x00080000
	.word	0x00000002, 0x00000200, 0x00008000, 0x00800000

	.align	6
des_sbox_tab:			/* 64 entries for each box, in the order des_sbox takes them */
	.byte	13,  1,  2, 15,  8, 13,  4,  8,  6, 10, 15,  3, 11,  7,  1,  4
	.byte	10, 12,  9,  5,  3,  6, 14, 11,  5,  0,  0, 14, 12,  9,  7,  2
	.byte	 7,  2, 11,  1,  4, 14,  1,  7,  9,  4, 12, 10, 14,  8,  2, 13
	.byte	 0, 15,  6, 12, 10,  9, 13,  0, 15,  3,  3,  5,  5,  6,  8, 11
	.byte	 4, 13, 11,  0,  2, 11, 14,  7, 15,  4,  0,  9,  8,  1, 13, 10
	.byte	 3, 14, 12,  3,  9,  5,  7, 12,  5,  2, 10, 15,  6,  8,  1,  6
	.byte	 1,  6,  4, 11, 11, 13, 13,  8, 12,  1,  3,  4,  7, 10, 14,  7
	.byte	10,  9, 15,  5,  6,  0,  8, 15,  0, 14,  5,  2,  9,  3,  2, 12
	.byte	12, 10,  1, 15, 10,  4, 15,  2,  9,  7,  2, 12,  6,  9,  8,  5
	.byte	 0,  6, 13,  1,  3, 13,  4, 14, 14,  0,  7, 11,  5,  3, 11,  8
	.byte	 9,  4, 14,  3, 15,  2,  5, 12,  2,  9,  8,  5, 12, 15,  3, 10
	.byte	 7, 11,  0, 14,  4,  1, 10,  7,  1,  6, 13,  0, 11,  8,  6, 13
	.byte	 2, 14, 12, 11,  4,  2,  1, 12,  7,  4, 10,  7, 11, 13,  6,  1
	.byte	 8,  5,  5,  0,  3, 15, 15, 10, 13,  3,  0,  9, 14,  8,  9,  6
	.byte	 4, 11,  2,  8,  1, 12, 11,  7, 10,  1, 13, 14,  7,  2,  8, 13
	.byte	15,  6,  9, 15, 12,  0,  5,  9,  6, 10,  3,  4,  0,  5, 14,  3
	.byte	 7, 13, 13,  8, 14, 11,  3,  5,  0,  6,  6, 15,  9,  0, 10,  3
	.byte	 1,  4,  2,  7,  8,  2,  5, 12, 11,  1, 12, 10,  4, 14, 15,  9
	.byte	10,  3,  6, 15,  9,  0,  0,  6, 12, 10, 11,  1,  7, 13, 13,  8
	.byte	15,  9,  1,  4,  3,  5, 14, 11,  5, 12,  2,  7,  8,  2,  4, 14
	.byte	10, 13,  0,  7,  9,  0, 14,  9,  6,  3,  3,  4, 15,  6,  5, 10
	.byte	 1,  2, 13,  8, 12,  5,  7, 14, 11, 12,  4, 11,  2, 15,  8,  1
	.byte	13,  1,  6, 10,  4, 13,  9,  0,  8,  6, 15,  9,  3,  8,  0,  7
	.byte	11,  4,  1, 15,  2, 14, 12,  3,  5, 11, 10,  5, 14,  2,  7, 12
	.byte	15,  3,  1, 13,  8,  4, 14,  7,  6, 15, 11,  2,  3,  8,  4, 14
	.byte	 9, 12,  7,  0,  2,  1, 13, 10, 12,  6,  0,  9,  5, 11, 10,  5
	.byte	 0, 13, 14,  8,  7, 10, 11,  1, 10,  3,  4, 15, 13,  4,  1,  2
	.byte	 5, 11,  8,  6, 12,  7,  6, 12,  9,  0,  3,  5,  2, 14, 15,  9
	.byte	14,  0,  4, 15, 13,  7,  1,  4,  2, 14, 15,  2, 11, 13,  8,  1
	.byte	 3, 10, 10,  6,  6, 12, 12, 11,  5,  9,  9,  5,  0,  3,  7,  8
	.byte	 4, 15,  1, 12, 14,  8,  8,  2, 13,  4,  6,  9,  2,  1, 11,  7
	.byte	15,  5, 12, 11,  9,  3,  7, 14,  3, 10, 10,  0,  5,  6,  0, 13

	.align	6
des_pc1_tab:			/* the key bit of each bit of C and D */
	.byte	 7, 15, 23, 31, 39, 47, 55, 63
	.byte	 6, 14, 22, 30, 38, 46, 54, 62
	.byte	 5, 13, 21, 29, 37, 45, 53, 61
	.byte	 4, 12, 20, 28,  1,  9, 17, 25
	.byte	33, 41, 49, 57,  2, 10, 18, 26
	.byte	34, 42, 50, 58,  3, 11, 19, 27
	.byte	35, 43, 51, 59, 36, 44, 52, 60

	.align	6
des_pc2_tab:			/* the bit of C and D of each bit of a round key */
	.byte	50, 47, 53, 40, 63, 59, 61, 36
	.byte	49, 58, 43, 54, 41, 45, 52, 60
	.byte	38, 56, 48, 57, 37, 44, 51, 62
	.byte	23, 12, 33, 27, 17,  9, 34, 24
	.byte	13, 19, 31, 16, 20, 15, 25,  8
	.byte	30, 11, 18, 22, 14, 28, 35, 32

	.ascii	"PsIIlibdes  ...."	/* the version of the library */

	.align	6
base64_chars:
	.asciz	"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
