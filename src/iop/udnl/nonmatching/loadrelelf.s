/*
 * loadrelelf() of execobj.c in assembly: its C is given there, under
 * NON_MATCHING. The symbol after it marks it as such.
 */

	.text
	.align	2
	.ent	loadrelelf
	.type	loadrelelf,@function
loadrelelf:
	.set	noreorder
	.set	nomacro
	addiu	$29,$29,-48
	sw	$21,36($29)
	move	$21,$4
	sw	$18,24($29)
	move	$18,$5
	sw	$19,28($29)
	move	$19,$21
	sw	$31,40($29)
	sw	$20,32($29)
	sw	$17,20($29)
	sw	$16,16($29)
	lw	$16,12($18)
	lw	$4,28($19)
	lw	$5,32($19)
	lw	$2,4($18)
	lw	$3,8($18)
	addu	$2,$2,$16
	addu	$3,$3,$16
	addu	$17,$19,$4
	sw	$3,8($18)
	lw	$3,32($18)
	sw	$2,4($18)
	addiu	$2,$3,1
	beqz	$2,.Lcopy
	addu	$20,$19,$5
	addu	$2,$3,$16
	sw	$2,32($18)
.Lcopy:
	lw	$5,12($18)
	lw	$4,36($17)
	lw	$6,48($17)
	jal	CopySection
	addu	$4,$19,$4
	lw	$5,52($17)
	lw	$3,48($17)
	nop
	sltu	$2,$3,$5
	beqz	$2,.Lsections
	subu	$5,$5,$3
	lw	$4,12($18)
	srl	$5,$5,0x2
	jal	ZeroSection
	addu	$4,$4,$3
.Lsections:
	lhu	$2,48($19)
	li	$12,1
	slt	$2,$12,$2
	beqz	$2,.Lreturn
	lui	$18,0xf000
	li	$25,9
	lui	$24,%hi(.Lrel_types)
	addiu	$24,$24,%lo(.Lrel_types)
	lui	$13,0xffff
	lui	$15,0x3ff
	ori	$15,$15,0xffff
	lui	$17,0xfc00
	addiu	$10,$20,40
.Lsection:
	lw	$2,4($10)
	nop
	bne	$2,$25,.Lnext_section
	nop
	lw	$3,20($10)
	lw	$2,36($10)
	nop
	bnez	$2,.Ldivided
	divu	$0,$3,$2
	break	0x7
.Ldivided:
	mflo	$11
	lw	$2,16($10)
	move	$7,$0
	blez	$11,.Lnext_section
	addu	$9,$2,$21
	addiu	$14,$11,1
	addiu	$8,$9,8
.Lrel:
	lw	$2,0($9)
	lbu	$3,-4($8)
	addu	$6,$2,$16
	sltiu	$2,$3,7
	beqz	$2,.Lnext_rel
	sll	$2,$3,0x2
	addu	$2,$2,$24
	lw	$2,0($2)
	nop
	jr	$2
	nop
.Lmips_16:
	lh	$5,0($6)
	lw	$2,0($6)
	addu	$5,$5,$16
	and	$2,$2,$13
	andi	$3,$5,0xffff
	or	$2,$2,$3
	j	.Lnext_rel
	sw	$2,0($6)
.Lmips_32:
	lw	$5,0($6)
	nop
	addu	$5,$5,$16
	j	.Lnext_rel
	sw	$5,0($6)
.Lmips_26:
	lw	$5,0($6)
	lw	$3,0($6)
	and	$2,$5,$15
	sll	$5,$2,0x2
	and	$2,$6,$18
	or	$5,$5,$2
	addu	$5,$5,$16
	and	$3,$3,$17
	sll	$2,$5,0x4
	srl	$2,$2,0x6
	or	$3,$3,$2
	j	.Lnext_rel
	sw	$3,0($6)
.Lmips_hi16:
	lw	$4,0($8)
	addiu	$8,$8,8
	addiu	$9,$9,8
	addiu	$7,$7,1
	lh	$5,0($6)
	addu	$4,$4,$16
	lh	$3,0($4)
	sll	$2,$5,0x10
	addu	$5,$2,$3
	addu	$5,$5,$16
	srl	$2,$5,0xf
	addiu	$2,$2,1
	srl	$2,$2,0x1
	lw	$3,0($6)
	andi	$2,$2,0xffff
	and	$3,$3,$13
	or	$3,$3,$2
	sw	$3,0($6)
	lw	$2,0($4)
	andi	$3,$5,0xffff
	and	$2,$2,$13
	or	$2,$2,$3
	sw	$2,0($4)
.Lnext_rel:
	addiu	$7,$7,1
	addiu	$8,$8,8
	slt	$2,$7,$11
	bnez	$2,.Lrel
	addiu	$9,$9,8
.Lnext_section:
	lhu	$2,48($19)
	addiu	$12,$12,1
	slt	$2,$12,$2
	bnez	$2,.Lsection
	addiu	$10,$10,40
.Lreturn:
	lw	$31,40($29)
	lw	$21,36($29)
	lw	$20,32($29)
	lw	$19,28($29)
	lw	$18,24($29)
	lw	$17,20($29)
	lw	$16,16($29)
	jr	$31
	addiu	$29,$29,48
	.set	macro
	.set	reorder
	.end	loadrelelf
	.size	loadrelelf,. - loadrelelf
loadrelelf.NON_MATCHING:

	.rdata
	.align	2
.Lrel_types:
	.word	.Lnext_rel
	.word	.Lmips_16
	.word	.Lmips_32
	.word	.Lnext_rel
	.word	.Lmips_26
	.word	.Lmips_hi16
	.word	.Lnext_rel

	.text
