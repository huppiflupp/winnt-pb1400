// GDI display driver for the ECSC of the PowerBook 1400: 800 x 600, 16 bpp (xRGB 1555), installed as psidisp.dll.
// The CPU runs little-endian, the frame buffer is big-endian, so GDI cannot draw into it. The engine draws into a
// bitmap in RAM; every hooked call then copies the rectangle it has changed.
#include <stddef.h>
#include <stdarg.h>
#include <windef.h>
#include <wingdi.h>
typedef LONG HRESULT;
#include <winddi.h>
#include <devioctl.h>
#include <ntddvdeo.h>
#include "../pbvideo/pbvideo.h"
#include "../inc/pbframe.h"
#define TAG 'dpBP'

typedef struct {
	HANDLE Driver; HDEV Engine;
	HSURF Device, Shadow; SURFOBJ *s;	// s: the RAM bitmap, locked
	void *Bits, *Screen;
	HPALETTE Pal;
} PDEV;

static void Clear(void *p, ULONG n) { volatile UCHAR *b = p; while (n--) *b++ = 0; }
static void Move(void *d, const void *s, ULONG n) { volatile UCHAR *a = d; const UCHAR *b = s; while (n--) *a++ = *b++; }

// Copy a rectangle to the screen. Two pixels at a time; the word order within 8 bytes is reversed for the CPU.
static void Flush(PDEV *p, const RECTL *r, CLIPOBJ *c) {
	LONG l = r->left, t = r->top, R = r->right, b = r->bottom, x; const ULONG *s; volatile ULONG *d; ULONG v;
	if (l > R) { x = l; l = R; R = x; }
	if (t > b) { x = t; t = b; b = x; }
	if (c && c->iDComplexity != DC_TRIVIAL) {
		if (l < c->rclBounds.left) l = c->rclBounds.left;
		if (t < c->rclBounds.top) t = c->rclBounds.top;
		if (R > c->rclBounds.right) R = c->rclBounds.right;
		if (b > c->rclBounds.bottom) b = c->rclBounds.bottom;
	}
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (R > PB_W) R = PB_W;
	if (b > PB_H) b = PB_H;
	if (l >= R || t >= b) return;
	l >>= 1; R = (R + 1) >> 1;
	for (; t < b; t++) {
		s = (const ULONG *)((char *)p->Bits + t * PB_STRIDE); d = (volatile ULONG *)((char *)p->Screen + t * PB_STRIDE);
		for (x = l; x < R; x++) { v = s[x]; d[x ^ 1] = v << 16 | v >> 16; }
	}
}
#define P(o) ((PDEV *)(o)->dhpdev)
#define SUB(o) ((o) && (o)->iType == STYPE_DEVICE ? P(o)->s : (o))
#define MINE(o) ((o)->iType == STYPE_DEVICE)

