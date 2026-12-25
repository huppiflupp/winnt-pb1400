// disktest SECONDS THREADS WRITES [KB]: small unbuffered requests close together, each thread on its own file. WRITES: of 16 requests that many are writes, KB: file size (2048).
// Each sector holds a pattern of its number and version. C:\PBTEST\disktest.log: every wrong request with its content.
#include <windows.h>
static HANDLE f; static CRITICAL_SECTION Cs; static DWORD T0; static ULONG Secs, Writes, KB; static LONG Reads, Wr, Bad, Busy;
static void Say(const char *m, ULONG a, ULONG b, ULONG c, ULONG d, ULONG e) { char t[200]; DWORD n; wsprintfA(t, m, a, b, c, d, e); EnterCriticalSection(&Cs); WriteFile(f, t, lstrlenA(t), &n, 0); FlushFileBuffers(f); LeaveCriticalSection(&Cs); }
#define V(t, p, v, k) (((t) << 28 | (p) << 14 | (v)) * 0x9E3779B1u + (k))
static DWORD WINAPI Work(LPVOID x) {
	ULONG t = (ULONG)x, n = KB / 4, i, k, p, s, r = t * 77777 + 1, o; char Name[40]; HANDLE h; DWORD w; USHORT *ver = VirtualAlloc(0, n * 2, MEM_COMMIT, PAGE_READWRITE); ULONG *b = VirtualAlloc(0, 65536, MEM_COMMIT, PAGE_READWRITE);
	wsprintfA(Name, "C:\\PBTEST\\disktest%d.tmp", t); h = CreateFileA(Name, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH | FILE_FLAG_DELETE_ON_CLOSE, 0);
	if (h == INVALID_HANDLE_VALUE) { Say("no file %d\r\n", GetLastError(), 0, 0, 0, 0); return 0; }
	for (p = 0; p < n; p += 16) { for (i = 0; i < 16; i++) for (k = 0; k < 1024; k++) b[i * 1024 + k] = V(t, p + i, 0, k); WriteFile(h, b, 65536, &w, 0); }
	while (GetTickCount() - T0 < Secs * 1000) {
		r = r * 1103515245 + 12345; o = r >> 16; s = 1 << (o & 3 ? 0 : (o >> 2 & 3)); p = (r >> 8) % (n - s);
		if ((o >> 8 & 15) < Writes) {
			for (i = 0; i < s; i++) { ver[p + i] = (ver[p + i] + 1) & 0x3fff; for (k = 0; k < 1024; k++) b[i * 1024 + k] = V(t, p + i, ver[p + i], k); }
			SetFilePointer(h, p * 4096, 0, FILE_BEGIN); if (!WriteFile(h, b, s * 4096, &w, 0)) Say("write error %d\r\n", GetLastError(), 0, 0, 0, 0); InterlockedIncrement(&Wr);
		} else {
			for (k = 0; k < s * 1024; k++) b[k] = 0x55555555;
			SetFilePointer(h, p * 4096, 0, FILE_BEGIN); if (!ReadFile(h, b, s * 4096, &w, 0)) Say("read error %d\r\n", GetLastError(), 0, 0, 0, 0); InterlockedIncrement(&Reads);
			for (i = 0; i < s; i++) { int m = 0, First = -1; for (k = 0; k < 1024; k++) if (b[i * 1024 + k] != V(t, p + i, ver[p + i], k)) { if (First < 0) First = k; m++; }
				if (m) { InterlockedIncrement(&Bad); if (b[i * 1024 + First] == 0x800080) InterlockedIncrement(&Busy); if (Bad < 60) { Say("%d ms: thread %d page %d of %d, wrong words %d", GetTickCount() - T0, t, i, s, m); Say(" from %x: %x %x %x\r\n", First * 4, b[i * 1024 + First], b[i * 1024 + ((First + 1) & 1023)], b[i * 1024 + 1023], 0); }
					ReadFile(h, 0, 0, &w, 0); } }
		}
	}
	CloseHandle(h); return 0;
}
static ULONG Num(char **p) { ULONG v = 0; while (**p == ' ') (*p)++; while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0'; return v; }
void Start(void) {
	char *p = GetCommandLineA(); ULONG n, i; HANDLE h[8]; DWORD Id;
	while (*p && *p != ' ') p++; Secs = Num(&p); n = Num(&p); Writes = Num(&p); KB = Num(&p); if (!KB) KB = 2048; if (n > 8) n = 8;
	InitializeCriticalSection(&Cs); f = CreateFileA("C:\\PBTEST\\disktest.log", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0); T0 = GetTickCount();
	for (i = 0; i < n; i++) h[i] = CreateThread(0, 0, Work, (LPVOID)i, 0, &Id);
	WaitForMultipleObjects(n, h, TRUE, INFINITE);
	Say("done: %d reads, %d writes, %d wrong pages, %d of them 'busy', %d s\r\n", Reads, Wr, Bad, Busy, (GetTickCount() - T0) / 1000); ExitProcess(0);
}
