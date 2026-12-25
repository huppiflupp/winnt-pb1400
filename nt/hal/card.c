// PC Card service for the two TREX slots: detects insertion and removal while the system runs, powers a card, reads its CIS and
// switches it to I/O mode. Drivers look at the PB_CARD structures; they never touch the TREX registers.
// Register protocol as measured on the real machine, see docs/PORTING.md.
#include "halp.h"
#define TREX(s, r)	PB8(0x1c000 + 0x10 * (s) + (r))
#define ON 0x19		// configuration of a running slot; + 4: card interrupt, + 0x20: attribute memory
#define STEP_MS 100

static PB_CARD Card[2];
static struct { UCHAR Phase, Count, Config; } Slot[2];
static BOOLEAN Started, Running;
static KTIMER Timer; static KDPC Dpc; static KSPIN_LOCK Lock;

static void Ack(ULONG s) { TREX(s, 7) = 0xff; TREX(s, 3) = 0xff; TREX(s, 4) = 0xff; TREX(s, 5) = 0xff; EIEIO(); }
#define ATTR(o)	(*(volatile UCHAR *)((ULONG)(c->Attr + (o)) ^ 7))

static void Identify(ULONG s) {
	PPB_CARD c = &Card[s]; ULONG i, k, n, q; UCHAR Function = 0;
	c->Cor = 0; c->Vendor = c->Product = 0; c->Index = 0; c->Name[0] = 0; c->Kind = PB_CARD_OTHER;
	TREX(s, 1) = ON | 0x20; EIEIO();
	for (i = 0, k = 0; k < 64 && i < 0x3f0; k++) {
		UCHAR t = ATTR(i); n = ATTR(i + 2);
		if (t == 0xff) break;
		if (!t) { i += 2; continue; }
		if (t == 0x20) { c->Vendor = ATTR(i + 4) | ATTR(i + 6) << 8; c->Product = ATTR(i + 8) | ATTR(i + 10) << 8; }
		if (t == 0x21) Function = ATTR(i + 4);
		if (t == 0x1b && !c->Index) c->Index = ATTR(i + 4) & 0x3f;
		if (t == 0x1a) for (q = 0; q <= (ULONG)(ATTR(i + 4) & 3); q++) c->Cor |= ATTR(i + 8 + 2 * q) << (8 * q);
		if (t == 0x15) {	// manufacturer and product name
			ULONG j = 0; BOOLEAN Gap = FALSE;
			for (q = 2; q < n && j < sizeof c->Name - 2; q++) {
				UCHAR ch = ATTR(i + 4 + 2 * q);
				if (ch == 0xff) break;
				if (!ch) { if (Gap) break; Gap = TRUE; if (j) c->Name[j++] = ' '; } else c->Name[j++] = ch;
			}
			c->Name[j] = 0;
		}
		i += 4 + 2 * n;
	}
	if (c->Cor && c->Cor < 0x11ffe) {
		if (Function == 4) { c->Kind = PB_CARD_DISK; c->Index = 1; }
		else if (c->Vendor == 0x101 && c->Product == 0x574) c->Kind = PB_CARD_3C574;
		else if (Function == 6 || !Function) { c->Kind = PB_CARD_NE2000; c->Index = 0x20; }
		if (c->Kind != PB_CARD_OTHER) { ATTR(c->Cor) = 0x40 | c->Index; EIEIO(); }	// level interrupt
	}
	TREX(s, 1) = Slot[s].Config = ON; EIEIO();	// attribute memory off, otherwise I/O does not reach the card
	TREX(s, 9) = 0; TREX(s, 7) = 0; EIEIO();
	HalSerialPrint(s ? "card: slot 1: " : "card: slot 0: "); HalSerialPrint(c->Name[0] ? c->Name : "unnamed");
	HalSerialPrint(c->Kind == PB_CARD_DISK ? " (disk)\n" : c->Kind == PB_CARD_3C574 ? " (3C574)\n" : c->Kind == PB_CARD_NE2000 ? " (NE2000)\n" : " (no driver)\n");
}
static ULONG Fresh;	// counts down after a change in a slot
static void Step(ULONG s) {
	PPB_CARD c = &Card[s];
	if (Slot[s].Phase != 5 && !(TREX(s, 5) & 0x0c)) Fresh = 100;
	if (TREX(s, 5) & 0x0c) {	// card detect lines
		if (c->State != PB_CARD_EMPTY) {
			c->State = PB_CARD_EMPTY; c->Kind = 0; c->Serial++;
			TREX(s, 1) = Slot[s].Config = ON; TREX(s, 2) = 0; EIEIO(); Ack(s); TREX(s, 9) = 0; TREX(s, 7) = 0; EIEIO();
			HalSerialPrint(s ? "card: slot 1 empty\n" : "card: slot 0 empty\n");
		}
		Slot[s].Phase = Slot[s].Count = 0;
		return;
	}
	switch (Slot[s].Phase) {
	case 0:		// inserted: let the contacts settle; a card that the firmware has started keeps running
		if (c->State == PB_CARD_EMPTY) c->State = PB_CARD_BUSY;
		if (TREX(s, 2) & 2 && (TREX(s, 5) & 3) == 3) { Slot[s].Phase = 4; break; }
		if (++Slot[s].Count < 4) break;
		TREX(s, 1) = ON; EIEIO(); KeStallExecutionProcessor(50); TREX(s, 2) = 2; EIEIO();
		Slot[s].Phase = 1; Slot[s].Count = 0; break;
	case 1:		// powering up
		if ((TREX(s, 5) & 3) == 3) { Slot[s].Phase = 2; Slot[s].Count = 0; }
		else if (++Slot[s].Count > 20) {
			TREX(s, 2) = 0; EIEIO(); Slot[s].Phase = 5; c->State = PB_CARD_BAD; HalSerialPrint("card: not ready\n");
		}
		break;
	case 2:
		TREX(s, 1) = ON; EIEIO(); Ack(s);	// powering up has cleared bit 0
		Slot[s].Phase = 3; break;
	case 3:		// the CIS becomes readable about 300 ms later
		if (++Slot[s].Count > 3) Slot[s].Phase = 4;
		break;
	case 4: Identify(s); Slot[s].Phase = 6; Slot[s].Count = 0; break;
	case 6:		// a real CF card needs time after the switch to I/O mode; an access that is too early ends in a bus error
		if (++Slot[s].Count < 3) break;
		Ack(s); TREX(s, 9) = 0; TREX(s, 7) = 0; EIEIO();
		c->Serial++; c->State = PB_CARD_READY; Slot[s].Phase = 5; break;
	}
}
static void Tick(PKDPC D, PVOID C, PVOID A, PVOID B) {
	LARGE_INTEGER t; ULONG s;
	if (Fresh) Fresh--;
	for (s = 0; s < 2; s++) Step(s);
	t.QuadPart = -10000 * STEP_MS; KeSetTimer(&Timer, t, &Dpc);
}
// PASSIVE_LEVEL. The first call looks at the slots at once and waits until every inserted card is ready (boot from CF).
PPB_CARD HalPbCard(ULONG s) {
	if (!Started) {
		PHYSICAL_ADDRESS p; ULONG i, k;
		Started = TRUE; p.HighPart = 0;
		for (i = 0; i < 2; i++) {
			p.LowPart = 0x80000000u + i * 0x08000000u; Card[i].Attr = MmMapIoSpace(p, 0x12000, FALSE);
			p.LowPart += 0x04000000; Card[i].Io = MmMapIoSpace(p, 0x1000, FALSE);
			if (!Card[i].Attr || !Card[i].Io) return NULL;
			Card[i].Io += 0x300;
		}
		Running = TRUE;
		for (i = 0; i < 40; i++) {
			Step(0); Step(1);
			if (Card[0].State != PB_CARD_BUSY && Card[1].State != PB_CARD_BUSY) break;
			for (k = 0; k < STEP_MS * 20; k++) KeStallExecutionProcessor(50);
		}
		KeInitializeTimer(&Timer); KeInitializeDpc(&Dpc, Tick, NULL); Tick(NULL, NULL, NULL, NULL);
	}
	return s < 2 ? &Card[s] : NULL;
}
// Card interrupt on or off; only with a connected handler, otherwise the line stays active forever.
void HalPbCardInterrupt(ULONG s, BOOLEAN Enable) {
	KIRQL Old;
	KeRaiseIrql(HIGH_LEVEL, &Old);
	if (Card[s].State == PB_CARD_READY) {
		Slot[s].Config = Enable ? ON | 4 : ON;
		TREX(s, 9) = 0; TREX(s, 7) = 0; TREX(s, 1) = Slot[s].Config; EIEIO();
	}
	KeLowerIrql(Old);
}
BOOLEAN HalPbCardGone(ULONG s) { return (TREX(s, 5) & 0x0c) != 0; }

