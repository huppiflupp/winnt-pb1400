// Sound for the EASC in Singer (PowerBook 1400): \Device\WaveOut0 and \Device\WaveIn0 for the stock mmdrv.dll, and \Device\Beep.
// Installed under the name beep.sys: Setup always creates that service, so no registry change is needed.
// The chip plays 8 bit unsigned stereo at 22050 Hz from two FIFOs of 1024 bytes; everything else is converted here.
#include <ntddk.h>
#include <ntddwave.h>
#include <ntddbeep.h>
#include "../inc/pb.h"

#define A(r) PB8(0x14000 + (r))
#define LEVEL 5
typedef struct { USHORT Tag, Channels; ULONG Rate, Bytes; USHORT Align, Bits; } FORMAT;
#pragma pack(2)
typedef struct { USHORT Mid, Pid; ULONG Version; WCHAR Name[32]; ULONG Formats; USHORT Channels, Reserved; ULONG Support; } CAPS;
#pragma pack()

static PDEVICE_OBJECT Dev, InDev, BeepDev;
static PKINTERRUPT Interrupt;
static KDPC Dpc;
static KSPIN_LOCK Lock;
static ULONG Vector, Lost;	// Lost: interrupts in a row that nobody claimed
static KIRQL VectorIrql;
static FORMAT Fmt = { 1, 2, 22050, 88200, 4, 16 };
static WAVE_DD_VOLUME Volume = { 0xffffffff, 0xffffffff };
static LONG Opened, InOpened;
// from here on: only inside the ISR or KeSynchronizeExecution
static LIST_ENTRY Queue, Done, InQueue;
static BOOLEAN Playing = TRUE, Running;
static ULONG Used, Frames, Phase, Quiet;	// Used: bytes used up in the first request
static ULONG BeepStep, BeepPhase, BeepLeft;	// square wave: phase step per output frame, remaining frames
static LONG L0, R0, L1, R1, EL, ER;	// previous and current source frame, quantisation error

static FORMAT InFmt = { 1, 2, 22050, 88200, 4, 16 };
static BOOLEAN Recording;
static ULONG InUsed, InFrames, InPhase;
static LONG IL, IR;	// previous recorded frame

