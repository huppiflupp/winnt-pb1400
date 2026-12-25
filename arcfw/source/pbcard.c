// PowerBook 1400: probing an address that may not answer, and CF cards (PC Card ATA) in the two TREX slots.
// Register protocol as measured on the real machine (see docs/PORTING.md).
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "types.h"
#include "timer.h"
#include "pb.h"

// ---- machine check guard ----
ULONG PbProbeResume;	// physical address to continue at; the machine check vector (exhandler_low.S) reads and clears it
extern bool PbProbeByte(ULONG Address, int Write);	// exhandler_low.S: read (and rewrite with 0xa0 if Write); false = nobody answers
bool PbProbe(ULONG Physical, bool Write) { return PbProbeByte((PB_IO + (Physical - 0x50000000u)) ^ 7, Write); }

// ---- card windows ----
// All four DBATs are taken. DBAT3 (uncached alias of RAM) is lent to the card windows during an access.
#define CARD(s, p)	((0xE0000000u + (s) * 0x08000000u + (p)))	// 0: attribute/common memory, 0x4000000: I/O
#define DBAT3(u, l)	__asm__ __volatile__("sync; isync; mtspr 542,%0; mtspr 543,%1; mtspr 542,%2; isync" : : "r"(0), "r"(l), "r"(u) : "memory")
static void Map(void) { DBAT3(0xE0001FFEu | 1, 0x8000002Au); }
static void Unmap(void) { DBAT3(0x90001FFFu, 0x0000002Au); }
#define C8(a)	(*(volatile UCHAR *)((a) ^ 7))
#define C16(a)	(*(volatile USHORT *)((a) ^ 6))

UCHAR PbCardRead8(int Slot, ULONG Offset) { Map(); UCHAR v = C8(CARD(Slot, Offset)); EIEIO(); Unmap(); return v; }
void PbCardWrite8(int Slot, ULONG Offset, UCHAR v) { Map(); C8(CARD(Slot, Offset)) = v; EIEIO(); Unmap(); }
void PbCardIn(int Slot, ULONG Offset, UCHAR *p, ULONG Words) {
	static USHORT Buf[256];
	while (Words) {	// p may lie in the area that DBAT3 normally maps
		ULONG n = Words > 256 ? 256 : Words, i;
		Map(); for (i = 0; i < n; i++) { Buf[i] = C16(CARD(Slot, Offset)); EIEIO(); } Unmap();
		for (i = 0; i < n; i++) { *p++ = Buf[i] >> 8; *p++ = Buf[i]; }
		Words -= n;
	}
}
void PbCardOut(int Slot, ULONG Offset, const UCHAR *p, ULONG Words) {
	static USHORT Buf[256];
	while (Words) {
		ULONG n = Words > 256 ? 256 : Words, i;
		for (i = 0; i < n; i++, p += 2) Buf[i] = (p[0] << 8) | p[1];
		Map(); for (i = 0; i < n; i++) { C16(CARD(Slot, Offset)) = Buf[i]; EIEIO(); } Unmap();
		Words -= n;
	}
}

#define TREX(s, r)	PB8(0x50f1c000u + 0x10 * (s) + (r))
#define ms(n)	udelay((n) * 1000)
bool PbCardPresent(int s) { return !(TREX(s, 5) & 0x0c); }

// Power the slot if necessary, read the CIS and switch a CF card to I/O mode. true: ATA registers at I/O 0x300.
bool PbCardDisk(int s) {
	int i, k, Kind = 0; ULONG Cor = 0;
	if (!PbCardPresent(s)) return false;
	if (!((TREX(s, 2) & 2) && (TREX(s, 5) & 3) == 3)) {	// never power a running CF card off: it does not come back
		TREX(s, 1) = 0x19; EIEIO(); ms(1); TREX(s, 2) = 2; EIEIO();
		for (i = 0; i < 200 && (TREX(s, 5) & 3) != 3; i++) ms(10);
		if ((TREX(s, 5) & 3) != 3) { printf("PC Card slot %d: card not ready (%02x)\r\n", s, TREX(s, 5)); return false; }
		ms(100);
		TREX(s, 1) = 0x19; TREX(s, 7) = 0xff; TREX(s, 3) = 0xff; TREX(s, 4) = 0xff; TREX(s, 5) = 0xff; EIEIO(); ms(300);
	}
	TREX(s, 1) = 0x39; EIEIO();
	for (i = 0, k = 0; k < 64 && i < 0x3f0; k++) {
		UCHAR t = PbCardRead8(s, i), n = PbCardRead8(s, i + 2);
		if (t == 0xff) break;
		if (!t) { i += 2; continue; }
		if (t == 0x21) Kind = PbCardRead8(s, i + 4);
		if (t == 0x1a) { int q, z = (PbCardRead8(s, i + 4) & 3) + 1; for (q = 0; q < z; q++) Cor |= PbCardRead8(s, i + 8 + 2 * q) << (8 * q); }
		i += 4 + 2 * n;
	}
	if (Kind == 4 && Cor && Cor < 0x1000) PbCardWrite8(s, Cor, 0x41);
	ms(20); TREX(s, 1) = 0x19; EIEIO();	// attribute memory off, otherwise I/O does not reach the card
	TREX(s, 9) = 0; TREX(s, 7) = 0; EIEIO();
	printf("PC Card slot %d: type %d%s\r\n", s, Kind, Kind == 4 ? " (disk)" : "");
	return Kind == 4 && Cor && Cor < 0x1000;
}