// From the interrupt dispatcher. TREX must be acknowledged for both slots at every interrupt, otherwise it holds the line that it shares
// with the IDE controller. The card itself is asked every time: its request may have come and gone unnoticed.
BOOLEAN HalpCardInterrupt(PVOID TrapFrame) {
	BOOLEAN Any = FALSE; ULONG s;
	if (!Running) return FALSE;
	for (s = 0; s < 2; s++) {
		UCHAR f = TREX(s, 9);
		TREX(s, 9) = 0; TREX(s, 7) = 0; EIEIO();
		if (f & 4) { TREX(s, 3) = 0xff; TREX(s, 5) = 0xff; EIEIO(); Any = TRUE; }
		if (f & 0x50) Any = TRUE;
		if (Slot[s].Config & 4 && Card[s].State == PB_CARD_READY && !(TREX(s, 5) & 0x0c)
		 && HalpDispatchDevice(Card[s].Kind == PB_CARD_DISK ? PB_INT_CARD0 + s : PB_INT_NET, TrapFrame)) Any = TRUE;
	}
	return Any;
}

// Machine check: a card that is pulled out during an access, or one that has just been inserted, may answer with a bus error. Harmless, the driver
// notices the loss itself.
BOOLEAN HalpCardPulled(void) {
	static ULONG Count, New; ULONG s;
	if (Running && Fresh && ++New < 10000) { if (New == 1) HalSerialPrint("card: bus error after insertion, ignored\n"); return TRUE; }
	for (s = 0; s < 2; s++) if (Running && Card[s].State == PB_CARD_READY && TREX(s, 5) & 0x0c && ++Count < 100000) return TRUE;
	return FALSE;
}