BOOL DrvCopyBits(SURFOBJ *d, SURFOBJ *s, CLIPOBJ *c, XLATEOBJ *x, RECTL *r, POINTL *q) {
	BOOL ok = EngCopyBits(SUB(d), SUB(s), c, x, r, q);
	if (MINE(d)) Flush(P(d), r, c);
	return ok;
}
BOOL DrvBitBlt(SURFOBJ *d, SURFOBJ *s, SURFOBJ *m, CLIPOBJ *c, XLATEOBJ *x, RECTL *r, POINTL *qs, POINTL *qm, BRUSHOBJ *b, POINTL *qb, ROP4 rop) {
	BOOL ok = EngBitBlt(SUB(d), SUB(s), m, c, x, r, qs, qm, b, qb, rop);
	if (MINE(d)) Flush(P(d), r, c);
	return ok;
}
BOOL DrvStretchBlt(SURFOBJ *d, SURFOBJ *s, SURFOBJ *m, CLIPOBJ *c, XLATEOBJ *x, COLORADJUSTMENT *a, POINTL *h, RECTL *r, RECTL *rs, POINTL *qm, ULONG Mode) {
	BOOL ok = EngStretchBlt(SUB(d), SUB(s), m, c, x, a, h, r, rs, qm, Mode);
	if (MINE(d)) Flush(P(d), r, c);
	return ok;
}
BOOL DrvStrokePath(SURFOBJ *d, PATHOBJ *o, CLIPOBJ *c, XFORMOBJ *x, BRUSHOBJ *b, POINTL *q, LINEATTRS *a, MIX m) {
	BOOL ok = EngStrokePath(SUB(d), o, c, x, b, q, a, m);
	if (MINE(d)) Flush(P(d), &c->rclBounds, c);
	return ok;
}
BOOL DrvFillPath(SURFOBJ *d, PATHOBJ *o, CLIPOBJ *c, BRUSHOBJ *b, POINTL *q, MIX m, FLONG f) {
	BOOL ok = EngFillPath(SUB(d), o, c, b, q, m, f);
	if (MINE(d)) Flush(P(d), &c->rclBounds, c);
	return ok;
}
BOOL DrvStrokeAndFillPath(SURFOBJ *d, PATHOBJ *o, CLIPOBJ *c, XFORMOBJ *x, BRUSHOBJ *bs, LINEATTRS *a, BRUSHOBJ *bf, POINTL *q, MIX m, FLONG f) {
	BOOL ok = EngStrokeAndFillPath(SUB(d), o, c, x, bs, a, bf, q, m, f);
	if (MINE(d)) Flush(P(d), &c->rclBounds, c);
	return ok;
}
BOOL DrvPaint(SURFOBJ *d, CLIPOBJ *c, BRUSHOBJ *b, POINTL *q, MIX m) {
	BOOL ok = EngPaint(SUB(d), c, b, q, m);
	if (MINE(d)) Flush(P(d), &c->rclBounds, c);
	return ok;
}
BOOL DrvLineTo(SURFOBJ *d, CLIPOBJ *c, BRUSHOBJ *b, LONG x1, LONG y1, LONG x2, LONG y2, RECTL *r, MIX m) {
	BOOL ok = EngLineTo(SUB(d), c, b, x1, y1, x2, y2, r, m);
	if (MINE(d)) Flush(P(d), r, c);
	return ok;
}
BOOL DrvTextOut(SURFOBJ *d, STROBJ *s, FONTOBJ *f, CLIPOBJ *c, RECTL *e, RECTL *o, BRUSHOBJ *bf, BRUSHOBJ *bo, POINTL *q, MIX m) {
	BOOL ok = EngTextOut(SUB(d), s, f, c, e, o, bf, bo, q, m);
	if (MINE(d)) {
		Flush(P(d), &s->rclBkGround, c);
		if (o) Flush(P(d), o, c);
		if (e) for (; e->left != e->right; e++) Flush(P(d), e, c);	// the list ends with an empty rectangle
	}
	return ok;
}

static void Frame(PDEV *p, PB_FRAME_ARG *a) {
	PB_FRAME *f = a->f; const ULONG *n = (const ULONG *)f->New, *Pal = f->Pal; ULONG *o = (ULONG *)f->Old, y, v, All; LONG i;
	double Tmp[2]; volatile ULONG *t = (volatile ULONG *)Tmp;	// the words have to lie in memory like on the screen: exchanged within 8 bytes
	volatile ULONG *d = (volatile ULONG *)((char *)p->Screen + a->y * PB_STRIDE + a->x * 2), *e = (volatile ULONG *)((char *)d + PB_STRIDE);
	for (y = 0; y < 200; y++, n += 80, o += 80, d = (volatile ULONG *)((char *)d + 2 * PB_STRIDE), e = (volatile ULONG *)((char *)e + 2 * PB_STRIDE)) {
		All = y >= a->From && y < a->To;
		if (a->Mode & 1) {
			for (i = 0; i < 80; i++) {
				if ((v = n[i]) == o[i] && !All) continue;
				o[i] = v;
				t[1] = Pal[v & 255]; t[0] = Pal[v >> 8 & 255]; t[3] = Pal[v >> 16 & 255]; t[2] = Pal[v >> 24];
				__asm__ __volatile__("lfd 0,0(%0)\n\tlfd 1,8(%0)\n\tstfd 0,0(%1)\n\tstfd 1,8(%1)\n\tstfd 0,0(%2)\n\tstfd 1,8(%2)" : : "b"(t), "b"(d + 4 * i), "b"(e + 4 * i) : "fr0", "fr1", "memory");
			}
		} else for (i = 0; i < 80; i++) {
			volatile ULONG *q = d + 4 * i, *r = e + 4 * i; ULONG a0, a1, a2, a3;
			if ((v = n[i]) == o[i] && !All) continue;
			o[i] = v;
			a0 = Pal[v & 255]; a1 = Pal[v >> 8 & 255]; a2 = Pal[v >> 16 & 255]; a3 = Pal[v >> 24];
			q[1] = a0; q[0] = a1; q[3] = a2; q[2] = a3; r[1] = a0; r[0] = a1; r[3] = a2; r[2] = a3;
		}
	}
}
ULONG DrvDrawEscape(SURFOBJ *d, ULONG Esc, CLIPOBJ *c, RECTL *r, ULONG n, PVOID In) {
	PB_FRAME_ARG a; HANDLE h;
	if (Esc == QUERYESCSUPPORT) return n >= 4 && *(ULONG *)In == PB_ESC_FRAME;
	if (Esc != PB_ESC_FRAME || n < sizeof a || !MINE(d)) return 0;
	a = *(PB_FRAME_ARG *)In;
	if (a.x < 0 || a.y < 0 || a.x & 3 || a.x > PB_W - 640 || a.y > PB_H - 400 || (ULONG)a.f & 7) return 0;
	if (c && (c->iDComplexity == DC_COMPLEX || c->rclBounds.left > a.x || c->rclBounds.top > a.y || c->rclBounds.right < a.x + 640 || c->rclBounds.bottom < a.y + 400)) return 0;	// partly covered
	h = EngSecureMem(a.f, sizeof(PB_FRAME));	// fails for anything that is not writable memory of the program
	if (!h) return 0;
	Frame(P(d), &a);
	EngUnsecureMem(h);
	return 1;
}

