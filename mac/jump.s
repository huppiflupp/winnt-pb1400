/* PowerPC part of the start blob, at +0x400 of page 0, entered with r3 = logical address of the blob and Mac OS' translation on.
   The blob is scattered over physical memory: look up all pages, copy them with the MMU off to a free area, from there the
   loader to 0x800000 and the firmware to 0x900000, and enter the loader like a BootX kernel. */
	.set	PAGES, 0x14
	.set	LOADER, 0x18
	.set	FIRM, 0x1c
	.set	RAM, 0x20
	.set	LIST, 0xc00		/* physical page addresses */
	.set	INFO, 0xb80		/* boot_infos, only the memory size matters */
	.macro	mark c
	.ifdef MARK
	lis	%r14, 0x50f4
	li	%r15, \c
	stb	%r15, -0x1ffa(%r14)
	eieio
	.endif
	.endm
	.text
	.globl	_start
_start:
	mr	%r31, %r3
	mark	'A'
	mfmsr	%r17
	rlwinm	%r17, %r17, 0, 17, 15		/* EE off */
	mtmsr	%r17
	isync
	lwz	%r30, PAGES(%r31)
	li	%r20, 0
	addi	%r21, %r31, LIST-4
1:	slwi	%r3, %r20, 12
	add	%r3, %r3, %r31
	bl	xlat
	cmpwi	%r3, -1
	beq	dead
	stwu	%r3, 4(%r21)
	addi	%r20, %r20, 1
	cmpw	%r20, %r30
	blt	1b
	mark	'B'
	/* an area of 1 MB from 12 MB on that holds no page of the blob */
	lis	%r22, 0xb0
2:	addis	%r22, %r22, 0x10
	lwz	%r4, RAM(%r31)
	addis	%r5, %r22, 0x10
	cmplw	%r5, %r4
	bgt	dead
	mtctr	%r30
	addi	%r21, %r31, LIST-4
3:	lwzu	%r3, 4(%r21)
	xor	%r3, %r3, %r22
	srwi.	%r3, %r3, 20
	beq	2b
	bdnz	3b
	stw	%r4, INFO+0x4c(%r31)
	mark	'C'
	/* page 0 has to be in memory before the MMU goes off (caches are physical, so this is only a precaution) */
	li	%r4, 128
	mtctr	%r4
	mr	%r5, %r31
4:	dcbst	0, %r5
	icbi	0, %r5
	addi	%r5, %r5, 32
	bdnz	4b
	sync
	lwz	%r31, LIST(%r31)
	addi	%r9, %r31, 0x400 + (off - _start)
	mtsrr0	%r9
	rlwinm	%r9, %r17, 0, 28, 25		/* IR, DR off */
	mtsrr1	%r9
	isync
	rfi
off:	mark	'D'
	addi	%r21, %r31, LIST-4
	mr	%r5, %r22
	mr	%r20, %r30
5:	lwzu	%r4, 4(%r21)
	li	%r6, 1024
	mtctr	%r6
	addi	%r4, %r4, -4
	addi	%r5, %r5, -4
6:	lwzu	%r7, 4(%r4)
	stwu	%r7, 4(%r5)
	bdnz	6b
	addi	%r5, %r5, 4
	addic.	%r20, %r20, -1
	bne	5b
	mark	'E'
	mr	%r3, %r22
	bl	flush
	mark	'F'
	mr	%r31, %r22
	addi	%r9, %r31, 0x400 + (away - _start)
	mtctr	%r9
	bctr
away:	mark	'G'
	addi	%r4, %r31, 0x1000
	lwz	%r6, LOADER(%r31)
	lis	%r5, 0x80
	bl	copy
	lwz	%r6, FIRM(%r31)			/* r4 continues */
	lis	%r5, 0x90
	bl	copy
	lis	%r3, 0x80
	bl	flush
	lis	%r3, 0x90
	bl	flush
	mark	'H'
	addi	%r1, %r31, 0xb00
	lis	%r9, 0x80
	mtsrr0	%r9
	li	%r9, 0x1000			/* ME only */
	mtsrr1	%r9
	lis	%r3, 0x426f
	ori	%r3, %r3, 0x6f58		/* 'BooX' */
	addi	%r4, %r31, INFO
	li	%r5, 0
	sync
	isync
	rfi

