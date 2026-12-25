// SCSI miniport for the two IDE channels of the PowerBook 1400 (Baboon), PIO, master and slave, and for CF cards in the PC Card slots:
// adapter 0 = internal channel, 1 = expansion bay, 2 and 3 = PC Card slots; SCSI target = drive number.
// A slot is a drive with removable media, except for the card the system started from. Installed under the name atapi.sys.
#include <miniport.h>
#include <scsi.h>
#include "../inc/pb.h"

void HalSerialPrint(const char *);
typedef struct {
	BOOLEAN Present, Atapi, PacketInt, ReadOnly;
	USHORT Id[256];
	ULONG Sectors, Cyls, Heads, Spt, Multi;
	UCHAR Sense, Asc;
	BOOLEAN Shared; ULONG First[3], Count[3];	// disk shared with Mac OS: the only areas NT may write to
} DRIVE;
typedef struct {
	ULONG Reg, Step;		// address of register 0, distance between registers
	ULONG Channel;
	PPB_CARD Card; ULONG Slot, Serial;	// PC Card slot: Serial of the card that was identified
	BOOLEAN Media, Changed, Fixed;
	DRIVE D[2], *d;		// d: drive of the active request
	UCHAR Unit;			// 0 or 0x10
	PSCSI_REQUEST_BLOCK Srb;
	UCHAR *Buf; ULONG Left;
	ULONG Sector;
	BOOLEAN Write, Packet, Sector0;
	ULONG Lba, Count, Tries;	// read in work, for a repetition
	ULONG Age, Done;	// timer calls since the last progress of the active request; requests done
} EXT, *PEXT;

#define R(e, n) (*(volatile UCHAR *)(((e)->Reg + (n) * (e)->Step) ^ 7))
#define DATA(e) (*(volatile USHORT *)((e)->Reg ^ 6))
enum { ERR = 1, FEAT = 1, CNT, SEC, CLO, CHI, DEV, ST, CMD = 7, CTL = 14 };
enum { S_ERR = 1, S_DRQ = 8, S_DF = 0x20, S_RDY = 0x40, S_BSY = 0x80 };

