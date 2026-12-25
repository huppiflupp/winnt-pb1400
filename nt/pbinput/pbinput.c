// Keyboard and mouse port driver for the ADB devices behind the PMU of the PowerBook 1400.
// Installed under the name i8042prt.sys. Option = Alt, Command = Windows key, Command + click = right button,
// Control + Option + Delete = Ctrl+Alt+Del.
#include <ntddk.h>
#include <kbdmou.h>
#include "../inc/pb.h"

#define E0 0x100
static const USHORT Set1[128] = {
	0x1e,0x1f,0x20,0x21,0x23,0x22,0x2c,0x2d,0x2e,0x2f,0x56,0x30,0x10,0x11,0x12,0x13,
	0x15,0x14,0x02,0x03,0x04,0x05,0x07,0x06,0x0d,0x0a,0x08,0x0c,0x09,0x0b,0x1b,0x18,
	0x16,0x1a,0x17,0x19,0x1c,0x26,0x24,0x28,0x25,0x27,0x2b,0x33,0x35,0x31,0x32,0x34,
	0x0f,0x39,0x29,0x0e,E0|0x1c,0x01,0x1d,E0|0x5b,0x2a,0x3a,0x38,E0|0x4b,E0|0x4d,E0|0x50,E0|0x48,0,
	0,0x53,0,0x37,0,0x4e,0,0x45,0,0,0,E0|0x35,E0|0x1c,0,0x4a,0,
	0,0,0x52,0x4f,0x50,0x51,0x4b,0x4c,0x4d,0x47,0,0x48,0x49,0,0,0,
	0x3f,0x40,0x41,0x3d,0x42,0x43,0,0x57,0,E0|0x37,0,0x46,0,0x44,0,0x58,
	0,0x45,E0|0x52,E0|0x47,E0|0x49,E0|0x53,0x3e,E0|0x4f,0x3c,E0|0x51,0x3b,0x36,E0|0x38,E0|0x1d,0,0 };

static PDEVICE_OBJECT Kbd, Mou;
static CONNECT_DATA KbdClass, MouClass;
static LONG KbdOn, MouOn;
static KEYBOARD_INDICATOR_PARAMETERS Leds;
static KEYBOARD_TYPEMATIC_PARAMETERS Typematic = { 0, 30, 400 };
static KDPC Dpc, TimerDpc;
static KTIMER Timer;
static PKINTERRUPT Interrupt;
static UCHAR Down[128];
static UCHAR Buttons;
static USHORT Repeat;		// scan code that repeats
static LONG RepeatIn, Idle;	// ms
#define TICK 30
static PDEVICE_OBJECT Pwr;
// Brightness while the light is on, as the PMU counts: measured on the machine, 1 is the brightest, 96 the darkest, from 100 on and at 0 it is off.
static UCHAR Level = 16;
#define PMU_OFF 127
static BOOLEAN Dark, Slept;	// Slept: dark by command; then only keys and clicks wake, or the hand still on the pointer would
static ULONG DarkAfter, Quiet;	// ms

static void Backlight(UCHAR v) { UCHAR r[16]; HalPmuCommand(0x41, FALSE, 1, &v, 0, r); }
static void GoDark(BOOLEAN Command) {
	if (Dark) return;
	Dark = TRUE; Slept = Command; Repeat = 0; Backlight(PMU_OFF);
}
// TRUE: this was the key that only switches the light on
static BOOLEAN Wake(void) {
	Quiet = 0;
	if (!Dark) return FALSE;
	Dark = FALSE; Backlight(Level);
	return TRUE;
}

