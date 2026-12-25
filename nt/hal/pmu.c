// PMU (clock, power, ADB) and serial port of the PowerBook 1400.
#include "halp.h"
enum { TACK = 2, TREQ = 4 };
static KSPIN_LOCK PmuLock;
static BOOLEAN SerialReady;
void HalpSetIoBats(void);

static ULONG Tb(void) { ULONG t; __asm__ __volatile__("mftb %0" : "=r"(t)); return t; }
static BOOLEAN WaitAck(BOOLEAN Active) {
	ULONG t0 = Tb();
	while (((VIA2_PB & TACK) == 0) != Active) if (Tb() - t0 > 416000) return FALSE;
	return TRUE;
}
static BOOLEAN Strobe(void) {
	BOOLEAN ok;
	VIA2_PB &= ~TREQ; EIEIO();
	ok = WaitAck(TRUE);
	VIA2_PB |= TREQ; EIEIO();
	return ok && WaitAck(FALSE);
}
static BOOLEAN Put(UCHAR b) { VIA1(V_ACR) |= 0x1c; EIEIO(); VIA1(V_SR) = b; EIEIO(); return Strobe(); }
static BOOLEAN Get(UCHAR *b) {
	BOOLEAN ok;
	VIA1(V_ACR) = (VIA1(V_ACR) & ~0x10) | 0x0c; EIEIO();
	(void)VIA1(V_SR); EIEIO();
	ok = Strobe();
	*b = VIA1(V_SR); EIEIO();
	return ok;
}
static LONG Transfer(UCHAR Cmd, BOOLEAN SendLen, LONG n, const UCHAR *Args, LONG RespLen, UCHAR *Resp) {
	UCHAR b; LONG i;
	if (!WaitAck(FALSE) || !Put(Cmd) || (SendLen && !Put((UCHAR)n))) return -1;
	for (i = 0; i < n; i++) if (!Put(Args[i])) return -1;
	if (RespLen < 0) { if (!Get(&b)) return -1; RespLen = b; }
	for (i = 0; i < RespLen; i++) { if (!Get(&b)) return -1; if (i < 16) Resp[i] = b; }
	return RespLen > 16 ? 16 : RespLen;
}
LONG HalPmuCommand(UCHAR Cmd, BOOLEAN SendLen, LONG n, const UCHAR *Args, LONG RespLen, UCHAR *Resp) {
	KIRQL Old; LONG r;
	KeAcquireSpinLock(&PmuLock, &Old);
	r = Transfer(Cmd, SendLen, n, Args, RespLen, Resp);
	KeReleaseSpinLock(&PmuLock, Old);
	return r;
}
void HalpPmuInit(void) {
	static const UCHAR Mask[1] = { 0x50 };
	UCHAR r[16];
	KeInitializeSpinLock(&PmuLock);
	VIA2_PB |= TREQ; EIEIO(); VIA2_DDRB |= TREQ; EIEIO();
	HalPmuCommand(0x70, FALSE, 1, Mask, 0, r);
}

// The PMU counts seconds since 1904; the RTC holds local time as on Mac OS.
#define FROM1904 2398377600u	// 1904 -> 1980
BOOLEAN HalQueryRealTimeClock(OUT PTIME_FIELDS TimeFields) {
	UCHAR r[16]; ULONG t; LARGE_INTEGER nt;
	if (HalPmuCommand(0x38, FALSE, 0, NULL, 4, r) != 4) return FALSE;
	t = ((ULONG)r[0] << 24) | (r[1] << 16) | (r[2] << 8) | r[3];
	if (t < FROM1904) t = FROM1904;
	RtlSecondsSince1980ToTime(t - FROM1904, &nt);
	RtlTimeToTimeFields(&nt, TimeFields);
	return TRUE;
}
BOOLEAN HalSetRealTimeClock(IN PTIME_FIELDS TimeFields) {
	UCHAR a[4], r[16]; ULONG t; LARGE_INTEGER nt;
	if (!RtlTimeFieldsToTime(TimeFields, &nt) || !RtlTimeToSecondsSince1980(&nt, &t)) return FALSE;
	t += FROM1904;
	a[0] = t >> 24; a[1] = t >> 16; a[2] = t >> 8; a[3] = t;
	return HalPmuCommand(0x30, FALSE, 4, a, 0, r) >= 0;
}
void HalpPowerOff(BOOLEAN Reset) {
	UCHAR r[16]; KIRQL Old;
	KeRaiseIrql(HIGH_LEVEL, &Old);
	if (Reset) Transfer(0xd0, FALSE, 0, NULL, 0, r);
	else Transfer(0x7e, FALSE, 4, (const UCHAR *)"MATT", 1, r);
	for (;;) ;
}

// SCC channel A, 9600 8N1
static void SccW(UCHAR r, UCHAR v) { SCC_CTL = r; EIEIO(); SCC_CTL = v; EIEIO(); }
static void SerialInit(void) {
	static const UCHAR Init[][2] = { {4,0x44},{3,0xc0},{5,0x60},{11,0x50},{12,10},{13,0},{14,0},{14,1},{3,0xc1},{5,0xea},{1,0},{9,0} };
	ULONG i;
	HalpSetIoBats();
	(void)SCC_CTL;
	for (i = 0; i < sizeof(Init) / 2; i++) SccW(Init[i][0], Init[i][1]);
	SerialReady = TRUE;
}
void HalpSerialPut(UCHAR c) {
	ULONG t0 = Tb();
	if (!SerialReady) SerialInit();
	while (!(SCC_CTL & 4)) if (Tb() - t0 > 83333) return;
	SCC_DAT = c; EIEIO();
}
void HalSerialPrint(const char *Text) {
	for (; *Text; Text++) { if (*Text == '\n') HalpSerialPut('\r'); HalpSerialPut(*Text); }
}

// Kernel debugger port
PUCHAR KdComPortInUse = NULL;
BOOLEAN KdPortInitialize(PDEBUG_PARAMETERS DebugParameters, PLOADER_PARAMETER_BLOCK LoaderBlock, BOOLEAN Initialize) {
	SerialInit();
#ifdef KD	// WinDbg on the serial port; otherwise it carries readable messages
	if (Initialize) KdComPortInUse = (PUCHAR)0x3f8;
	return TRUE;
#else
	return !Initialize;
#endif
}
static ULONG GetByte(PUCHAR Input, ULONG Ticks) {
	ULONG t0 = Tb();
	if (KdComPortInUse == NULL) return CP_GET_NODATA;
	do if (SCC_CTL & 1) { *Input = SCC_DAT; return CP_GET_SUCCESS; } while (Tb() - t0 < Ticks);
	return CP_GET_NODATA;
}
ULONG KdPortGetByte(OUT PUCHAR Input) { return GetByte(Input, PB_TB_HZ); }
ULONG KdPortPollByte(OUT PUCHAR Input) { return GetByte(Input, 0); }
VOID KdPortPutByte(IN UCHAR Output) { if (KdComPortInUse) HalpSerialPut(Output); }
VOID KdPortRestore(VOID) { }
VOID KdPortSave(VOID) { }
