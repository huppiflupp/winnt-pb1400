// Power of the PowerBook 1400: battery next to the clock, brightness, light sleep, screen saver for the backlight, PC Cards.
// Native PowerPC program without a C library. Started from HKLM\...\Run.
#include <windows.h>
#include <shellapi.h>
#include <winioctl.h>
#include "../inc/pbuser.h"
#define WM_TRAY (WM_USER + 1)
enum { ID_BRIGHT = 100, ID_TIME = 200, ID_SLEEP = 300, ID_EXIT, ID_EJECT = 400 };
static const int Bright[] = { 100, 75, 50, 25, 5 }, Minutes[] = { 1, 2, 5, 10, 30, 0 };
static HANDLE Dev;
static HWND Wnd;
static NOTIFYICONDATA Nid;
static PB_POWER P;
static DWORD OffMin = 5;
static BOOL Warned;
static UINT TaskbarCreated;

static BOOL Call(DWORD Code, void *In, DWORD n, void *Out, DWORD m) { DWORD r; return DeviceIoControl(Dev, Code, In, n, Out, m, &r, NULL); }
static BOOL Set(DWORD Code, DWORD v) { return Call(Code, &v, 4, NULL, 0); }
static void Config(BOOL Write) {
	HKEY k; DWORD n = 4, t;
	if (RegCreateKeyEx(HKEY_CURRENT_USER, "Software\\PowerBook 1400", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, &t)) return;
	if (Write) RegSetValueEx(k, "ScreenOffMinutes", 0, REG_DWORD, (BYTE *)&OffMin, 4);
	else { DWORD v; if (!RegQueryValueEx(k, "ScreenOffMinutes", NULL, &t, (BYTE *)&v, &n) && t == REG_DWORD) OffMin = v; }
	RegCloseKey(k);
}
// 16 x 16: a battery with its level, a plug as a yellow flash over it on mains power
static HICON Icon(void) {
	HDC s = GetDC(NULL), d = CreateCompatibleDC(s); HBITMAP c = CreateCompatibleBitmap(s, 16, 16), m = CreateBitmap(16, 16, 1, 1, NULL), o; ICONINFO i; HICON h; RECT r;
	int x, w; HBRUSH b;
	static const POINT Flash[] = { {9,3},{5,8},{8,8},{6,13},{11,7},{8,7} };
	#define FILL(l, t, rr, bb, col) (r.left = l, r.top = t, r.right = rr, r.bottom = bb, b = CreateSolidBrush(col), FillRect(d, &r, b), DeleteObject(b))
	o = SelectObject(d, m);
	FILL(0, 0, 16, 16, 0xffffff); FILL(0, 4, 14, 12, 0); FILL(14, 6, 16, 10, 0);
	if (P.Ac) { SelectObject(d, GetStockObject(BLACK_BRUSH)); Polygon(d, Flash, 6); }
	SelectObject(d, c);
	FILL(0, 0, 16, 16, 0); FILL(14, 6, 16, 10, 0x404040); FILL(1, 5, 13, 11, 0xffffff);
	w = P.Present && P.Percent >= 0 ? (P.Percent * 12 + 50) / 100 : 0;
	if (w) FILL(1, 5, 1 + w, 11, P.Percent > 20 ? 0x00a000 : P.Percent > 10 ? 0x00a0ff : 0x0000ff);
	if (!P.Present) for (x = 0; x < 6; x++) { SetPixel(d, 4 + x, 5 + x, 0xff); SetPixel(d, 9 - x, 5 + x, 0xff); }
	if (P.Ac) { b = CreateSolidBrush(0x00e0ff); SelectObject(d, b); Polygon(d, Flash, 6); SelectObject(d, GetStockObject(WHITE_BRUSH)); DeleteObject(b); }
	SelectObject(d, o);
	i.fIcon = TRUE; i.xHotspot = i.yHotspot = 0; i.hbmMask = m; i.hbmColor = c; h = CreateIconIndirect(&i);
	DeleteObject(m); DeleteObject(c); DeleteDC(d); ReleaseDC(NULL, s);
	return h;
}
static void Text(char *t) {
	if (!P.Present) lstrcpy(t, P.Ac ? "No battery, mains power" : "Battery unknown");
	else {
		if (P.Percent < 0) lstrcpy(t, "Battery"); else wsprintf(t, "Battery %d %%", P.Percent);
		lstrcat(t, P.Charging ? ", charging" : P.Ac ? ", mains power" : "");
	}
}
static void Show(DWORD What) {
	HICON Old = Nid.hIcon;
	Nid.cbSize = sizeof Nid; Nid.hWnd = Wnd; Nid.uID = 1; Nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE; Nid.uCallbackMessage = WM_TRAY;
	Nid.hIcon = Icon(); Text(Nid.szTip);
	if (!Shell_NotifyIcon(What, &Nid) && What == NIM_MODIFY) Shell_NotifyIcon(NIM_ADD, &Nid);
	if (Old) DestroyIcon(Old);
}
static void Update(BOOL Force) {
	PB_POWER n;
	if (!Call(IOCTL_PB_STATUS, NULL, 0, &n, sizeof n)) return;
	Force |= n.Percent != P.Percent || n.Ac != P.Ac || n.Charging != P.Charging || n.Present != P.Present;
	P = n;
	if (Force) Show(NIM_MODIFY);
	if (P.Ac || P.Percent > 15) Warned = FALSE;
	else if (P.Present && P.Percent >= 0 && P.Percent <= 10 && !Warned) {
		char t[160];
		Warned = TRUE; MessageBeep(MB_ICONHAND);
		wsprintf(t, "The battery is almost empty (%d %%).\nSave your work and connect the power adapter or shut down.", P.Percent);
		MessageBox(NULL, t, "PowerBook battery", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
	}
}
static BOOL IsRemovable(int d) { char r[] = "A:\\"; r[0] += d; return d > 1 && GetDriveType(r) == DRIVE_REMOVABLE && GetVolumeInformation(r, NULL, 0, NULL, NULL, NULL, NULL, 0); }	// only with a card in it
// Write everything to the card and take the volume off, so that the card can be pulled.
static void Eject(int d) {
	char n[] = "\\\\.\\A:", t[120]; HANDLE h; DWORD r; BOOL ok = FALSE; int i;
	n[4] += d;
	h = CreateFile(n, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (h != INVALID_HANDLE_VALUE) {
		FlushFileBuffers(h);
		for (i = 0; i < 10 && !(ok = DeviceIoControl(h, FSCTL_LOCK_VOLUME, NULL, 0, NULL, 0, &r, NULL)); i++) Sleep(200);
		if (ok) { DeviceIoControl(h, FSCTL_DISMOUNT_VOLUME, NULL, 0, NULL, 0, &r, NULL); DeviceIoControl(h, FSCTL_UNLOCK_VOLUME, NULL, 0, NULL, 0, &r, NULL); }
		CloseHandle(h);
	}
	wsprintf(t, ok ? "You can remove the card in drive %c: now." : "Drive %c: is in use. Close all files and windows on the card and try again.", 'A' + d);
	MessageBox(NULL, t, "PC Card", MB_OK | MB_SETFOREGROUND | (ok ? MB_ICONINFORMATION : MB_ICONWARNING));
}
static void StopDisk(void) {	// SCSI START STOP UNIT to the internal disk; needs an administrator, otherwise it stops by itself after five minutes
	struct { USHORT Length; UCHAR ScsiStatus, PathId, TargetId, Lun, CdbLength, SenseInfoLength, DataIn; ULONG DataTransferLength, TimeOutValue, DataBufferOffset, SenseInfoOffset; UCHAR Cdb[16]; } s;
	HANDLE h = CreateFile("\\\\.\\Scsi0:", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL); DWORD r;
	if (h == INVALID_HANDLE_VALUE) return;
	ZeroMemory(&s, sizeof s); s.Length = sizeof s; s.CdbLength = 6; s.DataIn = 2; s.TimeOutValue = 10; s.Cdb[0] = 0x1b;
	DeviceIoControl(h, 0x4d004, &s, sizeof s, &s, sizeof s, &r, NULL);
	CloseHandle(h);
}
static void Menu(void) {
	HMENU m = CreatePopupMenu(), b = CreatePopupMenu(), t = CreatePopupMenu(); POINT p; char s[80]; int i, best = 0, any = 0;
	Update(FALSE);
	Text(s); AppendMenu(m, MF_STRING | MF_GRAYED, 0, s); AppendMenu(m, MF_SEPARATOR, 0, NULL);
	#define DIST(a) ((a) < (int)P.Brightness ? (int)P.Brightness - (a) : (a) - (int)P.Brightness)
	for (i = 0; i < 5; i++) if (DIST(Bright[i]) < DIST(Bright[best])) best = i;
	for (i = 0; i < 5; i++) { wsprintf(s, "%d %%", Bright[i]); AppendMenu(b, MF_STRING | (i == best ? MF_CHECKED : 0), ID_BRIGHT + i, s); }
	for (i = 0; i < 6; i++) { if (Minutes[i]) wsprintf(s, "after %d min", Minutes[i]); else lstrcpy(s, "never"); AppendMenu(t, MF_STRING | ((DWORD)Minutes[i] == OffMin ? MF_CHECKED : 0), ID_TIME + i, s); }
	AppendMenu(m, MF_POPUP, (UINT)b, "&Brightness"); AppendMenu(m, MF_POPUP, (UINT)t, "Screen &off");
	AppendMenu(m, MF_STRING, ID_SLEEP, "&Sleep (any key wakes)");
	for (i = 2; i < 26; i++) if (IsRemovable(i)) { if (!any++) AppendMenu(m, MF_SEPARATOR, 0, NULL); wsprintf(s, "&Eject card %c:", 'A' + i); AppendMenu(m, MF_STRING, ID_EJECT + i, s); }
	AppendMenu(m, MF_SEPARATOR, 0, NULL); AppendMenu(m, MF_STRING, ID_EXIT, "E&xit");
	GetCursorPos(&p); SetForegroundWindow(Wnd);
	TrackPopupMenu(m, TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_RIGHTBUTTON, p.x, p.y, 0, Wnd, NULL);
	PostMessage(Wnd, WM_NULL, 0, 0);
	DestroyMenu(m);
}
static LRESULT CALLBACK Proc(HWND w, UINT m, WPARAM a, LPARAM b) {
	int i = LOWORD(a);
	if (m == TaskbarCreated && m) { Show(NIM_ADD); return 0; }
	switch (m) {
	case WM_TIMER: Update(FALSE); return 0;
	case WM_TRAY: if (b == WM_RBUTTONUP || b == WM_LBUTTONUP) Menu(); return 0;
	case WM_COMMAND:
		if (i == ID_EXIT) DestroyWindow(w);
		else if (i == ID_SLEEP) { Sleep(300); Call(IOCTL_PB_SLEEP, NULL, 0, NULL, 0); StopDisk(); }
		else if (i >= ID_EJECT) Eject(i - ID_EJECT);
		else if (i >= ID_TIME) { OffMin = Minutes[i - ID_TIME]; Set(IOCTL_PB_SCREEN_OFF, OffMin * 60); Config(TRUE); }
		else if (i >= ID_BRIGHT) Set(IOCTL_PB_BRIGHTNESS, Bright[i - ID_BRIGHT]);
		return 0;
	case WM_DESTROY: Shell_NotifyIcon(NIM_DELETE, &Nid); PostQuitMessage(0); return 0;
	}
	return DefWindowProc(w, m, a, b);
}
void Start(void) {
	WNDCLASS c; MSG m;
	if (FindWindow("PBPower", NULL)) ExitProcess(0);
	Dev = CreateFile("\\\\.\\PBPower", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (Dev == INVALID_HANDLE_VALUE) { MessageBox(NULL, "This program needs the drivers for the PowerBook 1400.", "PowerBook power", MB_ICONSTOP); ExitProcess(1); }
	SetErrorMode(SEM_FAILCRITICALERRORS);
	ZeroMemory(&c, sizeof c); c.lpfnWndProc = Proc; c.hInstance = GetModuleHandle(NULL); c.lpszClassName = "PBPower";
	RegisterClass(&c);
	TaskbarCreated = RegisterWindowMessage("TaskbarCreated");
	Wnd = CreateWindow("PBPower", "PowerBook power", 0, 0, 0, 0, 0, NULL, NULL, c.hInstance, NULL);
	Config(FALSE); Set(IOCTL_PB_SCREEN_OFF, OffMin * 60);
	Update(FALSE); Show(NIM_ADD);
	SetTimer(Wnd, 1, 5000, NULL);
	while (GetMessage(&m, NULL, 0, 0)) DispatchMessage(&m);
	ExitProcess(0);
}
void *memcpy(void *d, const void *s, unsigned n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned n) { char *a = d; while (n--) *a++ = c; return d; }