static void Key(USHORT Code, BOOLEAN Up) {
	KEYBOARD_INPUT_DATA d; ULONG n = 0;
	if (!KbdOn || !KbdClass.ClassService) return;
	RtlZeroMemory(&d, sizeof d);
	d.MakeCode = Code & 0x7f; d.Flags = (Code & E0 ? KEY_E0 : 0) | (Up ? KEY_BREAK : 0);
	((PSERVICE_CALLBACK_ROUTINE)KbdClass.ClassService)(KbdClass.ClassDeviceObject, &d, &d + 1, &n);
}
static void AdbKey(UCHAR b) {
	UCHAR k = b & 0x7f; BOOLEAN Up = b >> 7; USHORT c;
	if (b == 0xff) return;
	c = Set1[k];
	if (!c) return;
	if (k == 0x33 && (Down[0x36] || Down[0x7d]) && (Down[0x3a] || Down[0x7c])) c = E0 | 0x53;
	if (!Up && Down[k]) return;
	if (!Up && Wake()) return;
	if (Up && !Down[k]) return;
	Down[k] = !Up;
	if (k == 0x39) { Key(c, FALSE); Key(c, TRUE); return; }	// the ADB caps lock key locks mechanically
	Key(c, Up);
	if (Up) { if (Repeat == c) Repeat = 0; }
	else if (k != 0x36 && k != 0x37 && k != 0x38 && k != 0x3a && k < 0x7b) { Repeat = c; RepeatIn = Typematic.Delay; }
}
static BOOLEAN Swallow;	// the click that switched the light on is still held
static void AdbMouse(UCHAR a, UCHAR b) {
	MOUSE_INPUT_DATA d; ULONG n = 0; UCHAR now, ch;
	RtlZeroMemory(&d, sizeof d);
	d.LastY = (LONG)((a & 0x7f) ^ 0x40) - 0x40; d.LastX = (LONG)((b & 0x7f) ^ 0x40) - 0x40;
	now = a & 0x80 ? 0 : Buttons ? Buttons & 1 ? 1 : 2 : Down[0x37] ? 2 : 1;
	if (!(b & 0x80)) now |= 2;
	ch = now ^ Buttons;
	if (Dark && !Slept && !ch && (d.LastX || d.LastY)) Wake();
	if (Dark) { if (ch & now) { Wake(); Swallow = TRUE; } else if (!ch) return; }
	if (Swallow) { if (!now) Swallow = FALSE; return; }
	Buttons = now; Quiet = 0;
	if (ch & 1) d.ButtonFlags |= now & 1 ? MOUSE_LEFT_BUTTON_DOWN : MOUSE_LEFT_BUTTON_UP;
	if (ch & 2) d.ButtonFlags |= now & 2 ? MOUSE_RIGHT_BUTTON_DOWN : MOUSE_RIGHT_BUTTON_UP;
	if (!MouOn || !MouClass.ClassService || (!ch && !d.LastX && !d.LastY)) return;
	((PSERVICE_CALLBACK_ROUTINE)MouClass.ClassService)(MouClass.ClassDeviceObject, &d, &d + 1, &n);
}
static void Read(void) {
	UCHAR r[16]; LONG i, n;
	for (i = 0; i < 8; i++) {
		n = HalPmuCommand(0x78, FALSE, 0, NULL, -1, r);
		if (n < 1 || !r[0]) return;
		if (r[0] & 0x10 && n >= 4) {
			if (r[1] >> 4 == 2) { AdbKey(r[2]); AdbKey(r[3]); }
			else if (r[1] >> 4 == 3) AdbMouse(r[2], r[3]);
		}
	}
}
static void ReadDpc(PKDPC D, PVOID C, PVOID A, PVOID B) { Idle = 0; Read(); }
static void Tick(PKDPC D, PVOID C, PVOID A, PVOID B) {
	LARGE_INTEGER t;
	t.QuadPart = -10000 * TICK; KeSetTimer(&Timer, t, &TimerDpc);
	if ((Idle += TICK) >= 500) { Idle = 0; Read(); }	// in case an edge got lost
	if (DarkAfter && !Dark && (Quiet += TICK) >= DarkAfter) GoDark(FALSE);
	if (Repeat && (RepeatIn -= TICK) <= 0) { Key(Repeat, FALSE); RepeatIn = 1000 / (Typematic.Rate ? Typematic.Rate : 30); }
}
static BOOLEAN Isr(PKINTERRUPT I, PVOID C) { KeInsertQueueDpc(&Dpc, NULL, NULL); return TRUE; }

static NTSTATUS Create(PDEVICE_OBJECT D, PIRP Irp) {
	Irp->IoStatus.Status = STATUS_SUCCESS; Irp->IoStatus.Information = 0;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}