#define FONT(h, w, wt, pq, n) { h, w, 0, 0, wt, 0, 0, 0, ANSI_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, pq | FF_DONTCARE, n }
static const LOGFONTW Fonts[3] = { FONT(16, 7, 700, VARIABLE_PITCH, L"System"), FONT(12, 9, 400, VARIABLE_PITCH, L"MS Sans Serif"), FONT(12, 9, 400, FIXED_PITCH, L"Courier") };

DHPDEV DrvEnablePDEV(DEVMODEW *m, PWSTR Log, ULONG nPat, HSURF *Pat, ULONG cg, ULONG *Gdi, ULONG cd, DEVINFO *Dev, HDEV hdev, PWSTR Name, HANDLE Driver) {
	GDIINFO g; DEVINFO v; PDEV *p = EngAllocMem(FL_ZERO_MEMORY, sizeof *p, TAG);
	if (!p) return 0;
	p->Driver = Driver;
	Clear(&g, sizeof g); Clear(&v, sizeof v);
	g.ulVersion = GDI_DRIVER_VERSION; g.ulTechnology = DT_RASDISPLAY;
	g.ulHorzSize = 230; g.ulVertSize = 172;		// 11.3 inch panel
	g.ulHorzRes = g.ulPanningHorzRes = PB_W; g.ulVertRes = g.ulPanningVertRes = PB_H;
	g.cBitsPixel = 16; g.cPlanes = 1; g.ulNumColors = (ULONG)-1; g.ulVRefresh = 60; g.ulBltAlignment = 1;
	g.ulLogPixelsX = g.ulLogPixelsY = m && m->dmLogPixels ? m->dmLogPixels : 96;
	g.flTextCaps = TC_RA_ABLE; g.ulDACRed = g.ulDACGreen = g.ulDACBlue = 5;
	g.ulAspectX = g.ulAspectY = 0x24; g.ulAspectXY = 0x33;
	g.xStyleStep = g.yStyleStep = 1; g.denStyleStep = 3;
	g.ciDevice.Red.x = 6700; g.ciDevice.Red.y = 3300; g.ciDevice.Green.x = 2100; g.ciDevice.Green.y = 7100;
	g.ciDevice.Blue.x = 1400; g.ciDevice.Blue.y = 800; g.ciDevice.AlignmentWhite.x = 3127; g.ciDevice.AlignmentWhite.y = 3290;
	g.ciDevice.RedGamma = g.ciDevice.GreenGamma = g.ciDevice.BlueGamma = 20000;
	g.ulPrimaryOrder = PRIMARY_ORDER_CBA; g.ulHTPatternSize = HT_PATSIZE_4x4_M; g.ulHTOutputFormat = HT_FORMAT_16BPP; g.flHTFlags = HT_FLAG_ADDITIVE_PRIMS;
	p->Pal = EngCreatePalette(PAL_BITFIELDS, 0, NULL, 0x7c00, 0x03e0, 0x001f);
	if (!p->Pal) { EngFreeMem(p); return 0; }
	v.flGraphicsCaps = GCAPS_OPAQUERECT | GCAPS_MONO_DITHER;
	Move(&v.lfDefaultFont, &Fonts[0], sizeof Fonts[0]); Move(&v.lfAnsiVarFont, &Fonts[1], sizeof Fonts[1]); Move(&v.lfAnsiFixFont, &Fonts[2], sizeof Fonts[2]);
	v.iDitherFormat = BMF_16BPP; v.cxDither = v.cyDither = 8; v.hpalDefault = p->Pal;
	Move(Gdi, &g, cg < sizeof g ? cg : sizeof g); Move(Dev, &v, cd < sizeof v ? cd : sizeof v);
	return (DHPDEV)p;
}
VOID DrvCompletePDEV(DHPDEV h, HDEV e) { ((PDEV *)h)->Engine = e; }
VOID DrvDisablePDEV(DHPDEV h) { EngDeletePalette(((PDEV *)h)->Pal); EngFreeMem((PDEV *)h); }