// Diagnosis for irqstat, found by the mark: 2 longest time in us that DRQ stayed after the last word of a read, 3 reads where that took more than 1 us,
// 4 reads checked, 5 interrupts without data to fetch, 6 of them with BSY and DRQ together, 7 last such status
ULONG PbIdeDiag[8] = { 0x70624964, 0x65446961 };
static UCHAR WaitNotBusy(PEXT e, ULONG ms) {
	UCHAR s; ULONG i;
	for (i = 0; i < ms * 100; i++) {
		s = R(e, CTL); if (!(s & S_BSY)) return s;
		if (e->Card && HalPbCardGone(e->Slot)) return 0xff;
		ScsiPortStallExecution(10);
	}
	return s;
}
static UCHAR WaitDrq(PEXT e) {
	UCHAR s; ULONG i;
	for (i = 0; i < 100000; i++) { s = R(e, CTL); if (!(s & S_BSY) && s & (S_DRQ | S_ERR | S_DF)) return s; if (e->Card && HalPbCardGone(e->Slot)) return 0xff; ScsiPortStallExecution(1); }
	return s & ~S_DRQ;	// DRQ counts only together with !BSY
}
// The first data byte sits in the upper half of the port word.
static void In(PEXT e, UCHAR *p, ULONG n) {
	volatile USHORT *d = &DATA(e);
	if (((ULONG)p & 3) == 0) for (; n >= 4; n -= 4, p += 4) {
		ULONG a = *d, b = *d;
		__asm__ __volatile__("stwbrx %0,0,%1" : : "r"(a << 16 | b), "r"(p) : "memory");
	}
	for (; n >= 2; n -= 2, p += 2) { USHORT v = *d; p[0] = v >> 8; p[1] = (UCHAR)v; }
	if (n) p[0] = *d >> 8;
}
static void Out(PEXT e, const UCHAR *p, ULONG n) {
	volatile USHORT *d = &DATA(e);
	if (((ULONG)p & 3) == 0) for (; n >= 4; n -= 4, p += 4) {
		ULONG v;
		__asm__ __volatile__("lwbrx %0,0,%1" : "=r"(v) : "r"(p) : "memory");
		*d = v >> 16; *d = (USHORT)v;
	}
	for (; n >= 2; n -= 2, p += 2) *d = p[0] << 8 | p[1];
	if (n) *d = p[0] << 8;
	EIEIO();
}
static BOOLEAN Identify(PEXT e, UCHAR Unit) {
	UCHAR s; ULONG i, a;
	e->Unit = Unit; e->d = &e->D[Unit >> 4];
	R(e, DEV) = 0xa0 | Unit; EIEIO(); ScsiPortStallExecution(5);
	s = R(e, CTL);
	if (s == 0xff || s == 0x7f) return FALSE;
	s = WaitNotBusy(e, 5000);
	if (s & S_BSY) return FALSE;
	e->d->Atapi = R(e, CLO) == 0x14 && R(e, CHI) == 0xeb;
	if (!e->d->Atapi && (R(e, SEC) != 1 || R(e, CLO) || R(e, CHI))) return FALSE;	// signature after the reset
	R(e, CMD) = e->d->Atapi ? 0xa1 : 0xec; EIEIO(); ScsiPortStallExecution(5);
	s = WaitDrq(e);
	if (!(s & S_DRQ) || s & (S_BSY | S_ERR)) { (void)R(e, ST); return FALSE; }
	for (i = 0; i < 256; i++) e->d->Id[i] = DATA(e);
	// numbers are little-endian words: byte 0 came in the upper half
#define W(n) ((USHORT)(e->d->Id[n] << 8 | e->d->Id[n] >> 8))
	(void)R(e, ST);
	if (e->d->Atapi) { e->d->PacketInt = (W(0) & 0x60) == 0x20; return TRUE; }
	e->d->Cyls = W(1); e->d->Heads = W(3); e->d->Spt = W(6);
	e->d->Sectors = W(49) & 0x200 ? W(60) | (ULONG)W(61) << 16 : 0;
	if (!e->d->Sectors) e->d->Sectors = e->d->Cyls * e->d->Heads * e->d->Spt;
	else e->d->Spt = 0;	// LBA
	e->d->Multi = 1;
	a = W(47) & 0xff;
	if (a > 1) {
		if (a > 16) a = 16;
		R(e, CNT) = (UCHAR)a; R(e, CMD) = 0xc6; EIEIO(); ScsiPortStallExecution(5);
		s = WaitNotBusy(e, 1000);
		if (!(s & (S_BSY | S_ERR))) e->d->Multi = a;
	}
	(void)R(e, ST);
	if (e->Card) e->d->Multi = 1;
	return TRUE;
}
// The ROM of the PowerBook crashes at start if sector 0 of a disk with an Apple partition map ends in 55 AA. A disk shared with Mac OS has
// an MBR without these two bytes, marked by the disk signature 0x14001400: they are added when NT reads the sector (see also arcdisk.c),
// and NT may only write to its own three partitions.
#define SHARED_SIGNATURE 0x14001400
// A Mac disk (Apple partition map, no MBR): NT must never write its signature there. Only after both drives are identified:
// writing the address registers destroys the ATAPI signature of the other drive.
static void MacCheck(PEXT e, UCHAR Unit) {
	UCHAR s; ULONG i, k; USHORT v = 0, First = 0; UCHAR m[512];
	e->d = &e->D[Unit >> 4];
	if (!e->d->Present || e->d->Atapi) return;
	R(e, DEV) = (e->d->Spt ? 0xa0 : 0xe0) | Unit; EIEIO(); ScsiPortStallExecution(5); WaitNotBusy(e, 1000);
	R(e, CNT) = 1; R(e, SEC) = e->d->Spt ? 1 : 0; R(e, CLO) = R(e, CHI) = 0; EIEIO();
	R(e, CMD) = 0x20; EIEIO(); ScsiPortStallExecution(5);
	s = WaitDrq(e);
	if (s & S_DRQ && !(s & S_ERR)) {
		for (i = 0; i < 256; i++) { v = DATA(e); if (!i) First = v; m[2 * i] = v >> 8; m[2 * i + 1] = (UCHAR)v; }
#define L(o) (m[o] | m[(o) + 1] << 8 | m[(o) + 2] << 16 | (ULONG)m[(o) + 3] << 24)
		e->d->Shared = First == 0x4552 && v == 0 && L(440) == SHARED_SIGNATURE && m[450] == 0x41 && m[498] == 0xee;
		for (k = 0; k < 3; k++) { e->d->First[k] = L(454 + 16 * k); e->d->Count[k] = L(458 + 16 * k); }
		e->d->ReadOnly = First == 0x4552 && v != 0x55aa && !e->d->Shared;	// "ER"
	}
	(void)R(e, ST);
}
static void Reset(PEXT e, UCHAR Control) {
	R(e, DEV) = 0xa0; EIEIO(); ScsiPortStallExecution(5);
	R(e, CTL) = 4 | Control; EIEIO(); ScsiPortStallExecution(20); R(e, CTL) = Control; EIEIO(); ScsiPortStallExecution(3000);
}
// Look for a new or a missing card.
static void CardCheck(PEXT e) {
	ULONG Serial = e->Card->Serial;
	if (e->Card->State != PB_CARD_READY || e->Card->Kind != PB_CARD_DISK || HalPbCardGone(e->Slot)) { e->Media = FALSE; return; }
	if (e->Serial == Serial) return;
	e->Serial = Serial; e->Reg = (ULONG)e->Card->Io;
	Reset(e, 2); WaitNotBusy(e, 2000);
	e->Media = Identify(e, 0); e->Changed = TRUE;
	e->Unit = 0; e->d = &e->D[0]; e->D[0].Present = TRUE;
	if (e->Media) { (void)R(e, ST); R(e, CTL) = 0; EIEIO(); HalPbCardInterrupt(e->Slot, TRUE); }
	else HalSerialPrint("pbide: card does not answer\n");
}

