// PowerBook 1400: PMU (keyboard, clock, power) and serial port.
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "types.h"
#include "pb.h"

#define VIA1(r)	PB8(0x50f00000u + (r) * 0x200)
#define PORTB	PB8(0x50f02000u)
#define DDRB	PB8(0x50f02400u)
#define ICR	PB8(0x50f2a003u)
enum { SR = 10, ACR, PCR, IFR, IER, CB1 = 0x10, TACK = 2, TREQ = 4 };

static ULONG Tb(void) { ULONG t; __asm__ __volatile__("mftb %0" : "=r"(t)); return t; }

static bool WaitAck(bool Active) {
	ULONG t0 = Tb();
	while (((PORTB & TACK) == 0) != Active) if (Tb() - t0 > 416000) return false;
	return true;
}
static bool Strobe(void) {
	PORTB &= ~TREQ; EIEIO();
	bool ok = WaitAck(true);
	PORTB |= TREQ; EIEIO();
	return ok && WaitAck(false);
}
static bool Put(UCHAR b) { VIA1(ACR) |= 0x1c; EIEIO(); VIA1(SR) = b; EIEIO(); return Strobe(); }
static bool Get(UCHAR *b) {
	VIA1(ACR) = (VIA1(ACR) & ~0x10) | 0x0c; EIEIO();
	(void)VIA1(SR); EIEIO();
	bool ok = Strobe();
	*b = VIA1(SR); EIEIO();
	return ok;
}
// SendLen: send the argument count first. RespLen < 0: the PMU sends the length first.
static int Pmu(UCHAR Cmd, bool SendLen, int n, const UCHAR *Args, int RespLen, UCHAR *Resp) {
	UCHAR b;
	if (!WaitAck(false) || !Put(Cmd) || (SendLen && !Put(n))) return -1;
	for (int i = 0; i < n; i++) if (!Put(Args[i])) return -1;
	if (RespLen < 0) { if (!Get(&b)) return -1; RespLen = b; }
	for (int i = 0; i < RespLen; i++) { if (!Get(&b)) return -1; if (i < 16) Resp[i] = b; }
	return RespLen > 16 ? 16 : RespLen;
}

void PxiInit(PVOID MmioBase, bool IsCuda) {
	static const UCHAR Mask[1] = { 0x50 }, Poll[4] = { 0, 0x86, 0, 0x0c };
	UCHAR r[16];
	(void)MmioBase; (void)IsCuda;
	PORTB |= TREQ; EIEIO(); DDRB |= TREQ; EIEIO();
	VIA1(IER) = 0x7f; EIEIO();
	ICR = 0x80; EIEIO();
	Pmu(0x70, false, 1, Mask, 0, r);
	Pmu(0x20, true, 4, Poll, 0, r);	// autopoll keyboard and mouse
	for (int i = 0; i < 4; i++) if (Pmu(0x78, false, 0, NULL, -1, r) < 1 || !r[0]) break;
}
ULONG PxiRtcRead(void) {
	UCHAR r[16];
	if (Pmu(0x38, false, 0, NULL, 4, r) != 4) return 0;
	return ((ULONG)r[0] << 24) | (r[1] << 16) | (r[2] << 8) | r[3];
}
void PxiRtcWrite(ULONG v) {
	UCHAR a[4] = { v >> 24, v >> 16, v >> 8, v }, r[16];
	Pmu(0x30, false, 4, a, 0, r);
}
void PxiPowerOffSystem(bool Reset) {
	UCHAR r[16];
	if (Reset) Pmu(0xd0, false, 0, NULL, 0, r);
	else Pmu(0x7e, false, 4, (const UCHAR *)"MATT", 1, r);
	while (1);
}
bool PbAdbPoll(unsigned char *reg0) {
	static ULONG Last;
	UCHAR r[16];
	// The PMU signals an event with a single edge; ask anyway every 100 ms in case it got lost.
	if (!(VIA1(IFR) & CB1) && Tb() - Last < 833333) return false;
	Last = Tb();
	VIA1(IFR) = CB1; EIEIO();
	int n = Pmu(0x78, false, 0, NULL, -1, r);
	if (n < 4 || !(r[0] & 0x10) || (r[1] >> 4) != 2) return false;
	reg0[0] = r[2]; reg0[1] = r[3];
	return true;
}

// SCC channel A, 8N1. BRG from the 3.6864 MHz RTxC, x16.
#define SCTL	PB8(0x50f04002u)
#define SDAT	PB8(0x50f04006u)
static void SccW(UCHAR r, UCHAR v) { SCTL = r; EIEIO(); udelay(2); SCTL = v; EIEIO(); udelay(2); }
void PbSerialInit(void) {
	(void)SCTL;
	SccW(9, 0x80); udelay(100);
	SccW(4, 0x44); SccW(3, 0xc0); SccW(5, 0x60); SccW(11, 0x50);
	SccW(12, 10); SccW(13, 0);	// 9600
	SccW(14, 0); SccW(14, 1); SccW(3, 0xc1); SccW(5, 0xea);
	SccW(1, 0); SccW(9, 0);
}
void PbSerialPut(char c) {
	ULONG t0 = Tb();
	while (!(SCTL & 4)) if (Tb() - t0 > 83333) return;
	SDAT = c; EIEIO();
}
