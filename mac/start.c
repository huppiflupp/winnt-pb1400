/* "Start Windows NT": leaves Mac OS and starts Windows NT from the CF card. 68k program, built with Retro68 (see build.sh).
 * It changes nothing on any disk. All programs quit, then the Shutdown Manager restarts (volumes are unmounted); a procedure in the
 * system heap takes over at the last moment and enters the ARC firmware (jump68.s, jump.s). */
#include <Multiverse.h>

#pragma parameter __D0 LockPages(__A0, __A1)
pascal OSErr LockPages(void *address, unsigned long count) M68K_INLINE(0x7002, 0xA05C);	/* LockMemory */

enum { A_START = 128, A_WRONG, A_ERROR };

static OSErr gestalt(OSType what, long *value)
{
	register OSErr err __asm__("d0");
	register OSType w __asm__("d0") = what;
	register long v __asm__("a0");
	__asm__ volatile(".short 0xa1ad" : "=d"(w), "=a"(v) : "0"(w) : "d1", "d2", "a1", "cc", "memory");
	err = (OSErr)w;
	*value = v;
	return err;
}

static void fail(long n)
{
	Str255 s;
	NumToString(n, s);
	ParamText(s, "\p", "\p", "\p");
	StopAlert(A_ERROR, 0L);
	ExitToShell();
}

struct head { short code[8]; long magic, pages, loader, firm, ram, since; short sysvol; };

static int run(void);
/* No C library and no run-time system: this has to be the first function of the code segment (link.ld). The QuickDraw globals live
 * below A5, as the segment header in start.r reserves them. */
__attribute__((section(".text.first"))) void entry(void)
{
	register char *a5 __asm__("a5");
	__asm__ volatile("" : "=r"(a5));
	InitGraf((GrafPtr *)(a5 - 4));
	run();
	ExitToShell();
	for (;;);
}

/* Ask all programs to quit, the Finder last, and wait for them. An error: somebody is still there (a document was not saved). */
static OSErr quit_all(void)
{
	ProcessSerialNumber me, p;
	ProcessInfoRec i;
	AEAddressDesc a;
	AppleEvent ev, reply;
	EventRecord e;
	short round, others;
	long end;

	GetCurrentProcess(&me);
	for (round = 0; round < 2; round++) {
		for (end = 0; ; WaitNextEvent(everyEvent, &e, 6, 0L)) {
			others = 0;
			p.highLongOfPSN = p.lowLongOfPSN = 0;
			while (GetNextProcess(&p) == noErr) {
				i.processInfoLength = sizeof i;
				i.processName = 0L;
				i.processAppSpec = 0L;
				if (p.lowLongOfPSN == me.lowLongOfPSN && p.highLongOfPSN == me.highLongOfPSN) continue;
				if (GetProcessInformation(&p, &i) != noErr) continue;
				if (!round && (i.processSignature == 'MACS' || (i.processMode & 0x400))) continue;	/* Finder, background only */
				others++;
				if (end) continue;
				if (AECreateDesc('psn ', &p, sizeof p, &a) != noErr) continue;
				if (AECreateAppleEvent('aevt', 'quit', &a, kAutoGenerateReturnID, kAnyTransactionID, &ev) == noErr)
					AESend(&ev, &reply, kAENoReply | kAECanInteract, kAENormalPriority, 300, 0L, 0L);
			}
			if (!others) break;
			if (!end) end = TickCount() + (round ? 600 : 3600);
			if (TickCount() > end) {
				if (round) break;	/* background programs and the Finder have nothing to save */
				return -128;		/* userCanceledErr */
			}
		}
	}
	return noErr;
}

static int run(void)
{
	long v, n;
	Handle h;
	Ptr p;
	struct head *b;
	short vol;
	long dir;
	OSErr err;

	InitFonts();
	InitWindows();
	InitMenus();
	TEInit();
	InitDialogs(0L);
	InitCursor();

	if (gestalt(gestaltMachineType, &v) != noErr || v != 310) {	/* PowerBook 1400 */
		StopAlert(A_WRONG, 0L);
		return 0;
	}
	if (CautionAlert(A_START, 0L) != 1)
		return 0;

	h = GetResource('PBNT', 128);
	if (!h) fail(ResError());
	n = GetHandleSize(h);
	p = NewPtrSys(n + 4096);
	if (!p) fail(MemError());
	p = (Ptr)(((long)p + 4095) & ~4095L);		/* whole pages: jump.s looks up page by page */
	BlockMoveData(*h, p, n);
	if (gestalt(gestaltVMAttr, &v) == noErr && (v & 1)) {
		err = LockPages(p, n);			/* stay in memory */
		if (err) fail(err);
	}
	b = (struct head *)p;
	if (gestalt(gestaltPhysicalRAMSize, &b->ram) != noErr) fail(1);
	if (FindFolder(-32768, 'macs', false, &vol, &dir) != noErr) fail(2);
	b->sysvol = vol;
	b->since = TickCount();
	FlushCodeCache();
	ShutDwnInstall((ProcPtr)p, sdOnDrivers);		/* order: sdOnDrivers, sdOnUnmount, volumes unmounted, sdOnRestart */
	ShutDwnInstall((ProcPtr)(p + 4), sdOnRestart);

	err = quit_all();
	if (!err) ShutDwnStart();		/* restarts; does not come back */
	if (err) {
		ShutDwnRemove((ProcPtr)p);
		ShutDwnRemove((ProcPtr)(p + 4));
		fail(err);
	}
	return 0;
}