static __inline__ LONG S16(const UCHAR *p) { return (SHORT)(p[0] | p[1] << 8); }
static BOOLEAN Frame(LONG *l, LONG *r) {	// next source frame
	PIRP Irp; const UCHAR *p; ULONG Len;
	for (;;) {
		if (IsListEmpty(&Queue)) return FALSE;
		Irp = CONTAINING_RECORD(Queue.Flink, IRP, Tail.Overlay.ListEntry);
		Len = IoGetCurrentIrpStackLocation(Irp)->Parameters.Write.Length;
		if (Used + Fmt.Align <= Len) break;
		RemoveHeadList(&Queue); InsertTailList(&Done, &Irp->Tail.Overlay.ListEntry); Used = 0;
		KeInsertQueueDpc(&Dpc, NULL, NULL);
	}
	p = (const UCHAR *)Irp->MdlAddress->MappedSystemVa + Used; Used += Fmt.Align; Frames++;
	if (Fmt.Bits == 16) { *l = S16(p); *r = Fmt.Channels == 2 ? S16(p + 2) : *l; }
	else { *l = (p[0] - 128) << 8; *r = Fmt.Channels == 2 ? (p[1] - 128) << 8 : *l; }
	return TRUE;
}
static __inline__ UCHAR Out(LONG v, LONG *e) {	// 16 -> 8 bit, the error goes into the next sample
	LONG q;
	v += *e; q = (v + 128) >> 8;
	if (q > 127) q = 127; if (q < -128) q = -128;
	*e = v - (q << 8);
	if (*e > 255 || *e < -255) *e = 0;
	return (UCHAR)(q + 128);
}
static void Fill(ULONG n) {
	ULONG Step = (Fmt.Rate << 8) / 22050 * 256 + ((Fmt.Rate << 8) % 22050 * 256) / 22050, k;
	LONG gl = Volume.Left >> 24, gr = Volume.Right >> 24, l, r, a, b;
	BOOLEAN Any = FALSE;
	gl += gl >> 7; gr += gr >> 7;
	while (n--) {
		Phase += Step; k = 0; l = r = 0;
		for (; Phase >= 0x10000; Phase -= 0x10000) {
			L0 = L1; R0 = R1;
			if (!Playing || !Frame(&a, &b)) { a = L1 - (L1 >> 4); b = R1 - (R1 >> 4); if (a > -32 && a < 32) a = 0; if (b > -32 && b < 32) b = 0; } else Any = TRUE;
			L1 = a; R1 = b; l += a; r += b; k++;
		}
		if (Step > 0x10000) { if (k == 2) { l >>= 1; r >>= 1; } else if (k > 2) { l /= (LONG)k; r /= (LONG)k; } }	// faster: average
		else { a = Phase >> 4; l = L0 + ((L1 - L0) * a >> 12); r = R0 + ((R1 - R0) * a >> 12); }	// slower: interpolate
		l = l * gl >> 8; r = r * gr >> 8;
		if (BeepLeft) {
			BeepPhase += BeepStep; a = BeepPhase & 0x80000000 ? -5000 : 5000; l += a; r += a; Any = TRUE;
			if (BeepLeft != 0xffffffff) BeepLeft--;
		}
		A(0) = Out(l, &EL); A(0x400) = Out(r, &ER);
	}
	EIEIO();
	Quiet = Any ? 0 : Quiet + 1;
}
static void Halt(void) {
	A(0xf09) = 1; A(0xf29) = 1; EIEIO(); A(0x801) = 0; EIEIO();
	Running = FALSE;
	HalDisableSystemInterrupt(Vector, VectorIrql);	// the idle chip may hold its line: nobody would serve it and everything would stand still
}
static void Start(void) {
	A(0xf09) = 1; A(0xf29) = 1; A(0x801) = 0; A(0x802) = 2; A(0x80f) = 0; A(0x80a) = 0; A(0x803) = 2;
	A(0xf06) = LEVEL; A(0xf07) = LEVEL; A(0xf26) = LEVEL; A(0xf27) = LEVEL; A(0x806) = LEVEL << 2 | LEVEL << 5; EIEIO();
	A(0xf04) = 0x7f; A(0xf24) = 0x7f; A(0xf05) = 0xff; A(0xf25) = 0xff; A(0xf08) = 0x80; A(0xf28) = 0x80;	// rate converter: 22050 Hz
	A(0x801) = 1; EIEIO();
	Phase = Quiet = 0; L0 = R0 = L1 = R1 = EL = ER = 0;
	Fill(1000); (void)A(0x804);
	Running = TRUE; Lost = 0;
	HalEnableSystemInterrupt(Vector, VectorIrql, LevelSensitive);
	A(0xf29) = 0; EIEIO();
}
// Recording. Sequence taken from the register accesses of Mac OS 7.6: 0xf48-0xf4b are the control words of the codec (big-endian):
// 0xf48 input (2) and gain (0x66: left and right), 0xf4a = register << 12 | value, 2 in register 0 is set while recording.
// The recorded samples are 16 bit signed in the windows 0x1000 (left) and 0x1800 (right), 512 at each "FIFO A half full".
// Playback has to keep running (silence), as under Mac OS.
static void InDone(void) {	// hands over the first request
	PLIST_ENTRY e = RemoveHeadList(&InQueue); PIRP Irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry);
	Irp->IoStatus.Information = InUsed; InUsed = 0;
	InsertTailList(&Done, &Irp->Tail.Overlay.ListEntry);
	KeInsertQueueDpc(&Dpc, NULL, NULL);
}
static void Put(LONG l, LONG r) {
	PIRP Irp; UCHAR *p;
	if (IsListEmpty(&InQueue)) return;	// nobody takes it: lost
	Irp = CONTAINING_RECORD(InQueue.Flink, IRP, Tail.Overlay.ListEntry);
	p = (UCHAR *)Irp->MdlAddress->MappedSystemVa + InUsed;
	if (InFmt.Channels == 1) l = (l + r) >> 1;
	if (InFmt.Bits == 16) { p[0] = l; p[1] = l >> 8; if (InFmt.Channels == 2) { p[2] = r; p[3] = r >> 8; } }
	else { p[0] = (l >> 8) + 128; if (InFmt.Channels == 2) p[1] = (r >> 8) + 128; }
	InUsed += InFmt.Align; InFrames++;
	if (InUsed + InFmt.Align > IoGetCurrentIrpStackLocation(Irp)->Parameters.Read.Length) InDone();
}
static void Drain(void) {
	ULONG Step = ((22050 << 12) / InFmt.Rate << 4) + ((22050 << 12) % InFmt.Rate << 4) / InFmt.Rate, n; LONG l, r, a;	// input frames per output frame, 16.16
	for (n = 512; n; n--) {
		l = (SHORT)PB16(0x15000); r = (SHORT)PB16(0x15800);
		for (; InPhase < 0x10000; InPhase += Step) { a = InPhase >> 4; Put(IL + ((l - IL) * a >> 12), IR + ((r - IR) * a >> 12)); }
		InPhase -= 0x10000; IL = l; IR = r;
	}
}
static BOOLEAN SetRecording(PVOID On) {
	if ((ULONG)On == Recording) return TRUE;
	if (On) {
		if (!Running) Start();
		A(0xf40) = A(0xf40) | 0x60; EIEIO();	// Mac OS has both bits set as soon as sound is in use
		A(0xf4a) = 0; A(0xf4b) = 0x0a; EIEIO();
		A(0xf48) = 2; A(0xf49) = 0x66; EIEIO();
		InPhase = 0; IL = IR = 0; Recording = TRUE;
		A(0x80a) = 1; EIEIO(); A(0xf09) = 0; EIEIO();
	} else {
		A(0xf09) = 1; A(0x80a) = 0; EIEIO();
		A(0xf4a) = 0; A(0xf4b) = 8; EIEIO();
		Recording = FALSE; Quiet = 0;
	}
	return TRUE;
}
static BOOLEAN InStop(PVOID x) {	// the buffer in work goes back with what it has, the others wait
	SetRecording(0);
	if (InUsed && !IsListEmpty(&InQueue)) InDone();
	return TRUE;
}
static BOOLEAN InFlush(PVOID x) {
	SetRecording(0);
	while (!IsListEmpty(&InQueue)) InDone();
	InUsed = InFrames = 0;
	return TRUE;
}
static BOOLEAN InAdd(PVOID Irp) { InsertTailList(&InQueue, &((PIRP)Irp)->Tail.Overlay.ListEntry); return TRUE; }
static BOOLEAN SetInFormat(PVOID f) { InFmt = *(FORMAT *)f; return TRUE; }

