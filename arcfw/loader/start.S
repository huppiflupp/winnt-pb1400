/* Loader for the ARC firmware: entered like a BootX kernel (big-endian, MMU off, r3 = 'BooX', r4 = boot_infos).
   Sets 16 bpp, describes the hardware, switches the 603e to little-endian and enters the firmware, which has
   already been placed at its address with every doubleword byte-reversed (see mkelf.py). */
	.text
	.globl _start
_start:
	mfmsr 9
	rlwinm 9,9,0,17,15		/* EE off */
	mtmsr 9
	isync
	/* The caches come from Mac OS, switched on and full of modified lines. Push everything out by reading 64 KB, then
	   invalidate both caches and switch them on, and drop all address translations. */
	lis 5,0x0080
	li 6,2048
	mtctr 6
0:	lwz 7,0(5)
	addi 5,5,32
	bdnz 0b
	sync
	mfspr 7,1008			/* HID0 */
	ori 7,7,0xc000			/* ICE, DCE */
	ori 8,7,0x0c00			/* ICFI, DCFI */
	isync
	mtspr 1008,8
	isync
	sync
	mtspr 1008,7
	isync
	li 6,32
	mtctr 6
	li 5,0
0:	tlbie 5
	addi 5,5,0x1000
	bdnz 0b
	tlbsync
	sync
	isync
	li 10,0
	lwz 11,0x4c(4)			/* boot_infos: table of (start, size), first start is 0; mac/ puts the size itself here */
	cmpwi 11,0
	bne 3f
	lwz 11,0x50(4)
3:
	srwi 12,11,20
	cmplwi 12,16
	blt 0f
	cmplwi 12,64
	ble 1f
0:	lis 11,MEMSIZE@h
1:	lis 5,0x50f2			/* ECSC: 16 bits per pixel */
	li 6,4
	stb 6,0x12(5)
	eieio
	/* clear the screen, it still shows the boot menu in another pixel format */
	lwz 5,0x30(4)
	lis 6,960000/32@h
	ori 6,6,960000/32@l
	mtctr 6
4:	li 6,0
	stw 6,0(5)
	stw 6,4(5)
	stw 6,8(5)
	stw 6,12(5)
	stw 6,16(5)
	stw 6,20(5)
	stw 6,24(5)
	stw 6,28(5)
	dcbf 0,5
	addi 5,5,32
	bdnz 4b
	sync
	/* all exceptions: endless loop, for a big- and a little-endian CPU */
	li 6,0x20
	mtctr 6
	li 5,0
	lis 6,0x4800
2:	stw 6,4(5)
	stw 6,0(5)
	dcbst 0,5
	sync
	icbi 0,5
	addi 5,5,0x100
	bdnz 2b
	/* clear .bss */
	lis 5,BSS_START@h
	ori 5,5,BSS_START@l
	lis 6,BSS_WORDS@h
	ori 6,6,BSS_WORDS@l
	mtctr 6
	addi 5,5,-4
3:	stwu 10,4(5)
	bdnz 3b
	/* hardware description, words swapped within doublewords */
	lis 3,hwdesc@h
	ori 3,3,hwdesc@l
	stw 11,4(3)			/* 0 MemoryLength */
	lis 6,0x50f0
	stw 6,0(3)			/* 1 MacIoStart */
	lis 6,8333333@h
	ori 6,6,8333333@l
	stw 6,12(3)			/* 2 DecrementerFrequency */
	stw 10,8(3)			/* 3 MrFlags */
	stw 10,20(3)			/* 4, 5 no USB */
	stw 10,16(3)
	lis 6,0x6000
	stw 6,28(3)			/* 6 FrameBufferBase */
	li 6,800
	stw 6,24(3)			/* 7 width */
	li 6,600
	stw 6,36(3)			/* 8 height */
	li 6,1600
	stw 6,32(3)			/* 9 stride */
	stw 10,44(3)			/* 10, 11 no ramdisk */
	stw 10,40(3)
	/* write everything back: 0x800000..0xa00000 */
	lis 5,0x0080
	lis 6,1
	mtctr 6
4:	dcbf 0,5
	icbi 0,5
	addi 5,5,32
	bdnz 4b
	sync
	isync
	/* enter the firmware: ILE while still big-endian, then LE through rfi */
	mfmsr 7
	lis 8,1
	or 7,7,8
	mtmsr 7
	isync
	ori 7,7,1
	rlwinm 7,7,0,28,25		/* IR, DR off */
	mtsrr1 7
	lis 8,FW_ENTRY@h
	ori 8,8,FW_ENTRY@l
	mtsrr0 8
	rfi
	nop
	nop
	.balign 32
hwdesc:	.space 64