static ULONG FindAdapter(PVOID Ext, PVOID Context, PVOID Bus, PCHAR Args, PPORT_CONFIGURATION_INFORMATION c, PBOOLEAN Again) {
	PEXT e = Ext; ULONG n;
next:	// the port driver would stop looking at the first adapter that is not found
	n = (*(PULONG)Context)++;
	if (n > 3) { *Again = FALSE; return SP_RETURN_NOT_FOUND; }
	*Again = n < 3;
	e->Channel = n;
	if (n > 1) {
		e->D[1].Present = FALSE;
		e->Slot = n - 2; e->Card = HalPbCard(e->Slot); e->Step = 1;
		if (!e->Card) goto next;
		e->Serial = ~0u; e->D[0].Present = TRUE; e->d = &e->D[0];
		CardCheck(e);
		if (e->Media) {
			e->Fixed = HalPbBootDisk() == n << 1;
			HalSerialPrint(e->Fixed ? "pbide: started from the CF card\n" : "pbide: CF card\n");
			if (e->Fixed) e->Changed = FALSE;
		}
		c->BusInterruptLevel = c->BusInterruptVector = PB_INT_CARD0 + e->Slot;
		goto found;
	}
	e->Reg = PB_IO + 0x1a000 + n * 0x80; e->Step = 4;
	if (n && !HalPbProbe(0x1a000 + n * 0x80 + DEV * 4)) { HalSerialPrint("pbide: no answer from the expansion bay\n"); goto next; }
	Reset(e, 2);
	WaitNotBusy(e, 5000);
	e->D[0].Present = Identify(e, 0);
	e->D[1].Present = Identify(e, 0x10);
	if (!e->D[0].Present && !e->D[1].Present) goto next;
	MacCheck(e, 0); MacCheck(e, 0x10);
	HalSerialPrint(n ? "pbide: channel 1 " : "pbide: channel 0 "); 
	for (n = 0; n < 2; n++)
		HalSerialPrint(!e->D[n].Present ? "- " : e->D[n].Atapi ? "ATAPI " : e->D[n].Shared ? "ATA (shared with Mac OS) " : e->D[n].ReadOnly ? "ATA (Mac disk, read-only) " : "ATA ");
	HalSerialPrint("\n");
	c->BusInterruptLevel = c->BusInterruptVector = e->Channel ? PB_INT_IDE1 : PB_INT_IDE0;
found:
	c->InterruptMode = LevelSensitive;
	c->MaximumTransferLength = 0x10000;
	c->NumberOfPhysicalBreaks = 17;
	c->AlignmentMask = 1;
	c->NumberOfBuses = 1; c->InitiatorBusId[0] = 7; c->MaximumNumberOfTargets = 2;
	c->ScatterGather = FALSE; c->Master = FALSE; c->BufferAccessScsiPortControlled = FALSE;
	c->CachesData = FALSE; c->AdapterScansDown = FALSE;
	return SP_RETURN_FOUND;
}
static void Poll(PVOID Ext);
static BOOLEAN Initialize(PVOID Ext) {
	PEXT e = Ext;
	ScsiPortNotification(RequestTimerCall, e, Poll, 250000);
	if (e->Card) return TRUE;
	// The internal hard disk stops after five minutes without access and starts again by itself.
	if (!e->Channel && e->D[0].Present && !e->D[0].Atapi) {
		R(e, DEV) = 0xa0; EIEIO(); ScsiPortStallExecution(1);
		R(e, CNT) = 60; R(e, CMD) = 0xe3; EIEIO(); ScsiPortStallExecution(5);
		WaitNotBusy(e, 1000);
	}
	(void)R(e, ST);
	R(e, CTL) = 0; EIEIO();
	return TRUE;
}

