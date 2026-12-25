// soundtest MODE [ARG]: test signals for the microphone. Log: C:\PBTEST\probe.log. All tones 1000 Hz sine unless noted.
// 0 formats: 7 rates x 8/16 bit x mono/stereo, 400 ms each, 300 ms gaps   1 long tone, ARG seconds, 4 buffers of 35 ms (like Doom)
// 2 control: stop in the middle, pause and go on, volume 100/50/25 %, second open while playing   3 system: Beep, MessageBeep, PlaySound   4 ARG x open/200 ms/close
// 5 like 1, but with a time critical thread   6 one buffer of 8.5 s (only the driver works)
#include <windows.h>
#include <mmsystem.h>
static char D[200000]; static HANDLE f; static WAVEFORMATEX w; static WAVEHDR h[4]; static HWAVEOUT o; static double Ph;
static int Num(char **p) { int v = 0; while (**p == ' ') (*p)++; while (**p >= '0' && **p <= '9') v = v * 10 + *(*p)++ - '0'; return v; }
static void Say(const char *m, int a, int b, int c, int d, int e) { char t[200]; DWORD n; wsprintfA(t, m, a, b, c, d, e); WriteFile(f, t, lstrlenA(t), &n, 0); }
static double Sin(double x) { double y, z; while (x > 3.14159265358979) x -= 6.28318530717959; y = x * x; z = x * (1 - y / 6 * (1 - y / 20 * (1 - y / 42 * (1 - y / 72 * (1 - y / 110 * (1 - y / 156)))))); return z; }
static int Gen(char *p, int ms) {	// ms of the tone in the current format, phase goes on
	int n = w.nSamplesPerSec * ms / 1000, i, c;
	for (i = 0; i < n; i++) {
		int v = (int)(Sin(Ph) * 5000); Ph += 6283.18530717959 / w.nSamplesPerSec; if (Ph > 6.28318530717959) Ph -= 6.28318530717959;
		for (c = 0; c < w.nChannels; c++) if (w.wBitsPerSample == 16) { *(short *)p = v; p += 2; } else *p++ = (v >> 8) + 128;
	}
	return n * w.nBlockAlign;
}
static int Open(int Rate, int Bits, int Ch) {
	w.wFormatTag = 1; w.nChannels = Ch; w.nSamplesPerSec = Rate; w.wBitsPerSample = Bits; w.nBlockAlign = Ch * Bits / 8; w.nAvgBytesPerSec = Rate * w.nBlockAlign;
	Ph = 0; return waveOutOpen(&o, WAVE_MAPPER, &w, 0, 0, 0);
}
static int Put(int k, char *d, int n) { h[k].lpData = d; h[k].dwBufferLength = n; h[k].dwFlags = 0; waveOutPrepareHeader(o, &h[k], sizeof h[k]); return waveOutWrite(o, &h[k], sizeof h[k]); }
static int Wait(int k, int ms) { DWORD t = GetTickCount(); while (!(h[k].dwFlags & WHDR_DONE) && GetTickCount() - t < (DWORD)ms) Sleep(5); return h[k].dwFlags & WHDR_DONE ? (int)(GetTickCount() - t) : -1; }
static void End(void) { waveOutReset(o); waveOutUnprepareHeader(o, &h[0], sizeof h[0]); waveOutClose(o); }
void Start(void) {
	static const int R[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000 };
	char *p = GetCommandLineA(); int m, a, i, b, c, r, n, t, Late; DWORD T;
	while (*p && *p != ' ') p++; m = Num(&p); a = Num(&p);
	f = CreateFileA("C:\\PBTEST\\probe.log", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
	if (m == 0) for (i = 0; i < 7; i++) for (b = 8; b <= 16; b += 8) for (c = 1; c <= 2; c++) {
		r = Open(R[i], b, c); if (r) { Say("%d Hz %d bit %d ch: open %d\r\n", R[i], b, c, r, 0); continue; }
		n = Gen(D, 400); r = Put(0, D, n); t = Wait(0, 3000); Say("%d Hz %d bit %d ch: write %d done %d ms\r\n", R[i], b, c, r, t); Sleep(150); End(); Sleep(150);
	}
	if (m == 5) { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL); m = 1; }
	if (m == 6) { r = Open(22050, 8, 1); Put(0, D, Gen(D, 8500)); t = Wait(0, 15000); Say("one buffer: open %d, done after %d ms\r\n", r, t, 0, 0, 0); End(); }
	if (m == 1) {
		r = Open(22050, 16, 2); T = GetTickCount(); Late = 0; n = 0; if (!r) for (i = 0; i < 4; i++) Put(i, D + i * 8000, Gen(D + i * 8000, 40));
		while (!r && GetTickCount() - T < (DWORD)a * 1000) { int q = 0; for (i = 0; i < 4; i++) if (h[i].dwFlags & WHDR_DONE) q++; if (q == 4) Late++;
			if (h[n].dwFlags & WHDR_DONE) { waveOutUnprepareHeader(o, &h[n], sizeof h[n]); Put(n, D + n * 8000, Gen(D + n * 8000, 40)); n = (n + 1) & 3; } else Sleep(5); }
		Say("long tone: open %d, ran dry %d times\r\n", r, Late, 0, 0, 0); if (!r) End();
	}
	if (m == 2) {
		HWAVEOUT o2; r = Open(22050, 16, 2); Put(0, D, Gen(D, 1500)); Sleep(500); T = GetTickCount(); r = waveOutReset(o); Say("stop: %d, took %d ms, done %d\r\n", r, GetTickCount() - T, h[0].dwFlags & 1, 0, 0);
		waveOutUnprepareHeader(o, &h[0], sizeof h[0]); Sleep(500);
		Put(0, D, Gen(D, 1200)); Sleep(400); r = waveOutPause(o); Sleep(500); i = waveOutRestart(o); t = Wait(0, 3000); Say("pause %d, go on %d, done after %d ms\r\n", r, i, t, 0, 0); waveOutUnprepareHeader(o, &h[0], sizeof h[0]); Sleep(500);
		for (i = 0; i < 3; i++) { static const DWORD V[] = { 0xffffffff, 0x80008000, 0x40004000 }; r = waveOutSetVolume(o, V[i]); Put(0, D, Gen(D, 400)); if (!i) Say("second open while playing: %d (4 = in use)\r\n", waveOutOpen(&o2, WAVE_MAPPER, &w, 0, 0, 0), 0, 0, 0, 0);
			t = Wait(0, 2000); Say("volume %x: %d, done %d ms\r\n", V[i], r, t, 0, 0); waveOutUnprepareHeader(o, &h[0], sizeof h[0]); Sleep(400); }
		waveOutSetVolume(o, 0xffffffff); End();
	}
	if (m == 3) {
		r = Beep(1000, 400); Say("Beep %d\r\n", r, 0, 0, 0, 0); Sleep(500); r = MessageBeep(0xffffffff); Say("MessageBeep simple %d\r\n", r, 0, 0, 0, 0); Sleep(800); r = MessageBeep(0); Say("MessageBeep default %d\r\n", r, 0, 0, 0, 0); Sleep(1200);
		T = GetTickCount(); r = PlaySoundA("c:\\winnt\\media\\tada.wav", 0, SND_FILENAME | SND_NODEFAULT); Say("PlaySound tada %d after %d ms\r\n", r, GetTickCount() - T, 0, 0, 0); Sleep(500);
	}
	if (m == 4) for (n = i = 0; i < a; i++) { r = Open(22050, 16, 2); if (r) { Say("%d: open %d\r\n", i, r, 0, 0, 0); break; } Put(0, D, Gen(D, 200)); if (Wait(0, 2000) < 0) { Say("%d: never done\r\n", i, 0, 0, 0, 0); n++; } if (i & 1) Sleep(150); End(); if (i % 3 == 0) Sleep(200); if (i == a - 1) Say("%d starts, %d bad\r\n", a, n, 0, 0, 0); }
	Say("done\r\n", 0, 0, 0, 0, 0); CloseHandle(f); ExitProcess(0);
}
