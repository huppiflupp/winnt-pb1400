| 68k part of the start blob (page 0): two procedures for the Shutdown Manager, installed by start.c.
| +0 (sdOnDrivers, comes first): unmount every volume except the startup volume. The Shutdown Manager then does not see the PC Card
|    any more and has no reason to eject it.
| +4 (sdOnRestart, the last step, the startup volume has been unmounted): enter the PowerPC code in supervisor mode through the
|    reset escape of the 68k emulator (the same way the PB1400 boot menu starts NetBSD).
| No global symbols here: the code is taken from the object file without linking.
| MARK=1 ./build.sh: progress marks at the unused I/O address 0x50f3e006, MAME only (see tools/steuer.lua, /hd/fang)
	.macro	mark c
	.ifdef MARK
	move.b	#\c,0x50f3e006
	.endif
	.endm
	.text
_start:
	bra.w	unmount
	bra.w	jump
	.org	0x10
magic:	.ascii	"PBNT"
pages:	.long	0		| +0x14 number of 4 KB pages
loader:	.long	0		| +0x18 length of the loader
firm:	.long	0		| +0x1c length of the firmware
ram:	.long	0		| +0x20 memory size
since:	.long	0		| +0x24 tick count of the installation
sysvol:	.word	0		| +0x28 startup volume

| still our restart? (otherwise somebody has cancelled it, and this one is a later, ordinary restart)
fresh:	move.l	0x16a,%d0
	sub.l	since(%pc),%d0
	cmp.l	#18000,%d0	| 5 minutes
	rts
unmount:
	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	mark	'a'
	bsr	fresh
	bhi	9f
	move.l	0x358,%a2	| VCB queue
1:	move.l	%a2,%d0
	beq	9f
	move.l	%a2,%a3
	move.l	(%a2),%a2
	move.w	78(%a3),%d3	| vcbVRefNum
	cmp.w	sysvol(%pc),%d3
	beq	1b
	lea	-80(%sp),%sp
	move.l	%sp,%a0
	clr.l	18(%a0)		| no name
	move.w	%d3,22(%a0)
	.word	0xa013		| FlushVol
	move.l	%sp,%a0
	clr.l	18(%a0)
	move.w	%d3,22(%a0)
	.word	0xa00e		| UnmountVol
	lea	80(%sp),%sp
	bra	1b
9:	mark	'b'
	movem.l	(%sp)+,%d0-%d7/%a0-%a6
	rts

jump:	movem.l	%d0-%d7/%a0-%a6,-(%sp)
	mark	'c'
	bsr	fresh
	bhi	9b
	lea	_start(%pc),%a3
	move.l	pages(%pc),%d0	| every page must be mapped when the PowerPC code looks up its physical address
	move.l	%a3,%a0
1:	tst.b	(%a0)
	lea	4096(%a0),%a0
	subq.l	#1,%d0
	bne	1b
	mark	'd'
	ori.w	#0x0700,%sr	| interrupts off
	move.l	%sp,%d0
	and.l	#0xfffffc00,%d0
	move.l	%d0,%sp
	move.w	#0xbf,%d0
1:	clr.l	-(%sp)
	dbra	%d0,1b
	lea	0x400(%a3),%a0
	move.l	%a0,0xfc(%sp)	| PowerPC program counter
	move.l	%a3,0x100+3*8+4(%sp)	| r3
	move.l	#0x47617279,%a0
	move.l	#0x05051956,%a1
	move.l	#0x0000c000,%d0
	moveq	#0,%d2
	mark	'e'
	reset
	move.l	%sp,-(%sp)
2:	.word	0xfe03
	beq	2b