static void Done(PEXT e, UCHAR Status) {
	PSCSI_REQUEST_BLOCK s = e->Srb;
	e->Srb = NULL; e->Age = 0;
	if (!e->Channel) PbDisk[0] = ++e->Done;
	s->SrbStatus = Status;
	s->ScsiStatus = Status == SRB_STATUS_ERROR ? SCSISTAT_CHECK_CONDITION : SCSISTAT_GOOD;
	ScsiPortNotification(RequestComplete, e, s);
	ScsiPortNotification(NextRequest, e, NULL);
}
static void Fail(PEXT e, UCHAR Key, UCHAR Asc) { e->d->Sense = Key; e->d->Asc = Asc; Done(e, SRB_STATUS_ERROR); }

static BOOLEAN DiskCommand(PEXT e, ULONG Lba, ULONG Count, UCHAR Command) {	// FALSE: the drive stays busy and would ignore the command
	if (WaitNotBusy(e, 1000) & S_BSY) return FALSE;
	R(e, DEV) = 0xe0 | e->Unit; EIEIO(); ScsiPortStallExecution(1); if (WaitNotBusy(e, 1000) & S_BSY) return FALSE;
	if (e->d->Spt) {
		ULONG t = Lba / e->d->Spt, h = t % e->d->Heads, c = t / e->d->Heads;
		R(e, DEV) = 0xa0 | e->Unit | h; R(e, SEC) = Lba % e->d->Spt + 1; R(e, CLO) = c; R(e, CHI) = c >> 8;
	} else { R(e, DEV) = 0xe0 | e->Unit | (Lba >> 24 & 15); R(e, SEC) = Lba; R(e, CLO) = Lba >> 8; R(e, CHI) = Lba >> 16; }
	e->Sector = Lba;
	R(e, CNT) = (UCHAR)Count; EIEIO();
	R(e, CMD) = Command; EIEIO();
	return TRUE;
}
static ULONG Chunk(PEXT e) { ULONG n = e->d->Multi * 512; return e->Left < n ? e->Left : n; }