static BOOLEAN Isr(PKINTERRUPT I, PVOID C) {	// FIFO B is half empty, or FIFO A half full with recorded sound
	UCHAR st; BOOLEAN Mine = FALSE;
	if (!Running) { HalDisableSystemInterrupt(Vector, VectorIrql); return FALSE; }
	st = A(0x804);
	if (Recording && st & 1) {
		A(0xf09) = 1; EIEIO(); Drain(); A(0xf09) = 0; EIEIO();
		Mine = TRUE;
	}
	if (!(st & 4)) {
		if (Mine) Lost = 0; else if (++Lost > 2000) Halt();	// a storm: better silent than frozen
		return Mine;
	}
	Lost = 0;
	A(0xf29) = 1; EIEIO();
	if (Quiet >= 4 && !Recording) { Halt(); return TRUE; }
	Fill(512); (void)A(0x804);
	A(0xf29) = 0; EIEIO();
	return TRUE;
}

// synchronised with the ISR
static BOOLEAN Add(PVOID Irp) {
	InsertTailList(&Queue, &((PIRP)Irp)->Tail.Overlay.ListEntry);
	if (Playing && !Running) Start();
	return TRUE;
}
static BOOLEAN Remove(PVOID Irp) {
	PLIST_ENTRY e = &((PIRP)Irp)->Tail.Overlay.ListEntry;
	if (Queue.Flink == e) Used = 0;
	if (InQueue.Flink == e) InUsed = 0;
	RemoveEntryList(e);
	return TRUE;
}
static BOOLEAN Take(PVOID Out) {
	*(PLIST_ENTRY *)Out = IsListEmpty(&Done) ? NULL : RemoveHeadList(&Done);
	return TRUE;
}
static BOOLEAN Flush(PVOID x) {
	while (!IsListEmpty(&Queue)) { PLIST_ENTRY e = RemoveHeadList(&Queue); InsertTailList(&Done, e); }
	Used = Frames = 0; Playing = TRUE;
	KeInsertQueueDpc(&Dpc, NULL, NULL);
	return TRUE;
}
static BOOLEAN SetPlaying(PVOID On) {
	Playing = (ULONG)On != 0;
	if (Playing && !Running && !IsListEmpty(&Queue)) Start();
	return TRUE;
}
static BOOLEAN SetBeep(PVOID x) {
	PBEEP_SET_PARAMETERS b = x;
	BeepLeft = 0;
	if (!b->Frequency || b->Frequency > 11000 || !b->Duration) return TRUE;
	BeepStep = b->Frequency * 194783;	// 2^32 / 22050
	BeepLeft = b->Duration == 0xffffffff ? b->Duration : b->Duration > 190000 ? 0xfffffffe : b->Duration * 22050 / 1000;
	if (!Running) Start();
	return TRUE;
}
static BOOLEAN SetFormat(PVOID f) { Fmt = *(FORMAT *)f; return TRUE; }
#define SYNC(f, x) KeSynchronizeExecution(Interrupt, f, (PVOID)(x))