/* r6 bytes (rounded up to words) from r4 to r5; r4 advances */
copy:	addi	%r6, %r6, 3
	srwi	%r6, %r6, 2
	mtctr	%r6
	addi	%r5, %r5, -4
1:	lwz	%r7, 0(%r4)
	addi	%r4, %r4, 4
	stwu	%r7, 4(%r5)
	bdnz	1b
	blr
/* 1 MB from r3: data cache to memory, instruction cache invalid */
flush:	lis	%r6, 0
	ori	%r6, %r6, 0x8000
	mtctr	%r6
1:	dcbst	0, %r3
	sync
	icbi	0, %r3
	addi	%r3, %r3, 32
	bdnz	1b
	sync
	isync
	blr
/* cannot continue: all volumes are unmounted, the user has to switch off */
dead:	mark	'X'
9:	b	9b

/* xlat: logical r3 -> physical r3 (-1 if unmapped), using the data BATs and
 * the hashed page table (read with data translation off).  Uses r3-r12, ctr. */
	.macro	batchk u, l
	mfspr	%r4, \u
	mfspr	%r5, \l
	andi.	%r6, %r4, 2			/* Vs */
	beq	9f
	rlwinm	%r6, %r4, 30, 21, 31		/* BL */
	slwi	%r6, %r6, 17
	ori	%r6, %r6, 0xffff
	oris	%r6, %r6, 1			/* mask = BL<<17 | 0x1ffff */
	andc	%r7, %r3, %r6
	andc	%r8, %r4, %r6
	rlwinm	%r8, %r8, 0, 0, 14
	cmpw	%r7, %r8
	bne	9f
	andc	%r8, %r5, %r6
	rlwinm	%r8, %r8, 0, 0, 14
	and	%r7, %r3, %r6
	or	%r3, %r8, %r7
	blr
9:
	.endm
xlat:
	batchk	536, 537
	batchk	538, 539
	batchk	540, 541
	batchk	542, 543
	mfsrin	%r4, %r3
	andis.	%r5, %r4, 0x8000		/* T: direct store */
	bne	8f
	rlwinm	%r4, %r4, 0, 8, 31		/* VSID */
	rlwinm	%r5, %r3, 20, 16, 31		/* page index */
	rlwinm	%r6, %r4, 0, 13, 31
	xor	%r6, %r6, %r5			/* primary hash */
	rlwinm	%r7, %r5, 22, 26, 31		/* API */
	slwi	%r8, %r4, 7
	or	%r8, %r8, %r7
	oris	%r8, %r8, 0x8000		/* V | VSID | H=0 | API */
	mfspr	%r9, 25				/* SDR1 */
	li	%r12, 2
1:	rlwinm	%r10, %r6, 22, 23, 31		/* hash[0:8] */
	andi.	%r11, %r9, 0x1ff
	and	%r10, %r10, %r11
	slwi	%r10, %r10, 16
	rlwinm	%r11, %r9, 0, 0, 15
	or	%r10, %r10, %r11
	rlwimi	%r10, %r6, 6, 16, 25		/* PTEG address */
	mfmsr	%r11
	rlwinm	%r4, %r11, 0, 28, 26		/* DR off */
	mtmsr	%r4
	isync
	li	%r4, 8
	mtctr	%r4
2:	lwz	%r4, 0(%r10)
	cmpw	%r4, %r8
	beq	3f
	addi	%r10, %r10, 8
	bdnz	2b
	mtmsr	%r11
	isync
	not	%r6, %r6			/* secondary hash */
	rlwinm	%r6, %r6, 0, 13, 31
	ori	%r8, %r8, 0x40
	addi	%r12, %r12, -1
	cmpwi	%r12, 0
	bne	1b
8:	li	%r3, -1
	blr
3:	lwz	%r4, 4(%r10)
	mtmsr	%r11
	isync
	rlwinm	%r4, %r4, 0, 0, 19
	rlwinm	%r3, %r3, 0, 20, 31
	or	%r3, %r3, %r4
	blr