static void Copy(PSCSI_REQUEST_BLOCK s, const void *p, ULONG n) {
	ULONG i;
	for (i = 0; i < s->DataTransferLength; i++) ((UCHAR *)s->DataBuffer)[i] = i < n ? ((const UCHAR *)p)[i] : 0;
	if (s->DataTransferLength > n) s->DataTransferLength = n;
}
static void Disk(PEXT e, PSCSI_REQUEST_BLOCK s) {
	UCHAR *c = s->Cdb, b[36]; ULONG i, lba, n;
	for (i = 0; i < sizeof b; i++) b[i] = 0;
	if (e->Card && c[0] != SCSIOP_INQUIRY && c[0] != SCSIOP_REQUEST_SENSE) {
		if (!e->Media) { Fail(e, 2, 0x3a); return; }
		if (e->Changed) { e->Changed = FALSE; Fail(e, 6, 0x28); return; }
	}
	switch (c[0]) {
	case SCSIOP_INQUIRY:
		b[0] = 0; b[1] = e->Card && !e->Fixed ? 0x80 : 0; b[2] = 2; b[3] = 2; b[4] = 31;
		for (i = 8; i < 36; i++) b[i] = ' ';
		if (e->Card && !e->Fixed) {
			static const char Name[] = "PC Card slot 1";
			for (i = 0; i < sizeof Name - 1; i++) b[8 + i] = Name[i];
			b[21] += (UCHAR)e->Slot; Copy(s, b, 36); Done(e, SRB_STATUS_SUCCESS); return;
		}
		for (i = 0; i < 24; i++) b[8 + i] = i & 1 ? (UCHAR)e->d->Id[27 + i / 2] : e->d->Id[27 + i / 2] >> 8;
		for (i = 0; i < 4; i++) b[32 + i] = i & 1 ? (UCHAR)e->d->Id[23 + i / 2] : e->d->Id[23 + i / 2] >> 8;
		Copy(s, b, 36); Done(e, SRB_STATUS_SUCCESS); return;
	case SCSIOP_READ_CAPACITY:
		n = e->d->Sectors - 1;
		b[0] = n >> 24; b[1] = n >> 16; b[2] = n >> 8; b[3] = n; b[6] = 2;
		Copy(s, b, 8); Done(e, SRB_STATUS_SUCCESS); return;
	case SCSIOP_REQUEST_SENSE:
		b[0] = 0x70; b[2] = e->d->Sense; b[7] = 10; b[12] = e->d->Asc;
		Copy(s, b, 18); e->d->Sense = e->d->Asc = 0; Done(e, SRB_STATUS_SUCCESS); return;
	case SCSIOP_MODE_SENSE:
		b[0] = 3; b[2] = e->d->ReadOnly ? 0x80 : 0; Copy(s, b, 4); Done(e, SRB_STATUS_SUCCESS); return;
	case SCSIOP_START_STOP_UNIT:
		if (e->Card || e->Channel || c[4] & 1) { Done(e, SRB_STATUS_SUCCESS); return; }
		WaitNotBusy(e, 1000);	// stop the disk; the interrupt completes the request
		R(e, DEV) = 0xa0 | e->Unit; EIEIO(); ScsiPortStallExecution(1); WaitNotBusy(e, 1000);
		e->Packet = FALSE; e->Write = TRUE; e->Left = 0;
		R(e, CMD) = 0xe0; EIEIO(); return;
	case SCSIOP_TEST_UNIT_READY: case SCSIOP_VERIFY: case SCSIOP_MEDIUM_REMOVAL: case SCSIOP_MODE_SELECT:
		Done(e, SRB_STATUS_SUCCESS); return;
	case SCSIOP_READ6: case SCSIOP_WRITE6:
		lba = (c[1] & 31) << 16 | c[2] << 8 | c[3]; n = c[4] ? c[4] : 256; break;
	case SCSIOP_READ: case SCSIOP_WRITE:
		lba = (ULONG)c[2] << 24 | c[3] << 16 | c[4] << 8 | c[5]; n = c[7] << 8 | c[8]; break;
	default: Fail(e, 5, 0x20); return;
	}
	if (lba + n > e->d->Sectors || n > 256) { Fail(e, 5, 0x21); return; }
	if (!n) { Done(e, SRB_STATUS_SUCCESS); return; }
	e->Buf = s->DataBuffer; e->Left = n * 512; e->Packet = FALSE;
	e->Write = c[0] == SCSIOP_WRITE || c[0] == SCSIOP_WRITE6;
	if (e->Write && e->d->ReadOnly) { Fail(e, 7, 0x27); return; }
	if (e->Write && e->d->Shared) {
		for (i = 0; i < 3; i++) if (lba >= e->d->First[i] && lba - e->d->First[i] < e->d->Count[i] && n <= e->d->Count[i] - (lba - e->d->First[i])) break;
		if (i == 3) { HalSerialPrint("pbide: write outside the NT partitions refused\n"); Fail(e, 7, 0x27); return; }
	}
	e->Sector0 = !e->Write && e->d->Shared && !lba;
	e->Lba = lba; e->Count = n; e->Tries = 0;
	HalPbDiskNote(lba, n, e->Buf, e->Write);
	if (!DiskCommand(e, lba, n, e->d->Multi > 1 ? (e->Write ? 0xc5 : 0xc4) : e->Write ? 0x30 : 0x20)) { Fail(e, 4, 0x44); return; }
	if (e->Write) {
		UCHAR st; ScsiPortStallExecution(1); WaitNotBusy(e, 8000);	// the disk may have to spin up
		st = WaitDrq(e);
		if (!(st & S_DRQ) || st & S_ERR) { (void)R(e, ST); Fail(e, 4, 0x44); return; }
		n = Chunk(e); Out(e, e->Buf, n); e->Buf += n; e->Left -= n;
	}
}
static void SendPacket(PEXT e) {
	ULONG i; UCHAR *c = e->Srb->Cdb;
	for (i = 0; i < 12; i += 2) DATA(e) = c[i] << 8 | c[i + 1];
	EIEIO();
}
static void Cdrom(PEXT e, PSCSI_REQUEST_BLOCK s) {
	ULONG i, n = s->DataTransferLength; UCHAR st;
	for (i = s->CdbLength; i < 12; i++) s->Cdb[i] = 0;
	if (s->Cdb[0] == SCSIOP_MODE_SENSE) {	// 6 -> 10 bytes is not worth it: only audio CDs ask
		Fail(e, 5, 0x20); return;
	}
	if (s->Cdb[0] == SCSIOP_REQUEST_SENSE && e->d->Sense) {	// the refusal was ours, so the drive has no sense data
		UCHAR b[18];
		for (i = 0; i < 18; i++) b[i] = 0;
		b[0] = 0x70; b[2] = e->d->Sense; b[7] = 10; b[12] = e->d->Asc;
		e->d->Sense = e->d->Asc = 0;
		Copy(s, b, 18); Done(e, SRB_STATUS_SUCCESS); return;
	}
	e->d->Sense = 0;
	e->Buf = s->DataBuffer; e->Left = n; e->Packet = TRUE; e->Write = (s->SrbFlags & SRB_FLAGS_DATA_OUT) != 0;
	WaitNotBusy(e, 3000);
	R(e, DEV) = 0xa0 | e->Unit; EIEIO(); ScsiPortStallExecution(1);
	st = WaitNotBusy(e, 3000);
	if (st & S_BSY) { Done(e, SRB_STATUS_BUSY); return; }
	if (n > 0xf800) n = 0xf800;
	R(e, FEAT) = 0; R(e, CLO) = n; R(e, CHI) = n >> 8; EIEIO();
	R(e, CMD) = 0xa0; EIEIO();
	if (!e->d->PacketInt) {
		ScsiPortStallExecution(2);
		st = WaitDrq(e);
		if (!(st & S_DRQ)) { (void)R(e, ST); Fail(e, 4, 0x44); return; }
		SendPacket(e);
	}
}
static BOOLEAN StartIo(PVOID Ext, PSCSI_REQUEST_BLOCK s) {
	PEXT e = Ext;
	if (s->Function != SRB_FUNCTION_EXECUTE_SCSI) {
		e->Srb = s;
		Done(e, s->Function == SRB_FUNCTION_FLUSH || s->Function == SRB_FUNCTION_SHUTDOWN || s->Function == SRB_FUNCTION_RESET_BUS ? SRB_STATUS_SUCCESS : SRB_STATUS_INVALID_REQUEST);
		return TRUE;
	}
	e->Srb = s;
	if (s->PathId || s->TargetId > 1 || s->Lun || !e->D[s->TargetId].Present) { Done(e, SRB_STATUS_SELECTION_TIMEOUT); return TRUE; }
	e->d = &e->D[s->TargetId]; e->Unit = s->TargetId << 4;
	if (e->Card) CardCheck(e);
	if (e->d->Atapi) Cdrom(e, s); else Disk(e, s);
	if (e->Card) ScsiPortStallExecution(1);	// the interrupt routine may ask at any time: let BSY appear
	return TRUE;
}
static BOOLEAN Serve(PEXT e);
static BOOLEAN Interrupt(PVOID Ext) {
	PEXT e = Ext; UCHAR s;
	if (e->Card) {	// asked at every interrupt, and by the timer: go by the state of the drive
		if (!e->Media) return FALSE;
		s = R(e, CTL);
		if (!e->Srb) { (void)R(e, ST); return FALSE; }
		if (s & S_BSY || !(s & (S_DRQ | S_ERR | S_DF) || (e->Write && !e->Left))) return FALSE;
	} else if (!(BABOON & (e->Channel ? 1 : 2))) return FALSE;
	return Serve(e);
}
// All words of a read are fetched: then the drive must not want to hand over anything any more. If it does, the port was read while the drive did not
// drive it, and the buffer holds rubbish (seen once on the real machine: a page full of 0x8000). Empties the drive and starts the read again.
// HalPbDisk[6]: how often, [7]: status before the last block, status after it, first word of the buffer.
static BOOLEAN Again(PEXT e, UCHAR Before) {
	UCHAR s; ULONG i; UCHAR *b = e->Srb->DataBuffer;
	// DRQ may stay visible for a moment after the last word (ATA: 400 ns): ask for up to 50 us before calling it rubbish
	for (i = 0; i < 50; i++) { ScsiPortStallExecution(1); s = R(e, CTL); if (!(s & (S_BSY | S_DRQ))) {
		PbIdeDiag[4]++; if (i) PbIdeDiag[3]++; if (i > PbIdeDiag[2]) PbIdeDiag[2] = i;
		return FALSE;
	} }
	if (!PbIdeDiag[4]) { PbIdeDiag[2] = 0xffff0000 | s; return FALSE; }	// not one read ended as expected so far: then the expectation is wrong, not the data
	if (s & S_BSY) s = WaitNotBusy(e, 1000);	// busy after the last word: only its end shows whether data is still waiting
	if (s & S_BSY) { Fail(e, 4, 0x44); return TRUE; }
	if (!(s & S_DRQ)) return FALSE;
	PbDisk[6]++; PbDisk[7] = Before << 24 | s << 16 | b[0] << 8 | b[1];
	for (i = 0; i < 0x10000 && (s & (S_DRQ | S_BSY)) == S_DRQ; i++) { (void)DATA(e); if (!(i & 255)) { ScsiPortStallExecution(1); s = R(e, CTL); if (s & S_BSY) s = WaitNotBusy(e, 20); } }
	(void)R(e, ST);
	if (++e->Tries > 3) { Fail(e, 4, 0x44); return TRUE; }
	e->Buf = b; e->Left = e->Count * 512;
	if (!DiskCommand(e, e->Lba, e->Count, e->d->Multi > 1 ? 0xc4 : 0x20)) Fail(e, 4, 0x44);
	return TRUE;
}
static BOOLEAN Serve(PEXT e) {
	UCHAR s, why; ULONG n, m, Age = e->Age;
	e->Age = 0;
	s = R(e, ST);	// acknowledges
	if (!e->Srb) return TRUE;
	if (s & S_BSY) { s = WaitNotBusy(e, 10); if (s & S_BSY) { e->Age = Age; return TRUE; } }
	if (!e->Packet) {
		if (s & (S_ERR | S_DF)) { UCHAR er = R(e, ERR); Fail(e, er & 0x40 ? 3 : er & 0x10 ? 5 : 4, er & 0x40 ? 0x11 : 0x44); return TRUE; }
		if (e->Write && !e->Left) { Done(e, SRB_STATUS_SUCCESS); return TRUE; }
		// Data only if two readings in a row show DRQ without BSY (the ROM asks twice, too). Otherwise the interrupt came too early or was none:
		// leave the request alone, the next interrupt or Poll goes on. Age counts on, so that a lost interrupt is still found.
		for (n = 0; n < 1000 && (s & (S_BSY | S_DRQ)) != S_DRQ && !(s & (S_ERR | S_DF)); n++) { ScsiPortStallExecution(1); s = R(e, CTL); }
		m = R(e, CTL);
		if ((s & (S_BSY | S_DRQ)) != S_DRQ || (m & (S_BSY | S_DRQ)) != S_DRQ) { PbIdeDiag[5]++; if ((s & (S_BSY | S_DRQ)) == (S_BSY | S_DRQ)) PbIdeDiag[6]++; PbIdeDiag[7] = s << 8 | m; e->Age = Age; return TRUE; }
		if (e->Write) {
			n = Chunk(e); Out(e, e->Buf, n); e->Buf += n; e->Left -= n;
		} else {
			n = Chunk(e);
#ifdef TEST_RUBBISH	// every 40th read: do not fetch the last block
			{ static ULONG c; if (n == e->Left && ++c % 40 == 0) { for (m = 0; m < n; m += 2) { e->Buf[m] = 0x80; e->Buf[m + 1] = 0; } } else In(e, e->Buf, n); }
#else
			In(e, e->Buf, n);
#endif
			e->Buf += n; e->Left -= n;
			if (!e->Left && !e->Card && Again(e, s)) return TRUE;
			if (!e->Left && e->Sector0) { UCHAR *b = e->Srb->DataBuffer; b[510] = 0x55; b[511] = 0xaa; }
			if (!e->Left) Done(e, SRB_STATUS_SUCCESS);
		}
		if (e->Card) ScsiPortStallExecution(1);
		return TRUE;
	}
	why = R(e, CNT) & 3;
	if (s & S_DRQ) {
		if (why == 1) { SendPacket(e); return TRUE; }
		n = R(e, CLO) | R(e, CHI) << 8; m = n < e->Left ? n : e->Left;
		if (why == 2) { In(e, e->Buf, m); for (n -= m; n > 1; n -= 2) (void)DATA(e); }
		else { Out(e, e->Buf, m); for (n -= m; n > 1; n -= 2) DATA(e) = 0; }
		e->Buf += m; e->Left -= m;
		return TRUE;
	}
	if (s & S_ERR) { Done(e, SRB_STATUS_ERROR); return TRUE; }	// scsiport fetches the sense data
	if (e->Left) { e->Srb->DataTransferLength -= e->Left; Done(e, SRB_STATUS_DATA_OVERRUN); }
	else Done(e, SRB_STATUS_SUCCESS);
	return TRUE;
}
// Four times a second: card changes, requests that a pulled card left behind, lost interrupts.
static void Poll(PVOID Ext) {
	PEXT e = Ext;
	if (!e->Card) {
		// The interrupt line only remembers edges and is shared: fetch what got lost. After 0.5 s by the request line of the drive, after 0.75 s
		// by its status, if a disk waits for us although its request is gone.
		if (e->Srb) {
			UCHAR s = R(e, CTL), b = BABOON;
			if (++e->Age > 4000) e->Age = 4000;
			if (!e->Channel) {
				PbDisk[1] = e->Age / 4; PbDisk[2] = e->Sector;
				PbDisk[3] = s << 24 | b << 16 | (e->Write ? 0x8000 : 0) | (e->Packet ? 0x4000 : 0) | e->Unit << 4 | e->d->Multi; PbDisk[4] = e->Left;
			}
			if (e->Age >= 2 && b & (e->Channel ? 1 : 2)
			 || e->Age >= 3 && !e->Packet && !(s & S_BSY) && (s & (S_DRQ | S_ERR | S_DF) || e->Write && !e->Left)) { if (!e->Channel) PbDisk[5]++; Serve(e); }
		} else if (!e->Channel) PbDisk[1] = 0;
		ScsiPortNotification(RequestTimerCall, e, Poll, 250000);
		return;
	}
	CardCheck(e);
	if (e->Srb && !e->Media) Fail(e, 2, 0x3a);
	else if (e->Srb) Interrupt(e);
	ScsiPortNotification(RequestTimerCall, e, Poll, 250000);
}
static BOOLEAN ResetBus(PVOID Ext, ULONG Path) {
	PEXT e = Ext; ULONG i;
	if (!e->Card || e->Media) { Reset(e, 0); WaitNotBusy(e, 2000); (void)R(e, ST); }
	for (i = 0; i < 2; i++) if (e->D[i].Present && !e->D[i].Atapi && e->D[i].Multi > 1) {
		R(e, DEV) = 0xa0 | i << 4; R(e, CNT) = e->D[i].Multi; R(e, CMD) = 0xc6; EIEIO(); ScsiPortStallExecution(5); WaitNotBusy(e, 1000); (void)R(e, ST);
	}
	if (e->Srb) { PSCSI_REQUEST_BLOCK s = e->Srb; e->Srb = NULL; s->SrbStatus = SRB_STATUS_BUS_RESET; ScsiPortNotification(RequestComplete, e, s); }
	ScsiPortNotification(NextRequest, e, NULL);
	return TRUE;
}
ULONG DriverEntry(PVOID Driver, PVOID Argument2) {
	HW_INITIALIZATION_DATA d; ULONG i, Context = 0;
	for (i = 0; i < sizeof d; i++) ((UCHAR *)&d)[i] = 0;
	d.HwInitializationDataSize = sizeof d;
	d.AdapterInterfaceType = VMEBus;	// the port driver only looks at buses in the ARC tree; the HAL treats VMEBus like Internal
	d.HwInitialize = Initialize; d.HwStartIo = StartIo; d.HwInterrupt = Interrupt; d.HwFindAdapter = (PVOID)FindAdapter; d.HwResetBus = ResetBus;
	d.DeviceExtensionSize = sizeof(EXT);
	d.MapBuffers = TRUE; d.NeedPhysicalAddresses = FALSE; d.AutoRequestSense = FALSE; d.TaggedQueuing = FALSE; d.MultipleRequestPerLu = FALSE;
	i = ScsiPortInitialize(Driver, Argument2, &d, &Context);
	return i;
}