static void Complete(PDEVICE_OBJECT D, PIRP Irp, NTSTATUS s, ULONG n) {
	Irp->IoStatus.Status = s; Irp->IoStatus.Information = n;
	IoCompleteRequest(Irp, n ? IO_SOUND_INCREMENT : IO_NO_INCREMENT);
}
static void DoneDpc(PKDPC K, PVOID C, PVOID X, PVOID Y) {
	PLIST_ENTRY e; PIRP Irp; KIRQL q;
	for (;;) {
		IoAcquireCancelSpinLock(&q);
		SYNC(Take, &e);
		if (e) { Irp = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry); IoSetCancelRoutine(Irp, NULL); }
		IoReleaseCancelSpinLock(q);
		if (!e) return;
		{ PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
		  Complete(s->DeviceObject, Irp, STATUS_SUCCESS, s->MajorFunction == IRP_MJ_READ ? Irp->IoStatus.Information : s->Parameters.Write.Length); }
	}
}
static void Cancel(PDEVICE_OBJECT D, PIRP Irp) {
	SYNC(Remove, Irp);
	IoReleaseCancelSpinLock(Irp->CancelIrql);
	Complete(D, Irp, STATUS_CANCELLED, 0);
}
static NTSTATUS Write(PDEVICE_OBJECT D, PIRP Irp) {	// and Read: the lengths are at the same place
	PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp); KIRQL q;
	if (D != (s->MajorFunction == IRP_MJ_READ ? InDev : Dev)) { Complete(D, Irp, STATUS_INVALID_DEVICE_REQUEST, 0); return STATUS_INVALID_DEVICE_REQUEST; }
	if (!s->FileObject->FsContext) { Complete(D, Irp, STATUS_ACCESS_DENIED, 0); return STATUS_ACCESS_DENIED; }
	if (s->Parameters.Write.Length < (D == InDev ? InFmt.Align : 1) || !Irp->MdlAddress) { Complete(D, Irp, STATUS_SUCCESS, 0); return STATUS_SUCCESS; }
	if (!MmGetSystemAddressForMdl(Irp->MdlAddress)) { Complete(D, Irp, STATUS_INSUFFICIENT_RESOURCES, 0); return STATUS_INSUFFICIENT_RESOURCES; }
	IoAcquireCancelSpinLock(&q);
	if (Irp->Cancel) { IoReleaseCancelSpinLock(q); Complete(D, Irp, STATUS_CANCELLED, 0); return STATUS_CANCELLED; }
	IoMarkIrpPending(Irp); IoSetCancelRoutine(Irp, Cancel);
	if (D == InDev) SYNC(InAdd, Irp); else SYNC(Add, Irp);
	IoReleaseCancelSpinLock(q);
	return STATUS_PENDING;
}
static NTSTATUS Create(PDEVICE_OBJECT D, PIRP Irp) {	// anybody may ask for the capabilities, one can play
	PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp); NTSTATUS st = STATUS_SUCCESS;
	s->FileObject->FsContext = NULL;
	if (D != BeepDev && s->Parameters.Create.SecurityContext->DesiredAccess & FILE_WRITE_DATA) {
		if (InterlockedExchange(D == InDev ? &InOpened : &Opened, 1)) st = STATUS_DEVICE_BUSY;
		else { s->FileObject->FsContext = (PVOID)1; if (D == InDev) SYNC(InFlush, 0); else SYNC(Flush, 0); }
	}
	Complete(D, Irp, st, 0);
	return st;
}
static NTSTATUS Cleanup(PDEVICE_OBJECT D, PIRP Irp) {
	PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
	if (s->FileObject->FsContext) { if (D == InDev) SYNC(InFlush, 0); else SYNC(Flush, 0); s->FileObject->FsContext = NULL; InterlockedExchange(D == InDev ? &InOpened : &Opened, 0); }
	Complete(D, Irp, STATUS_SUCCESS, 0);
	return STATUS_SUCCESS;
}
static NTSTATUS Close(PDEVICE_OBJECT D, PIRP Irp) { Complete(D, Irp, STATUS_SUCCESS, 0); return STATUS_SUCCESS; }

