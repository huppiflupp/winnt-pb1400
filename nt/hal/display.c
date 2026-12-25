// Text console of the HAL on the 16 bpp frame buffer that the ARC firmware set up.
#include "halp.h"
KSPIN_LOCK HalpDisplayAdapterLock;
static BOOLEAN Owned;
static POEM_FONT_FILE_HEADER Font;
static ULONG Column, Row, Columns, Rows, Width, Height, Stride, CharW, CharH;
#define BG 0x0010
#define FG 0x7fff
#define VR16(o) (*(volatile USHORT *)((PB_VRAM + (o)) ^ 6))
void HalpSerialPut(UCHAR c);

static void Fill(ULONG From, ULONG To) {
	volatile ULONG *p = (volatile ULONG *)(PB_VRAM + From), *e = (volatile ULONG *)(PB_VRAM + To);
	while (p < e) *p++ = BG << 16 | BG;
}
static void Own(void) {
	if (Owned) return;
	Owned = TRUE;
	Fill(0, Stride * Height);
	Column = 0; Row = 0;
}
BOOLEAN HalpInitializeDisplay0(IN PLOADER_PARAMETER_BLOCK LoaderBlock) {
	PFRAME_BUFFER Fb = (PFRAME_BUFFER)RUNTIME_BLOCK[RUNTIME_FRAME_BUFFER];
	Font = (POEM_FONT_FILE_HEADER)LoaderBlock->OemFontFile;
	if (!Fb) return FALSE;
	Width = Fb->Width; Height = Fb->Height; Stride = Fb->Stride;
	CharW = Font->PixelWidth; CharH = Font->PixelHeight;
	Columns = Width / CharW; Rows = Height / CharH;
	Owned = FALSE; Own();
	return TRUE;
}
BOOLEAN HalpInitializeDisplay1(void) {
	// FileSize sits at offset 2; the 603e takes an exception on unaligned accesses in little-endian mode
	ULONG n = ((USHORT *)Font)[1] | (ULONG)((USHORT *)Font)[2] << 16;
	PVOID f = ExAllocatePool(NonPagedPool, n);
	if (!f) return FALSE;
	RtlMoveMemory(f, Font, n);
	Font = f;
	return TRUE;
}
VOID HalAcquireDisplayOwnership(IN PHAL_RESET_DISPLAY_PARAMETERS ResetDisplayParameters) { Owned = FALSE; }

static void NewLine(void) {
	Column = 0;
	if (Row < Rows - 1) Row++;
	else {
		ULONG n = Stride * CharH * (Rows - 1) / 8, i;
		volatile double *d = (volatile double *)PB_VRAM; volatile ULONG *q = (volatile ULONG *)PB_VRAM; ULONG s = Stride * CharH / 4;
		(void)d;
		for (i = 0; i < n * 2; i++) q[i] = q[i + s];
		Fill(Stride * CharH * (Rows - 1), Stride * CharH * Rows);
	}
}
static void Char(UCHAR c) {
	PUCHAR g; ULONG x, y, o;
	if (c == '\n') { NewLine(); return; }
	if (c == '\r') { Column = 0; return; }
	if (c < Font->FirstCharacter || c > Font->LastCharacter) c = Font->DefaultCharacter;
	if (Column >= Columns) NewLine();
	g = (PUCHAR)Font + Font->Map[c - Font->FirstCharacter].Offset;
	for (y = 0; y < CharH; y++) {
		o = (Row * CharH + y) * Stride + Column * CharW * 2;
		for (x = 0; x < CharW; x++) VR16(o + x * 2) = g[y + (x >> 3) * CharH] & (0x80 >> (x & 7)) ? FG : BG;
	}
	Column++;
}
// Status line at the lower right edge as long as the HAL owns the screen (start, blue screen): if the machine hangs there, a photo shows why.
// T clock, D disk requests done, I external interrupts, E too early, W found by the watchdog; if a request takes long: its state from pbide
extern ULONG HalpIntStat[];
volatile ULONG HalPbDisk[8];	// written by pbide: requests done, seconds the current one takes, sector, status registers, bytes left, rescues
void HalpChar(UCHAR c) { Char(c); }
static void Hex(ULONG v, ULONG n) { while (n--) Char("0123456789ABCDEF"[v >> n * 4 & 15]); }
void HalpHex(ULONG v, ULONG n) { Hex(v, n); }
void HalpStatusTick(void) {
	static ULONG Ticks; ULONG c, r; KIRQL Old;
	if (++Ticks % 25 || !Owned || !Columns) return;
	KeRaiseIrql(HIGH_LEVEL, &Old);
	c = Column; r = Row; Row = Rows - 1; Column = Columns - 78;
	Char('T'); Hex(Ticks / 100, 3); Char(' '); Char('D'); Hex(HalPbDisk[0], 5); Char(' '); Char('I'); Hex(HalpIntStat[8], 5); Char(' '); Char('E'); Hex(HalpIntStat[9], 4); Char(' ');
	Char('W'); Hex(HalpIntStat[7], 4); Char(' '); Char('R'); Hex(HalPbDisk[5], 3); Char(' '); Char('S'); Hex(HalPbDisk[1], 2); Char(' '); Hex(HalPbDisk[2], 7); Char(' '); Hex(HalPbDisk[3], 8); Char(' '); Hex(HalPbDisk[4], 5); Char(' ');
	Hex(PB_ICR, 2); Hex(VIA2_IFR, 2); Hex(VIA2_IER, 2); Hex(PB_SLOTS, 2);
	Column = c; Row = r;
	KeLowerIrql(Old);
}
VOID HalDisplayString(PUCHAR String) {
	KIRQL Old;
	KeRaiseIrql(HIGH_LEVEL, &Old);
	KiAcquireSpinLock(&HalpDisplayAdapterLock);
	HalSerialPrint((const char *)String);
	Own();
	while (*String) Char(*String++);
	KiReleaseSpinLock(&HalpDisplayAdapterLock);
	KeLowerIrql(Old);
}
VOID HalQueryDisplayParameters(OUT PULONG W, OUT PULONG H, OUT PULONG X, OUT PULONG Y) { *W = Columns; *H = Rows; *X = Column; *Y = Row; }
VOID HalSetDisplayParameters(IN ULONG X, IN ULONG Y) { Column = X > Columns ? Columns : X; Row = Y >= Rows ? Rows - 1 : Y; }