static NTSTATUS Ioctl(PDEVICE_OBJECT D, PIRP Irp) {
	PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
	ULONG in = s->Parameters.DeviceIoControl.InputBufferLength, out = s->Parameters.DeviceIoControl.OutputBufferLength, n = 0;
	PVOID b = Irp->AssociatedIrp.SystemBuffer;
	NTSTATUS st = STATUS_SUCCESS;
#define NEED(x) if (out < (n = (x))) { n = 0; st = STATUS_BUFFER_TOO_SMALL; break; }
	switch (s->Parameters.DeviceIoControl.IoControlCode) {
	case IOCTL_INTERNAL_KEYBOARD_CONNECT: KbdClass = *(PCONNECT_DATA)s->Parameters.DeviceIoControl.Type3InputBuffer; break;
	case IOCTL_INTERNAL_MOUSE_CONNECT: MouClass = *(PCONNECT_DATA)s->Parameters.DeviceIoControl.Type3InputBuffer; break;
	case IOCTL_INTERNAL_KEYBOARD_ENABLE: InterlockedIncrement(&KbdOn); break;
	case IOCTL_INTERNAL_KEYBOARD_DISABLE: InterlockedDecrement(&KbdOn); break;
	case IOCTL_INTERNAL_MOUSE_ENABLE: InterlockedIncrement(&MouOn); break;
	case IOCTL_INTERNAL_MOUSE_DISABLE: InterlockedDecrement(&MouOn); break;
	case IOCTL_KEYBOARD_QUERY_ATTRIBUTES: { PKEYBOARD_ATTRIBUTES a = b;
		NEED(sizeof *a)
		RtlZeroMemory(a, sizeof *a);
		a->KeyboardIdentifier.Type = 4; a->KeyboardMode = 1; a->NumberOfFunctionKeys = 12; a->NumberOfIndicators = 3;
		a->NumberOfKeysTotal = 101; a->InputDataQueueLength = 100;
		a->KeyRepeatMinimum.Rate = 2; a->KeyRepeatMinimum.Delay = 250; a->KeyRepeatMaximum.Rate = 30; a->KeyRepeatMaximum.Delay = 1000;
		break; }
	case IOCTL_KEYBOARD_QUERY_INDICATOR_TRANSLATION: { PKEYBOARD_INDICATOR_TRANSLATION t = b;
		NEED(FIELD_OFFSET(KEYBOARD_INDICATOR_TRANSLATION, IndicatorList) + 3 * sizeof(INDICATOR_LIST))
		t->NumberOfIndicatorKeys = 3;
		t->IndicatorList[0].MakeCode = 0x3a; t->IndicatorList[0].IndicatorFlags = KEYBOARD_CAPS_LOCK_ON;
		t->IndicatorList[1].MakeCode = 0x45; t->IndicatorList[1].IndicatorFlags = KEYBOARD_NUM_LOCK_ON;
		t->IndicatorList[2].MakeCode = 0x46; t->IndicatorList[2].IndicatorFlags = KEYBOARD_SCROLL_LOCK_ON;
		break; }
	case IOCTL_KEYBOARD_QUERY_INDICATORS: NEED(sizeof Leds) *(PKEYBOARD_INDICATOR_PARAMETERS)b = Leds; break;
	case IOCTL_KEYBOARD_SET_INDICATORS: if (in < sizeof Leds) st = STATUS_INVALID_PARAMETER; else Leds = *(PKEYBOARD_INDICATOR_PARAMETERS)b; break;
	case IOCTL_KEYBOARD_QUERY_TYPEMATIC: NEED(sizeof Typematic) *(PKEYBOARD_TYPEMATIC_PARAMETERS)b = Typematic; break;
	case IOCTL_KEYBOARD_SET_TYPEMATIC: if (in < sizeof Typematic) st = STATUS_INVALID_PARAMETER; else Typematic = *(PKEYBOARD_TYPEMATIC_PARAMETERS)b; break;
	case IOCTL_MOUSE_QUERY_ATTRIBUTES: { PMOUSE_ATTRIBUTES a = b;
		NEED(sizeof *a)
		RtlZeroMemory(a, sizeof *a);
		a->MouseIdentifier = MOUSE_I8042_HARDWARE; a->NumberOfButtons = 2; a->SampleRate = 60; a->InputDataQueueLength = 100;
		break; }
	default: st = STATUS_INVALID_DEVICE_REQUEST;
	}
	Irp->IoStatus.Status = st; Irp->IoStatus.Information = n;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return st;
}
static NTSTATUS Power(PDEVICE_OBJECT D, PIRP Irp) {
	PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
	ULONG in = s->Parameters.DeviceIoControl.InputBufferLength, out = s->Parameters.DeviceIoControl.OutputBufferLength, n = 0;
	ULONG *a = Irp->AssociatedIrp.SystemBuffer;
	NTSTATUS st = STATUS_SUCCESS;
	KIRQL Old;
	if (D != Pwr) st = STATUS_INVALID_DEVICE_REQUEST;
	else switch (s->Parameters.DeviceIoControl.IoControlCode) {
	case IOCTL_PB_STATUS: { PB_POWER *p = (PVOID)a; UCHAR r[16]; LONG l;
		NEED(sizeof *p)
		RtlZeroMemory(p, sizeof *p);
		p->Percent = -1; p->Dark = Dark; p->Brightness = 100 - (Level - 1) * 99 / 95;
		l = HalPmuCommand(0x6f, TRUE, 0, NULL, -1, r);
		if (l < 6) { st = STATUS_DEVICE_NOT_READY; n = 0; break; }
		RtlCopyMemory(p->Raw, r, 6);
		p->Ac = r[1] & 1; p->Charging = r[1] >> 1 & 1; p->Present = r[1] >> 2 & 1;
		if (!p->Present) break;
		p->Charge = r[2]; p->Maximum = r[3]; p->Current = (signed char)r[4]; p->Voltage = r[5];
		if (r[3]) { p->Percent = r[2] * 100 / r[3]; if (p->Percent > 100) p->Percent = 100; }
		break; }
	case IOCTL_PB_BRIGHTNESS: case IOCTL_PB_SCREEN_OFF: case IOCTL_PB_SLEEP:
		if (s->Parameters.DeviceIoControl.IoControlCode != IOCTL_PB_SLEEP && in < 4) { st = STATUS_INVALID_PARAMETER; break; }
		KeRaiseIrql(DISPATCH_LEVEL, &Old);	// against the DPCs, one processor
		if (s->Parameters.DeviceIoControl.IoControlCode == IOCTL_PB_SLEEP) GoDark(TRUE);
		else if (s->Parameters.DeviceIoControl.IoControlCode == IOCTL_PB_SCREEN_OFF) { DarkAfter = *a > 86400 ? 0 : *a * 1000; Quiet = 0; }
		else { { ULONG v = *a < 1 ? 1 : *a > 100 ? 100 : *a; Level = (UCHAR)(1 + (100 - v) * 95 / 99); } if (!Dark) Backlight(Level); }
		KeLowerIrql(Old);
		break;
	default: st = STATUS_INVALID_DEVICE_REQUEST;
	}
	Irp->IoStatus.Status = st; Irp->IoStatus.Information = n;
	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return st;
}
static NTSTATUS Port(PDRIVER_OBJECT Driver, PUNICODE_STRING Path, PWSTR Name, PWSTR Map, PDEVICE_OBJECT *Out) {
	UNICODE_STRING u; NTSTATUS s;
	RtlInitUnicodeString(&u, Name);
	s = IoCreateDevice(Driver, 0, &u, FILE_DEVICE_8042_PORT, 0, FALSE, Out);
	if (!NT_SUCCESS(s)) return s;
	(*Out)->Flags |= DO_BUFFERED_IO;
	return RtlWriteRegistryValue(RTL_REGISTRY_DEVICEMAP, Map, Name, REG_SZ, Path->Buffer, Path->Length + 2);
}
NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path) {
	static const UCHAR Poll[4] = { 0, 0x86, 0, 0x0c };
	UCHAR r[16]; KIRQL Irql; KAFFINITY Aff; ULONG v; NTSTATUS s;
	s = Port(Driver, Path, L"\\Device\\KeyboardPort0", L"KeyboardPort", &Kbd);
	if (!NT_SUCCESS(s)) return s;
	s = Port(Driver, Path, L"\\Device\\PointerPort0", L"PointerPort", &Mou);
	if (!NT_SUCCESS(s)) return s;
	{	// not worth failing for
		UNICODE_STRING u, l;
		RtlInitUnicodeString(&u, L"\\Device\\PBPower"); RtlInitUnicodeString(&l, L"\\DosDevices\\PBPower");
		if (NT_SUCCESS(IoCreateDevice(Driver, 0, &u, FILE_DEVICE_UNKNOWN, 0, FALSE, &Pwr))) { Pwr->Flags |= DO_BUFFERED_IO; IoCreateSymbolicLink(&l, &u); }
	}
	Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = Power;
	Driver->MajorFunction[IRP_MJ_CREATE] = Create; Driver->MajorFunction[IRP_MJ_CLOSE] = Create;
	Driver->MajorFunction[IRP_MJ_FLUSH_BUFFERS] = Create; Driver->MajorFunction[IRP_MJ_CLEANUP] = Create;
	Driver->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = Ioctl;
	KeInitializeDpc(&Dpc, ReadDpc, NULL); KeInitializeDpc(&TimerDpc, Tick, NULL); KeInitializeTimer(&Timer);
	// the PMU keeps the value over a restart; do not start with a dark screen
	if (HalPmuCommand(0xd9, FALSE, 1, (const UCHAR *)"", 1, r) == 1 && r[0] && r[0] <= 96) Level = r[0]; else Backlight(Level);
	HalPmuCommand(0x20, TRUE, 4, Poll, 0, r);	// autopoll keyboard and mouse
	v = HalGetInterruptVector(Internal, 0, PB_INT_PMU, PB_INT_PMU, &Irql, &Aff);
	s = IoConnectInterrupt(&Interrupt, Isr, NULL, NULL, v, Irql, Irql, Latched, FALSE, Aff, FALSE);
	if (!NT_SUCCESS(s)) return s;
	Tick(NULL, NULL, NULL, NULL);
	HalSerialPrint("pbinput: ready\n");
	return STATUS_SUCCESS;
}