static NTSTATUS Ioctl(PDEVICE_OBJECT D, PIRP Irp) {
	PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(Irp);
	ULONG in = s->Parameters.DeviceIoControl.InputBufferLength, out = s->Parameters.DeviceIoControl.OutputBufferLength, n = 0;
	PVOID b = Irp->AssociatedIrp.SystemBuffer; NTSTATUS st = STATUS_SUCCESS;
#define IN(x) if (in < (x)) { st = STATUS_BUFFER_TOO_SMALL; break; }
#define OUT(x) if (out < (x)) { st = STATUS_BUFFER_TOO_SMALL; break; } n = (x);
	if (D == BeepDev) {
		if (s->Parameters.DeviceIoControl.IoControlCode != IOCTL_BEEP_SET || in < sizeof(BEEP_SET_PARAMETERS)) st = STATUS_INVALID_PARAMETER;
		else SYNC(SetBeep, b);
	} else switch (s->Parameters.DeviceIoControl.IoControlCode) {
	case IOCTL_WAVE_QUERY_FORMAT: case IOCTL_WAVE_SET_FORMAT: { FORMAT *f = b;
		IN(sizeof *f)
		if (f->Tag != 1 || f->Channels < 1 || f->Channels > 2 || (f->Bits != 8 && f->Bits != 16) || f->Rate < 4000 || f->Rate > 48000
			|| f->Align != f->Channels * f->Bits / 8) { st = STATUS_NOT_SUPPORTED; break; }
		if (s->Parameters.DeviceIoControl.IoControlCode == IOCTL_WAVE_SET_FORMAT) { if (D == InDev) SYNC(SetInFormat, f); else SYNC(SetFormat, f); }
		break; }
	case IOCTL_WAVE_GET_CAPABILITIES: { CAPS c; static const WCHAR Name[] = L"PowerBook 1400 Sound"; ULONG i;
		RtlZeroMemory(&c, sizeof c);
		c.Mid = 1; c.Pid = 1; c.Version = 0x400; c.Formats = 0xfff; c.Channels = 2; if (D == Dev) c.Support = 4 | 8;	// volume, left and right
		for (i = 0; i < sizeof Name / 2; i++) c.Name[i] = Name[i];
		n = D == InDev ? sizeof c - 4 : sizeof c;	// WAVEINCAPSW has no dwSupport
		if (n > out) n = out;
		RtlCopyMemory(b, &c, n);
		break; }
	case IOCTL_WAVE_SET_STATE: IN(4)
		if (D == InDev) switch (*(ULONG *)b) {
		case WAVE_DD_STOP: SYNC(InStop, 0); break;
		case WAVE_DD_RECORD: SYNC(SetRecording, 1); break;
		case WAVE_DD_RESET: SYNC(InFlush, 0); break;
		default: st = STATUS_INVALID_PARAMETER;
		} else switch (*(ULONG *)b) {
		case WAVE_DD_STOP: SYNC(SetPlaying, 0); break;
		case WAVE_DD_PLAY: SYNC(SetPlaying, 1); break;
		case WAVE_DD_RESET: SYNC(Flush, 0); break;
		default: st = STATUS_INVALID_PARAMETER;
		}
		break;
	case IOCTL_WAVE_GET_STATE: OUT(4) *(ULONG *)b = D == InDev ? (Recording ? WAVE_DD_RECORDING : WAVE_DD_STOPPED) : !Playing ? WAVE_DD_STOPPED : IsListEmpty(&Queue) ? WAVE_DD_IDLE : WAVE_DD_PLAYING; break;
	case IOCTL_WAVE_GET_POSITION: { PWAVE_DD_POSITION p = b; OUT(sizeof *p) p->SampleCount = D == InDev ? InFrames : Frames; p->ByteCount = p->SampleCount * (D == InDev ? InFmt.Align : Fmt.Align); break; }
	case IOCTL_WAVE_SET_VOLUME: IN(sizeof Volume) Volume = *(PWAVE_DD_VOLUME)b; break;
	case IOCTL_WAVE_GET_VOLUME: OUT(sizeof Volume) *(PWAVE_DD_VOLUME)b = Volume; break;
	case IOCTL_WAVE_BREAK_LOOP: case IOCTL_WAVE_SET_LOW_PRIORITY: break;
	default: st = STATUS_NOT_SUPPORTED;
	}
	Complete(D, Irp, st, NT_SUCCESS(st) ? n : 0);
	return st;
}
NTSTATUS DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING Path) {
	UNICODE_STRING u, d; KIRQL Irql; KAFFINITY Aff; ULONG v; NTSTATUS s;
	InitializeListHead(&Queue); InitializeListHead(&Done); InitializeListHead(&InQueue);
	KeInitializeDpc(&Dpc, DoneDpc, NULL); KeInitializeSpinLock(&Lock);
	RtlInitUnicodeString(&u, L"\\Device\\WaveOut0");
	s = IoCreateDevice(Driver, 0, &u, FILE_DEVICE_WAVE_OUT, 0, FALSE, &Dev);
	if (!NT_SUCCESS(s)) return s;
	Dev->Flags |= DO_DIRECT_IO;
	RtlInitUnicodeString(&d, L"\\Device\\WaveIn0");
	s = IoCreateDevice(Driver, 0, &d, FILE_DEVICE_WAVE_IN, 0, FALSE, &InDev);
	if (!NT_SUCCESS(s)) { IoDeleteDevice(Dev); return s; }
	InDev->Flags |= DO_DIRECT_IO;
	Driver->MajorFunction[IRP_MJ_CREATE] = Create; Driver->MajorFunction[IRP_MJ_CLOSE] = Close; Driver->MajorFunction[IRP_MJ_CLEANUP] = Cleanup;
	Driver->MajorFunction[IRP_MJ_WRITE] = Driver->MajorFunction[IRP_MJ_READ] = Write; Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = Ioctl;
	RtlInitUnicodeString(&d, DD_BEEP_DEVICE_NAME_U);
	s = IoCreateDevice(Driver, 0, &d, FILE_DEVICE_BEEP, 0, FALSE, &BeepDev);
	if (!NT_SUCCESS(s)) { IoDeleteDevice(InDev); IoDeleteDevice(Dev); return s; }
	BeepDev->Flags |= DO_BUFFERED_IO;
	v = HalGetInterruptVector(Internal, 0, PB_INT_ASC, PB_INT_ASC, &Irql, &Aff);
	Vector = v; VectorIrql = Irql;
	Halt();
	s = IoConnectInterrupt(&Interrupt, Isr, NULL, &Lock, v, Irql, Irql, LevelSensitive, FALSE, Aff, FALSE);
	if (!NT_SUCCESS(s)) { IoDeleteDevice(BeepDev); IoDeleteDevice(InDev); IoDeleteDevice(Dev); return s; }
	if (!Running) HalDisableSystemInterrupt(Vector, VectorIrql);	// IoConnectInterrupt has switched it on
	RtlInitUnicodeString(&d, L"\\DosDevices\\WaveOut0");
	IoCreateSymbolicLink(&d, &u);
	RtlInitUnicodeString(&u, L"\\Device\\WaveIn0"); RtlInitUnicodeString(&d, L"\\DosDevices\\WaveIn0");
	IoCreateSymbolicLink(&d, &u);
	HalSerialPrint("pbsnd: ready\n");
	return STATUS_SUCCESS;
}
