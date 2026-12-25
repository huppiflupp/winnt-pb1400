// Blue screen with a diagnosis: the registers at the fault, the loads just before it done again, and whether the memory they read was
// filled from the disk shortly before. A photo of it tells a wrong register from wrong memory.
#include "halp.h"
#define LOG 64
typedef struct { ULONG Sector, Count, Tick; USHORT Write, Pages; ULONG Page[16]; } REQ;	// Page: physical page numbers of the buffer
static REQ Log[LOG]; static ULONG Logged;
extern volatile ULONG HalpIntStat[];
extern volatile ULONG HalPbDisk[];
extern __declspec(dllimport) ULONG *BugData __asm__("KiBugCheckData");	// see inc/pb.h: the import slot holds the address
static KBUGCHECK_CALLBACK_RECORD Record;

static ULONG Phys(ULONG a) { return MmIsAddressValid((PVOID)a) ? MmGetPhysicalAddress((PVOID)a).LowPart : ~0u; }
// called by pbide for every disk request
void HalPbDiskNote(ULONG Sector, ULONG Count, PVOID Buffer, ULONG Write) {
	REQ *r = &Log[Logged % LOG]; ULONG i, a = (ULONG)Buffer & ~4095, e = (ULONG)Buffer + Count * 512;
	r->Sector = Sector; r->Count = Count; r->Write = Write; r->Tick = Logged;
	for (i = 0; i < 16 && a < e; i++, a += 4096) r->Page[i] = Phys(a) >> 12;
	r->Pages = i; Logged++;
}
static void S(const char *s) { while (*s) HalpChar(*s++); }
static void X(ULONG v) { HalpHex(v, 8); HalpChar(' '); }
static void D(LONG v) { char t[12]; ULONG n = 0; if (v < 0) { HalpChar('-'); v = -v; } do t[n++] = '0' + (ULONG)v % 10; while (v = (ULONG)v / 10); while (n) HalpChar(t[--n]); }
static void Owner(ULONG p) {	// last disk request that used this physical page
	ULONG i, k; REQ *r;
	for (k = 1; k <= LOG && k <= Logged; k++) {
		r = &Log[(Logged - k) % LOG];
		for (i = 0; i < r->Pages; i++) if (r->Page[i] == p >> 12) { S(r->Write ? " written to" : " READ FROM"); S(" sector "); X(r->Sector + i * 8); D(k); S(" requests ago"); return; }
	}
	S(" not in the last "); D(k - 1); S(" disk requests");
}
#define R(n) (((ULONG *)(f + 0x5c))[n])
#define T(o) (*(ULONG *)(f + (o)))
static void NTAPI Show(PVOID Buffer, ULONG Length) {
	ULONG sp, a, i, j, n, pc = 0, f = 0, w, d, ra, ea, p, v, q; static ULONG Once;
	if (Once++) return;
	__asm__ volatile("mr %0,1" : "=r"(sp));
	// the trap frame: its instruction address is one of the parameters, and its stack pointer lies above it
	for (a = sp & ~7; a < sp + 0x5000 && !f; a += 4) {
		if (!MmIsAddressValid((PVOID)a) || !MmIsAddressValid((PVOID)(a + 0x140))) break;
		pc = *(ULONG *)(a + 0x114); v = *(ULONG *)(a + 0x60);
		// MSR: translation on, little-endian, nothing in the upper half
		if (pc && !(pc & 3) && (*(ULONG *)(a + 0x110) & 0xffff0031) == 0x31 && MmIsAddressValid((PVOID)pc) && v > a && v < a + 0x4000) for (i = 1; i < 5; i++) if (pc == BugData[i]) f = a;
	}
	S("\n\nPB1400 diagnosis. Please take a photo.\n");
	if (!f) S("no trap frame found\n");
	else {
		S("PC "); X(T(0x114)); S("LR "); X(T(0x118)); S("CTR "); X(T(0x11c)); S("CR "); X(T(0x108)); S("XER "); X(T(0x10c)); S("MSR "); X(T(0x110)); S("\nR0-R12 ");
		for (i = 0; i < 13; i++) { if (i == 7) S("\n       "); X(R(i)); }
		S("\n");
		for (a = pc - 24; a < pc; a += 4) {
			if (!MmIsAddressValid((PVOID)a)) continue;
			w = *(ULONG *)a; d = w >> 21 & 31; ra = w >> 16 & 31;
			if (w >> 26 != 32 || d > 12 || ra > 12) continue;		// lwz only
			for (j = a + 4, q = d == ra; j < pc; j += 4) if (MmIsAddressValid((PVOID)j)) { n = *(ULONG *)j; if (n >> 26 == 32 && ((n >> 21 & 31) == ra || (n >> 21 & 31) == d)) q = 1; if (n >> 26 == 14 && (n >> 21 & 31) == ra) q = 1; }
			ea = (ra ? R(ra) : 0) + (LONG)(SHORT)w;
			S("PC-"); D(pc - a); S(" lwz r"); D(d); HalpChar(','); D((SHORT)w); S("(r"); D(ra); S(")");
			if (q) { S(" (registers changed since)\n"); continue; }
			S(" at "); X(ea);
			p = Phys(ea);
			if (p == ~0u) { S("is not valid\n"); continue; }
			v = *(ULONG *)ea; S("phys "); X(p); S("memory "); X(v); S("register "); X(R(d)); S(v == R(d) ? "same\n   page" : "DIFFERENT\n   page"); Owner(p);
			S("\n   ");
			for (i = 0, ea = (ea & ~31) - 32; i < 24; i++, ea += 4) { if (i && !(i & 7)) S("\n   "); if (MmIsAddressValid((PVOID)ea)) X(*(ULONG *)ea); else S("-------- "); }
			S("\n");
		}
	}
	S("last disk requests: ");
	for (i = 1; i <= 6 && i <= Logged; i++) { REQ *r = &Log[(Logged - i) % LOG]; if (i == 4) S("\n                    "); HalpChar(r->Write ? 'W' : 'R'); X(r->Sector); HalpChar('+'); D(r->Count); S(" page "); HalpHex(r->Page[0], 5); S("  "); }
	S("\ndisk "); for (i = 0; i < 8; i++) X(HalPbDisk[i]);
	S("\nirq  "); for (i = 0; i < 10; i++) X(HalpIntStat[i]);
	S("\n");
}
void HalpBugCheckInit(void) {
	KeInitializeCallbackRecord(&Record);
	KeRegisterBugCheckCallback(&Record, Show, Log, sizeof Log, (PUCHAR)"PB1400");
}
