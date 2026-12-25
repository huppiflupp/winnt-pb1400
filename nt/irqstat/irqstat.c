// irqstat 6870 PAUSE_ms COUNT: counters of the HAL per interval (read-only): PMU IDE0 IDE1 NET ASC CARD0 CARD1, found by the watchdog, external interrupts, too early,
// disk requests done, its state, rescued, rubbish; and how late Sleep comes back.
#include <windows.h>
typedef struct { USHORT Len, Max; WCHAR *b; } US; typedef struct { ULONG Len; HANDLE Root; US *Name; ULONG At; void *Sd, *Qos; } OA;
typedef LONG (WINAPI *OPENS)(HANDLE *, ULONG, OA *); typedef LONG (WINAPI *QUERY)(int, void *, ULONG, ULONG *); typedef LONG (WINAPI *MAP)(HANDLE, HANDLE, void **, ULONG, ULONG, LARGE_INTEGER *, ULONG *, ULONG, ULONG, ULONG);
static ULONG M[16384]; static HANDLE f;
static void Say(const char *m, ULONG a, ULONG b, ULONG c, ULONG d, ULONG e) { char t[200]; DWORD n; wsprintfA(t, m, a, b, c, d, e); WriteFile(f, t, lstrlenA(t), &n, 0); FlushFileBuffers(f); }
static ULONG Num(char **p, int r) { ULONG v = 0; char c; while (**p == ' ') (*p)++; for (; (c = **p) && c != ' '; (*p)++) v = v * r + (c <= '9' ? c - '0' : (c | 32) - 'a' + 10); return v; }
void Start(void) {
	HMODULE N = GetModuleHandleA("ntdll.dll"); static WCHAR Name[] = L"\\Device\\PhysicalMemory"; US u = { sizeof Name - 2, sizeof Name, Name }; OA a = { sizeof a, 0, &u, 0x40, 0, 0 };
	char *p = GetCommandLineA(); static char t[300]; ULONG rva, ps, n, i, k, L, Base = 0, z = 8192, r, x, T, a0[18], a1[18]; HANDLE s; void *v = 0; LARGE_INTEGER o; volatile ULONG *D; DWORD w;
	while (*p && *p != ' ') p++; rva = Num(&p, 16); ps = Num(&p, 10); n = Num(&p, 10);
	f = CreateFileA("C:\\PBTEST\\irqstat.log", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
	r = ((QUERY)GetProcAddress(N, "NtQuerySystemInformation"))(11, M, sizeof M, &L); if (r) { Say("modules %x\r\n", r, 0, 0, 0, 0); ExitProcess(1); }
	for (i = 0; i < M[0]; i++) { char *q = (char *)&M[1 + 71 * i + 7]; q += *(USHORT *)((char *)&M[1 + 71 * i] + 26); if (!lstrcmpiA(q, "hal.dll")) Base = M[1 + 71 * i + 2]; }
	Say("hal.dll at %x\r\n", Base, 0, 0, 0, 0); if (Base < 0x80000000 || Base >= 0x82000000) ExitProcess(1);
	r = ((OPENS)GetProcAddress(N, "NtOpenSection"))(&s, 4, &a); o.QuadPart = (Base + rva & 0x7ffff000); x = o.LowPart;
	if (!r) r = ((MAP)GetProcAddress(N, "NtMapViewOfSection"))(s, GetCurrentProcess(), &v, 0, 8192, &o, &z, 2, 0, PAGE_READONLY); if (r) { Say("map %x\r\n", r, 0, 0, 0, 0); ExitProcess(1); }
	D = (volatile ULONG *)((char *)v + (x - o.LowPart) + (rva & 4095));
	for (i = 0; i <= n; i++) {
		for (k = 0; k < 10; k++) a1[k] = D[k]; for (k = 0; k < 8; k++) a1[10 + k] = D[0xe0 + k];	// HalPbDisk is 0x380 bytes further
		if (!i) Say("start: watchdog %d external %d early %d disk %d rescued %d\r\n", a1[7], a1[8], a1[9], a1[10], a1[15]);
		else { char *q = t; q += wsprintfA(q, "%4d ms", GetTickCount() - T); for (k = 0; k < 11; k++) q += wsprintfA(q, " %6d", a1[k] - a0[k]); wsprintfA(q, " | %x %d %d\r\n", a1[13], a1[15] - a0[15], a1[16] - a0[16]); WriteFile(f, t, lstrlenA(t), &w, 0); }
		for (k = 0; k < 18; k++) a0[k] = a1[k];
		T = GetTickCount(); Sleep(ps);
	}
	Say("end: watchdog %d external %d early %d disk %d rescued %d\r\n", a1[7], a1[8], a1[9], a1[10], a1[15]); Say("rubbish %d last %x\r\n", a1[16], a1[17], 0, 0, 0);
	for (i = Base = 0; i < M[0]; i++) { char *q = (char *)&M[1 + 71 * i + 7]; q += *(USHORT *)((char *)&M[1 + 71 * i] + 26); if (!lstrcmpiA(q, "atapi.sys")) { Base = M[1 + 71 * i + 2]; L = M[1 + 71 * i + 3]; } }
	if (Base >= 0x80000000 && Base < 0x82000000 && L < 0x20000) {	// mapped page by page: the image is in one piece there
		o.QuadPart = Base & 0x7ffff000; z = L + (Base & 4095) + 4095 & ~4095; v = 0;
		r = ((MAP)GetProcAddress(N, "NtMapViewOfSection"))(s, GetCurrentProcess(), &v, 0, z, &o, &z, 2, 0, PAGE_READONLY);
		if (!r) { D = (volatile ULONG *)((char *)v + (Base & 4095)); for (i = 0; i + 8 <= L / 4; i++) if (D[i] == 0x70624964 && D[i + 1] == 0x65446961) { Say("disk: DRQ after the last word up to %d us, over 1 us %d of %d reads", D[i + 2], D[i + 3], D[i + 4], 0, 0); Say("; interrupts without data %d, with BSY+DRQ %d, status %x\r\n", D[i + 5], D[i + 6], D[i + 7], 0, 0); break; } }
	}
	ExitProcess(0);
}
