// Test of the recording driver: records two seconds in several formats through winmm and writes C:\recN.wav and C:\rec.log.
#include <windows.h>
#include <mmsystem.h>
void *memset(void *d, int c, size_t n) { char *p = d; while (n--) *p++ = c; return d; }
void *memcpy(void *d, const void *s, size_t n) { char *p = d; const char *q = s; while (n--) *p++ = *q++; return d; }
static const struct { int Rate, Ch, Bits; } F[] = { { 22050, 2, 16 }, { 44100, 2, 16 }, { 11025, 1, 8 }, { 8000, 1, 16 }, { 22050, 2, 16 } };
static char Buf[8][16384], Text[200];
static HANDLE Log;
static LONG WINAPI Crash(EXCEPTION_POINTERS *x) {
	DWORD n; char t[300], m[260]; HMODULE h = 0; MEMORY_BASIC_INFORMATION b; CONTEXT *c = x->ContextRecord; DWORD a[2]; int i;
	a[0] = c->Iar; a[1] = c->Lr;
	wsprintfA(t, "\r\nCRASH %x info %x %x", x->ExceptionRecord->ExceptionCode, x->ExceptionRecord->ExceptionInformation[0], x->ExceptionRecord->ExceptionInformation[1]); WriteFile(Log, t, lstrlenA(t), &n, 0);
	for (i = 0; i < 2; i++) { m[0] = 0; VirtualQuery((void *)a[i], &b, sizeof b); GetModuleFileNameA(b.AllocationBase, m, 260); wsprintfA(t, " | %x base %x %s", a[i], b.AllocationBase, m); WriteFile(Log, t, lstrlenA(t), &n, 0); }
	for (i = 0; i < 14; i++) { wsprintfA(t, " r%d=%x", i, (&c->Gpr0)[i]); WriteFile(Log, t, lstrlenA(t), &n, 0); }
	ExitProcess(1); return 1;
}
void Entry(void) {
	DWORD n; int i, k, Next;
	Log = CreateFileA("C:\\rec.log", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); SetUnhandledExceptionFilter(Crash); SetErrorMode(SEM_NOALIGNMENTFAULTEXCEPT);	// WAVEFORMATEX is packed, the 603e does not do unaligned accesses in little-endian mode
	WAVEINCAPSA c; MMRESULT m;
	memset(&c, 0, sizeof c); m = waveInGetDevCapsA(0, &c, sizeof c);
	wsprintfA(Text, "devices %d caps %d '%s' formats %x channels %d\r\n", waveInGetNumDevs(), m, c.szPname, c.dwFormats, c.wChannels); WriteFile(Log, Text, lstrlenA(Text), &n, 0);
	for (i = 0; i < 5; i++) {
		WAVEFORMATEX w; HWAVEIN h; WAVEHDR H[8]; HANDLE e = CreateEventA(0, 0, 0, 0), f; DWORD t, Sum = 0, Want; MMTIME p; char Name[20]; DWORD Head[11];
		w.wFormatTag = 1; w.nChannels = F[i].Ch; w.nSamplesPerSec = F[i].Rate; w.wBitsPerSample = F[i].Bits; w.nBlockAlign = F[i].Ch * F[i].Bits / 8; w.nAvgBytesPerSec = w.nBlockAlign * F[i].Rate; w.cbSize = 0;
		Want = w.nAvgBytesPerSec * 2;
		m = waveInOpen(&h, WAVE_MAPPER, &w, (DWORD)e, 0, CALLBACK_EVENT);
		if (m) { wsprintfA(Text, "%d: open error %d\r\n", i, m); WriteFile(Log, Text, lstrlenA(Text), &n, 0); continue; }
		wsprintfA(Name, "C:\\rec%d.wav", i); f = CreateFileA(Name, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0); WriteFile(f, Head, 44, &n, 0);
		for (k = 0; k < 8; k++) { memset(&H[k], 0, sizeof H[k]); H[k].lpData = Buf[k]; H[k].dwBufferLength = 8192; waveInPrepareHeader(h, &H[k], sizeof H[k]); waveInAddBuffer(h, &H[k], sizeof H[k]); }
		t = GetTickCount(); m = waveInStart(h); Next = 0;
		if (i == 4) sndPlaySoundA("C:\\WINNT\\Media\\The Microsoft Sound.wav", SND_ASYNC);	// both directions at once
		while (Sum < Want && GetTickCount() - t < 6000) {
			WaitForSingleObject(e, 500);
			while (H[Next].dwFlags & WHDR_DONE && Sum < Want) {
				WriteFile(f, H[Next].lpData, H[Next].dwBytesRecorded, &n, 0); Sum += n;
				H[Next].dwFlags &= ~WHDR_DONE; waveInAddBuffer(h, &H[Next], sizeof H[Next]); Next = (Next + 1) & 7;
			}
		}
		t = GetTickCount() - t; Sleep(30); p.wType = TIME_BYTES; waveInGetPosition(h, &p, sizeof p);
		wsprintfA(Text, "%d: %d Hz %d ch %d bit: start %d, ", i, F[i].Rate, F[i].Ch, F[i].Bits, m); WriteFile(Log, Text, lstrlenA(Text), &n, 0);
		wsprintfA(Text, "%d bytes in %d ms, position %d, ", Sum, t, p.u.cb); WriteFile(Log, Text, lstrlenA(Text), &n, 0);
		m = waveInStop(h); Sleep(100);
		wsprintfA(Text, "stop %d: flags %x bytes %d", m, H[Next].dwFlags, H[Next].dwBytesRecorded); WriteFile(Log, Text, lstrlenA(Text), &n, 0);
		m = waveInReset(h); for (k = 0; k < 8; k++) waveInUnprepareHeader(h, &H[k], sizeof H[k]);
		wsprintfA(Text, ", reset %d close %d\r\n", m, waveInClose(h)); WriteFile(Log, Text, lstrlenA(Text), &n, 0);
		Head[0] = 'FFIR'; Head[1] = Sum + 36; Head[2] = 'EVAW'; Head[3] = ' tmf'; Head[4] = 16; memcpy(Head + 5, &w, 16); Head[9] = 'atad'; Head[10] = Sum;
		SetFilePointer(f, 0, 0, FILE_BEGIN); WriteFile(f, Head, 44, &n, 0); CloseHandle(f); CloseHandle(e);
	}
	WriteFile(Log, "end\r\n", 5, &n, 0); CloseHandle(Log); ExitProcess(0);
}