VOID DrvDisableSurface(DHPDEV h) {
	PDEV *p = (PDEV *)h;
	if (p->Device) EngDeleteSurface(p->Device);
	if (p->s) EngUnlockSurface(p->s);
	if (p->Shadow) EngDeleteSurface(p->Shadow);
	if (p->Bits) EngFreeMem(p->Bits);
	p->Device = p->Shadow = 0; p->s = NULL; p->Bits = NULL;
}
HSURF DrvEnableSurface(DHPDEV h) {
	PDEV *p = (PDEV *)h; ULONG n, Mode = 0; VIDEO_MEMORY m; VIDEO_MEMORY_INFORMATION i; SIZEL z = { PB_W, PB_H };
	if (EngDeviceIoControl(p->Driver, IOCTL_VIDEO_SET_CURRENT_MODE, &Mode, sizeof Mode, NULL, 0, &n)) return 0;
	m.RequestedVirtualAddress = NULL;
	if (EngDeviceIoControl(p->Driver, IOCTL_VIDEO_MAP_VIDEO_MEMORY, &m, sizeof m, &i, sizeof i, &n)) return 0;
	p->Screen = i.FrameBufferBase;
	p->Bits = EngAllocMem(FL_ZERO_MEMORY, PB_STRIDE * PB_H, TAG);
	if (!p->Bits) return 0;
	p->Shadow = (HSURF)EngCreateBitmap(z, PB_STRIDE, BMF_16BPP, BMF_TOPDOWN, p->Bits);
	if (p->Shadow && EngAssociateSurface(p->Shadow, p->Engine, 0)) p->s = EngLockSurface(p->Shadow);
	if (p->s) p->Device = EngCreateDeviceSurface((DHSURF)p, z, BMF_16BPP);
	if (!p->Device || !EngAssociateSurface(p->Device, p->Engine, HOOK_COPYBITS | HOOK_BITBLT | HOOK_STRETCHBLT | HOOK_STROKEPATH
	    | HOOK_FILLPATH | HOOK_STROKEANDFILLPATH | HOOK_PAINT | HOOK_LINETO | HOOK_TEXTOUT)) { DrvDisableSurface(h); return 0; }
	return p->Device;
}
BOOL DrvAssertMode(DHPDEV h, BOOL On) {
	static const RECTL All = { 0, 0, PB_W, PB_H }; PDEV *p = (PDEV *)h;
	if (On && p->Bits) Flush(p, &All, NULL);
	return TRUE;
}
ULONG DrvGetModes(HANDLE Driver, ULONG n, DEVMODEW *m) {
	static const WCHAR Name[] = L"psidisp";
	if (!m) return sizeof *m;
	if (n < sizeof *m) return 0;
	Clear(m, sizeof *m); Move(m->dmDeviceName, Name, sizeof Name);
	m->dmSpecVersion = m->dmDriverVersion = DM_SPECVERSION; m->dmSize = sizeof *m;
	m->dmBitsPerPel = 16; m->dmPelsWidth = PB_W; m->dmPelsHeight = PB_H; m->dmDisplayFrequency = 60;
	m->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS;
	return sizeof *m;
}
#define F(n) { INDEX_Drv##n, (PFN)Drv##n }
static DRVFN Table[] = { F(EnablePDEV), F(CompletePDEV), F(DisablePDEV), F(EnableSurface), F(DisableSurface), F(AssertMode), F(GetModes),
	F(CopyBits), F(BitBlt), F(StretchBlt), F(StrokePath), F(FillPath), F(StrokeAndFillPath), F(Paint), F(LineTo), F(TextOut), F(DrawEscape) };
BOOL DrvEnableDriver(ULONG Version, ULONG n, DRVENABLEDATA *d) {
	if (n < sizeof *d) return FALSE;
	d->pdrvfn = Table; d->c = sizeof Table / sizeof *Table; d->iDriverVersion = DDI_DRIVER_VERSION;
	return TRUE;
}
