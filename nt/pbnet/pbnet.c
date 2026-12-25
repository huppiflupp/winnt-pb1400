// NDIS 3 miniport for Ethernet PC Cards in the PowerBook 1400: NE2000 compatible cards and the 3Com 3C574-TX.
// The card may be in either slot, may be missing at boot and may be exchanged while NT runs: the protocols keep the address of
// the first card, and every later card gets it as its station address.
// Installed under the name ne2000.sys, so the stock OEMNADN2.INF sets it up; its port and IRQ settings are ignored.
// 3C574 register knowledge from the BSD driver elink3 (NetBSD).
#define NDIS_MINIPORT_DRIVER
#include <ndis.h>
#include "../inc/pb.h"

#define REG(r)	(*(volatile UCHAR *)((ULONG)(Io + (r)) ^ 7))
#define REG16(r) (*(volatile USHORT *)((ULONG)(Io + (r)) ^ 6))	// first byte on the wire = upper half
#define SWAP(v)	((USHORT)((v) >> 8 | (v) << 8))
enum { TX0 = 0x40, TX1 = 0x46, RX0 = 0x4c, RX1 = 0x80, MAXPKT = 1514 };
enum { I_RX = 1, I_TX = 2, I_RXE = 4, I_TXE = 8, I_OVW = 0x10, I_ALL = 0x1f };
#define DEVICE_IRQL 12
#define TICK 250	// ms

static NDIS_HANDLE Wrapper, Adapter;
static NDIS_MINIPORT_INTERRUPT Interrupt;
static NDIS_MINIPORT_TIMER Timer;
static ULONG Slot, Serial;
static PUCHAR Io;
static volatile BOOLEAN Ready, Armed;	// Armed: the chip may interrupt
static BOOLEAN El, Fast, HaveMac;	// El: 3C574
static UCHAR Mac[6] = { 0x02, 0x50, 0x42, 0x14, 0x00, 0x01 }, NextPage, Rcr;	// placeholder until the first card
static ULONG TxLen[2], TxNext, TxCount;	// NE2000: two transmit buffers on the card; TxNext is being sent
static BOOLEAN Starved, Overflow;
static ULONG Filter, Lookahead = 1500, TxOk, RxOk, TxErr, RxErr, RxLost, Resets, Hang, LastTxOk, Ticks;
static ULONG RxLen;
static UCHAR RxStore[1540] __attribute__((aligned(8))), TxBuf[1536] __attribute__((aligned(8)));

#define RxBuf (RxStore + 2)	// keeps the IP header aligned

static void W(int r, UCHAR v) { REG(r) = v; EIEIO(); }
static UCHAR L(int r) { UCHAR v = REG(r); EIEIO(); return v; }
static void Wait(ULONG us) { while (us > 50) { KeStallExecutionProcessor(50); us -= 50; } KeStallExecutionProcessor(us); }
static void Indicate(ULONG n) {
	RxLen = n; RxOk++;
	NdisMEthIndicateReceive(Adapter, &Slot, RxBuf, 14, RxBuf + 14, n - 14, n - 14);
}
static void Resume(void) { if (Starved) { Starved = FALSE; NdisMSendResourcesAvailable(Adapter); } }

// ---- NE2000 ----
static void Dma(int Cmd, ULONG a, ULONG n) { W(0, 0x22); W(7, 0x40); W(10, n); W(11, n >> 8); W(8, a); W(9, a >> 8); W(0, Cmd); }
static void DmaEnd(void) { int i; for (i = 0; i < 1000 && !(L(7) & 0x40); i++) KeStallExecutionProcessor(1); W(7, 0x40); }
static void CardRead(ULONG a, UCHAR *d, ULONG n) {	// d is even, up to n + 1 bytes are written
	ULONG i;
	Dma(0x0a, a, (n + 1) & ~1);
	for (i = 0; i < n; i += 2) { USHORT v = REG16(16); EIEIO(); *(USHORT *)(d + i) = SWAP(v); }
	DmaEnd();
}
static void CardWrite(ULONG a, const UCHAR *s, ULONG n) {
	ULONG i;
	Dma(0x12, a, n);
	for (i = 0; i < n; i += 2) { USHORT v = *(const USHORT *)(s + i); REG16(16) = SWAP(v); EIEIO(); }
	DmaEnd();
}
static void NeStart(void) {
	KIRQL Old; int i;
	KeRaiseIrql(DEVICE_IRQL, &Old);	// the interrupt routine expects register page 0
	W(0, 0x21); W(14, 0x49); W(10, 0); W(11, 0); W(12, 0x20); W(13, 0x02); W(4, TX0); W(1, RX0); W(3, RX0); W(2, RX1); W(7, 0xff); W(15, I_ALL);
	W(0, 0x61); for (i = 0; i < 6; i++) W(1 + i, Mac[i]); for (i = 0; i < 8; i++) W(8 + i, 0xff); W(7, RX0 + 1);
	W(0, 0x22); W(13, 0); W(12, Rcr);
	NextPage = RX0 + 1; Overflow = FALSE; TxCount = TxNext = 0; Armed = TRUE;
	KeLowerIrql(Old);
}
static BOOLEAN NeAttach(void) {
	static UCHAR Prom[32] __attribute__((aligned(8))); ULONG i;
	W(0x1f, L(0x1f)); Wait(5000);
	W(0, 0x21); W(14, 0x49); W(12, 0x20); W(13, 2); W(15, 0); W(7, 0xff);
	CardRead(0, Prom, 32);
	if (Prom[28] != 0x57 || Prom[30] != 0x57) { HalSerialPrint("pbnet: not an NE2000\n"); return FALSE; }
	if (!HaveMac) for (i = 0; i < 6; i++) Mac[i] = Prom[2 * i];
	return TRUE;
}
static BOOLEAN More(void) {
	KIRQL Old; UCHAR c;
	KeRaiseIrql(DEVICE_IRQL, &Old); W(0, 0x62); c = L(7); W(0, 0x22); KeLowerIrql(Old);
	return c != NextPage;
}
static void NeReceive(void) {
	UCHAR h[4] __attribute__((aligned(4))); ULONG n, a, Rest, i; BOOLEAN Any = FALSE;
	for (i = 0; i < 64 && !Overflow && More(); i++) {
		CardRead(NextPage << 8, h, 4); n = (h[2] | h[3] << 8) - 4;
		if (!(h[0] & 1) || h[1] < RX0 || h[1] >= RX1 || n < 14 || n > MAXPKT) { RxErr++; Overflow = TRUE; break; }
		a = (NextPage << 8) + 4; Rest = (RX1 << 8) - a;
		if (n > Rest) { CardRead(a, RxBuf, Rest); CardRead(RX0 << 8, RxBuf + Rest, n - Rest); } else CardRead(a, RxBuf, n);
		NextPage = h[1]; W(3, NextPage == RX0 ? RX1 - 1 : NextPage - 1);
		Any = TRUE; Indicate(n);
	}
	if (Any) NdisMEthIndicateReceiveComplete(Adapter);
	if (Overflow) { RxLost++; NeStart(); W(15, 0); Armed = FALSE; Resume(); }
}
static void Transmit(ULONG b) { W(4, b ? TX1 : TX0); W(5, TxLen[b]); W(6, TxLen[b] >> 8); W(0, 0x26); }
static void NeDpc(void) {
	UCHAR s; int i;
	for (i = 0; i < 16 && (s = L(7) & I_ALL) && s != 0xff; i++) {
		W(7, s);
		if (s & I_OVW) Overflow = TRUE;
		if (s & (I_TX | I_TXE) && TxCount) {
			if (s & I_TX) TxOk++; else TxErr++;
			TxNext ^= 1;
			if (--TxCount) Transmit(TxNext);
			Resume();
		}
		NeReceive();
	}
	Armed = TRUE; W(15, I_ALL);
}

// ---- 3C574: window 1 is the operating state; the interrupt routine only uses register 14, the same in every window ----
static USHORT Er(int r) { USHORT v = REG16(r); EIEIO(); return SWAP(v); }
static void Ew(int r, USHORT v) { REG16(r) = SWAP(v); EIEIO(); }
static void Cmd(int c, int a) { Ew(14, c << 11 | a); }
static void Settle(void) { int i; for (i = 0; i < 20000 && Er(14) & 0x1000; i++) KeStallExecutionProcessor(1); }
#define WINDOW(n) Cmd(1, n)
static void ElResetFifos(void) { Cmd(5, 0); Settle(); Cmd(11, 0); Settle(); }
static int Phy = -1; static ULONG Bmsr;
static void MiiBit(USHORT v) { Ew(8, v); Er(8); Ew(8, v | 1); Er(8); Ew(8, v); }
static void MiiBits(ULONG d, int n) { while (n--) MiiBit(4 | (d >> n & 1) << 1); }
static int MiiRead(int p, int r) {	// -1: no answer
	int i, f; USHORT v = 0;
	WINDOW(4); MiiBits(~0u, 32); MiiBits(0x6 << 10 | p << 5 | r, 14);
	MiiBit(0); f = Er(8) & 2; MiiBit(0);
	for (i = 0; i < 16; i++) { v = v << 1 | (Er(8) >> 1 & 1); MiiBit(0); }
	Ew(8, 4); WINDOW(1); return f ? -1 : v;
}
static void MiiWrite(int p, int r, USHORT v) { WINDOW(4); MiiBits(~0u, 32); MiiBits(0x5 << 10 | p << 5 | r, 14); MiiBits(2, 2); MiiBits(v, 16); Ew(8, 4); WINDOW(1); }
static void ElArm(void) { KIRQL Old; KeRaiseIrql(DEVICE_IRQL, &Old); Armed = TRUE; Cmd(14, Starved ? 0x1a : 0x12); KeLowerIrql(Old); }
static void ElFilter(void) {
	Cmd(16, (Filter & NDIS_PACKET_TYPE_DIRECTED ? 1 : 0) | (Filter & (NDIS_PACKET_TYPE_MULTICAST | NDIS_PACKET_TYPE_ALL_MULTICAST) ? 2 : 0)
		| (Filter & NDIS_PACKET_TYPE_BROADCAST ? 4 : 0) | (Filter & NDIS_PACKET_TYPE_PROMISCUOUS ? 0xf : 0));
}
static void ElStart(BOOLEAN WithPhy) {
	int i, k; USHORT c;
	Armed = FALSE; Cmd(14, 0); WINDOW(1); Ew(0x1c, 0); Ew(0x16, 0);
	Cmd(3, 0); Cmd(10, 0); Cmd(0x17, 0); ElResetFifos(); Cmd(13, 0xff);
	WINDOW(0); Ew(4, 0); Ew(4, 1); Ew(8, 0x3f00);
	WINDOW(2); for (i = 0; i < 6; i += 2) { Ew(i, Mac[i] | Mac[i + 1] << 8); Ew(6 + i, 0); }
	ElResetFifos();
	WINDOW(1); for (i = 0; i < 31 && Er(0x1a) & 0x8000; i++) Ew(0x1a, 0);
	Cmd(0x12, 2047);
	Ew(0x16, 0x800); c = Er(0) & ~0x30; Ew(0, c); Ew(0x1c, 0); Ew(0x16, 0);
	if (WithPhy) {
		WINDOW(3); Ew(8, 0x8040); Wait(2000); Ew(8, 0xc040); ElResetFifos(); Wait(2000); Ew(8, 0x8040); Wait(2000);
		WINDOW(4); Ew(10, 0); Cmd(0x17, 0); Wait(2000);
		WINDOW(3); c = Er(0); k = Er(2); Ew(0, c); Ew(2, (k & ~0x70) | 0x60); WINDOW(1);
		for (Phy = 0; Phy < 32; Phy++) { i = MiiRead(Phy, 1); if (i > 0 && i != 0xffff) break; }
		if (Phy > 31) { Phy = -1; HalSerialPrint("pbnet: no PHY\n"); } else MiiWrite(Phy, 0, 0x1200);	// also ends the isolation at address 0
		Bmsr = 0;
	}
	Cmd(15, 0x1e); ElFilter(); Cmd(4, 0); Cmd(9, 0); ElArm();
}
static BOOLEAN ElAttach(void) {
	int i; USHORT a; UCHAR m[6];
	WINDOW(4); i = Er(14) >> 13; WINDOW(0); a = Er(0);
	if (i != 4 || Er(14) >> 13 || a != 0x6d50) { HalSerialPrint("pbnet: 3C574 does not answer\n"); return FALSE; }
	for (i = 0; i < 3; i++) { Ew(10, 0x200 | i); Wait(2000); a = Er(12); m[2 * i] = a >> 8; m[2 * i + 1] = (UCHAR)a; }
	if (m[0] & 1 || !(m[0] | m[1] | m[2])) { HalSerialPrint("pbnet: 3C574 without a valid address\n"); return FALSE; }
	if (!HaveMac) for (i = 0; i < 6; i++) Mac[i] = m[i];
	WINDOW(1); Cmd(14, 0); Cmd(15, 0); Cmd(13, 0xff);	// acknowledge old events before the card interrupt is enabled
	return TRUE;
}
static void ElLink(void) {	// follow link and duplex
	int s, g; USHORT m;
	if (Phy < 0) return;
	MiiRead(Phy, 1); s = MiiRead(Phy, 1); if (s < 0) return;
	if ((ULONG)(s & 0x24) != (Bmsr & 0x24)) {
		g = (s & 0x24) == 0x24 ? MiiRead(Phy, 4) & MiiRead(Phy, 5) : 0;
		Fast = (g & 0x180) != 0;
		WINDOW(3); m = Er(6) & ~0x20; if (g & 0x100 || (!(g & 0x80) && g & 0x40)) m |= 0x20; Ew(6, m); WINDOW(1);
		HalSerialPrint(!(s & 4) ? "pbnet: link down\n" : Fast ? "pbnet: link up, 100 Mbit/s\n" : "pbnet: link up\n");
	}
	Bmsr = s;
	WINDOW(4); s = Er(4); WINDOW(1);
	if (s & 0x2000) { RxErr++; ElStart(FALSE); }	// receive buffer out of order
}
static void ElReceive(void) {
	ULONG n, i, k; USHORT s; BOOLEAN Any = FALSE;
	for (k = 0; k < 64 && !((s = Er(0x18)) & 0x8000); k++) {	// "packet available" cannot be acknowledged: empty the buffer
		if (s & 0x4000) RxErr++;
		else if ((n = s & 0x7ff) >= 14 && n <= MAXPKT + 4) {
			for (i = 0; i + 1 < n; i += 2) { USHORT v = REG16(16); EIEIO(); *(USHORT *)(RxBuf + i) = SWAP(v); }
			if (n & 1) RxBuf[n - 1] = L(16);
			Cmd(8, 0); Settle(); Any = TRUE; Indicate(n > MAXPKT ? MAXPKT : n); continue;
		}
		Cmd(8, 0); Settle();
	}
	if (Any) NdisMEthIndicateReceiveComplete(Adapter);
}
static void ElTxStatus(void) {
	int i; USHORT s;
	for (i = 0; i < 32 && (s = Er(0x1a)) & 0x8000; i++) {	// errors of earlier packets; restart the transmitter
		Ew(0x1a, 0); TxErr++;
		if (s & 0x3000) { Cmd(11, 0); Settle(); Cmd(0x12, 2047); }
		Cmd(9, 0);
	}
}
static void ElDpc(void) {
	ElTxStatus(); ElReceive();
	if (Starved) { if (Er(12) >= 1536) { Cmd(0x12, 2047); Resume(); } else Cmd(0x12, 1536); }
	ElArm();
}
static BOOLEAN ElSend(ULONG n) {
	ULONG i, v = (n + 3) & ~3;
	ElTxStatus();
	if (Er(12) < v + 8) { Cmd(0x12, 1536); Starved = TRUE; ElArm(); return FALSE; }	// interrupt when there is room again
	Cmd(0x13, n / 4 + 20);
	Ew(16, n); Ew(16, 0xffff);
	for (i = n; i < v; i++) TxBuf[i] = 0;
	for (i = 0; i < v; i += 2) { USHORT d = *(USHORT *)(TxBuf + i); REG16(16) = SWAP(d); EIEIO(); }
	TxOk++;
	return TRUE;
}

// ---- both ----
static void ChipStart(void) { if (El) ElStart(FALSE); else NeStart(); }
static void SetFilter(void) {	// the NDIS filter library picks the wanted groups out of all multicasts
	if (El) { ElFilter(); return; }
	Rcr = !Filter ? 0x20 : (Filter & NDIS_PACKET_TYPE_BROADCAST ? 4 : 0) | (Filter & (NDIS_PACKET_TYPE_MULTICAST | NDIS_PACKET_TYPE_ALL_MULTICAST) ? 8 : 0)
		| (Filter & NDIS_PACKET_TYPE_PROMISCUOUS ? 0x1c : 0);	// 0x20: monitor mode, nothing is stored
	W(12, Rcr);
}
static void Detach(void) { Ready = Armed = FALSE; TxCount = 0; Fast = FALSE; HalSerialPrint("pbnet: card removed\n"); }
static BOOLEAN Attach(void) {
	PPB_CARD c; ULONG s;
	for (s = 0; s < 2; s++) {
		c = HalPbCard(s);
		if (!c || c->State != PB_CARD_READY || (c->Kind != PB_CARD_NE2000 && c->Kind != PB_CARD_3C574) || (c->Serial == Serial && s == Slot)) continue;
		Slot = s; Serial = c->Serial; Io = c->Io; El = c->Kind == PB_CARD_3C574;
		if (!(El ? ElAttach() : NeAttach())) return FALSE;	// not tried again until it is exchanged
		HaveMac = TRUE; TxCount = 0; Overflow = FALSE;
		if (El) ElStart(TRUE); else { SetFilter(); NeStart(); }
		Ready = TRUE; HalPbCardInterrupt(s, TRUE);
		HalSerialPrint(El ? "pbnet: ready (3C574)\n" : "pbnet: ready\n");
		return TRUE;
	}
	return FALSE;
}
static VOID MiniportTick(PVOID S1, NDIS_HANDLE C, PVOID S2, PVOID S3) {
	PPB_CARD c = HalPbCard(Slot);
	Ticks++;
	if (Ready && (c->State != PB_CARD_READY || c->Serial != Serial || HalPbCardGone(Slot))) { Detach(); Resume(); }
	if (!Ready) Attach();
	else if (El) { if (Ticks % 8 == 0 || !(Bmsr & 4)) ElLink(); if (Armed && Er(14) & 0x12) { Armed = FALSE; Cmd(14, 0); Cmd(13, 1); ElDpc(); } }
}
static VOID MiniportIsr(PBOOLEAN Recognized, PBOOLEAN QueueDpc, NDIS_HANDLE C) {	// asked at every device interrupt
	*Recognized = *QueueDpc = FALSE;
	if (!Ready) return;
	if (El) {
		USHORT s = Er(14);
		if (s == 0xffff || !(s & 0x1b)) return;
		if (!Armed) { if (s & 1) { Cmd(14, 0); Cmd(13, 9); *Recognized = TRUE; } return; }	// never leave it unacknowledged
		if (!(s & 0x1a)) { Cmd(13, 1); *Recognized = TRUE; return; }
		Armed = FALSE; Cmd(14, 0); Cmd(13, 9);
	} else {
		UCHAR s = L(7);
		if (!Armed || s == 0xff || !(s & I_ALL)) return;
		Armed = FALSE; W(15, 0);	// the chip stays quiet until the DPC is through
	}
	*Recognized = *QueueDpc = TRUE;
}
static VOID MiniportDpc(NDIS_HANDLE C) { if (Ready) { if (El) ElDpc(); else NeDpc(); } }
static NDIS_STATUS MiniportSend(NDIS_HANDLE C, PNDIS_PACKET Packet, UINT Flags) {
	PNDIS_BUFFER b; UINT Total, n; PVOID p; ULONG o = 0, k;
	if (!Ready) return NDIS_STATUS_SUCCESS;	// no card: lost on the wire
	if (!El && TxCount == 2) { Starved = TRUE; return NDIS_STATUS_RESOURCES; }
	NdisQueryPacket(Packet, NULL, NULL, &b, &Total);
	if (Total > MAXPKT) return NDIS_STATUS_FAILURE;
	while (b) { NdisQueryBuffer(b, &p, &n); if (n) { RtlCopyMemory(TxBuf + o, p, n); o += n; } NdisGetNextBuffer(b, &b); }
	while (o < 60) TxBuf[o++] = 0;
	if (El) return ElSend(o) ? NDIS_STATUS_SUCCESS : NDIS_STATUS_RESOURCES;
	k = TxNext ^ TxCount; TxLen[k] = o;
	CardWrite((k ? TX1 : TX0) << 8, TxBuf, (o + 1) & ~1);
	if (!TxCount++) Transmit(k);
	return NDIS_STATUS_SUCCESS;
}
static NDIS_STATUS MiniportTransfer(PNDIS_PACKET Packet, PUINT Done, NDIS_HANDLE C, NDIS_HANDLE R, UINT Offset, UINT Want) {
	PNDIS_BUFFER b; UINT Total, n; PVOID p; ULONG o = 14 + Offset, End = o + Want;
	if (End > RxLen) End = RxLen;
	*Done = 0; NdisQueryPacket(Packet, NULL, NULL, &b, &Total);
	while (b && o < End) { NdisQueryBuffer(b, &p, &n); if (n > End - o) n = End - o; RtlCopyMemory(p, RxBuf + o, n); o += n; *Done += n; NdisGetNextBuffer(b, &b); }
	return NDIS_STATUS_SUCCESS;
}

static const ULONG Oids[] = { OID_GEN_SUPPORTED_LIST, OID_GEN_HARDWARE_STATUS, OID_GEN_MEDIA_SUPPORTED, OID_GEN_MEDIA_IN_USE, OID_GEN_MAXIMUM_LOOKAHEAD,
	OID_GEN_MAXIMUM_FRAME_SIZE, OID_GEN_LINK_SPEED, OID_GEN_TRANSMIT_BUFFER_SPACE, OID_GEN_RECEIVE_BUFFER_SPACE, OID_GEN_TRANSMIT_BLOCK_SIZE,
	OID_GEN_RECEIVE_BLOCK_SIZE, OID_GEN_VENDOR_ID, OID_GEN_VENDOR_DESCRIPTION, OID_GEN_CURRENT_PACKET_FILTER, OID_GEN_CURRENT_LOOKAHEAD,
	OID_GEN_DRIVER_VERSION, OID_GEN_MAXIMUM_TOTAL_SIZE, OID_GEN_MAC_OPTIONS, OID_GEN_XMIT_OK, OID_GEN_RCV_OK, OID_GEN_XMIT_ERROR, OID_GEN_RCV_ERROR,
	OID_GEN_RCV_NO_BUFFER, OID_802_3_PERMANENT_ADDRESS, OID_802_3_CURRENT_ADDRESS, OID_802_3_MULTICAST_LIST, OID_802_3_MAXIMUM_LIST_SIZE,
	OID_802_3_RCV_ERROR_ALIGNMENT, OID_802_3_XMIT_ONE_COLLISION, OID_802_3_XMIT_MORE_COLLISIONS };
static const char Vendor[] = "Ethernet PC Card (PowerBook 1400)";
static NDIS_STATUS MiniportQuery(NDIS_HANDLE C, NDIS_OID Oid, PVOID Buf, ULONG Len, PULONG Written, PULONG Needed) {
	ULONG v = 0, n = 4; const void *p = &v; USHORT s;
	switch (Oid) {
	case OID_GEN_SUPPORTED_LIST: p = Oids; n = sizeof Oids; break;
	case OID_GEN_HARDWARE_STATUS: v = NdisHardwareStatusReady; break;
	case OID_GEN_MEDIA_SUPPORTED: case OID_GEN_MEDIA_IN_USE: v = NdisMedium802_3; break;
	case OID_GEN_MAXIMUM_LOOKAHEAD: case OID_GEN_MAXIMUM_FRAME_SIZE: v = 1500; break;
	case OID_GEN_CURRENT_LOOKAHEAD: v = Lookahead; break;
	case OID_GEN_LINK_SPEED: v = Fast ? 1000000 : 100000; break;
	case OID_GEN_TRANSMIT_BUFFER_SPACE: v = 2 * 6 * 256; break;
	case OID_GEN_RECEIVE_BUFFER_SPACE: v = (RX1 - RX0) * 256; break;
	case OID_GEN_TRANSMIT_BLOCK_SIZE: case OID_GEN_RECEIVE_BLOCK_SIZE: v = 256; break;
	case OID_GEN_VENDOR_ID: v = Mac[0] | Mac[1] << 8 | Mac[2] << 16; break;
	case OID_GEN_VENDOR_DESCRIPTION: p = Vendor; n = sizeof Vendor; break;
	case OID_GEN_CURRENT_PACKET_FILTER: v = Filter; break;
	case OID_GEN_DRIVER_VERSION: s = 0x0300; p = &s; n = 2; break;
	case OID_GEN_MAXIMUM_TOTAL_SIZE: v = MAXPKT; break;
	case OID_GEN_MAC_OPTIONS: v = NDIS_MAC_OPTION_TRANSFERS_NOT_PEND | NDIS_MAC_OPTION_RECEIVE_SERIALIZED | NDIS_MAC_OPTION_COPY_LOOKAHEAD_DATA | NDIS_MAC_OPTION_NO_LOOPBACK; break;
	case OID_GEN_XMIT_OK: v = TxOk; break;
	case OID_GEN_RCV_OK: v = RxOk; break;
	case OID_GEN_XMIT_ERROR: v = TxErr; break;
	case OID_GEN_RCV_ERROR: v = RxErr; break;
	case OID_GEN_RCV_NO_BUFFER: v = RxLost; break;
	case OID_802_3_PERMANENT_ADDRESS: case OID_802_3_CURRENT_ADDRESS: p = Mac; n = 6; break;
	case OID_802_3_MAXIMUM_LIST_SIZE: v = 32; break;
	case OID_802_3_RCV_ERROR_ALIGNMENT: case OID_802_3_XMIT_ONE_COLLISION: case OID_802_3_XMIT_MORE_COLLISIONS: break;
	default: *Written = 0; return NDIS_STATUS_INVALID_OID;
	}
	if (Len < n) { *Written = 0; *Needed = n; return NDIS_STATUS_INVALID_LENGTH; }
	RtlCopyMemory(Buf, p, n); *Written = n; *Needed = 0;
	return NDIS_STATUS_SUCCESS;
}
static NDIS_STATUS MiniportSet(NDIS_HANDLE C, NDIS_OID Oid, PVOID Buf, ULONG Len, PULONG Read, PULONG Needed) {
	ULONG v; *Read = Len; *Needed = 0;
	switch (Oid) {
	case OID_GEN_CURRENT_PACKET_FILTER:
		if (Len != 4) { *Read = 0; *Needed = 4; return NDIS_STATUS_INVALID_LENGTH; }
		RtlCopyMemory(&v, Buf, 4);
		if (v & ~(NDIS_PACKET_TYPE_DIRECTED | NDIS_PACKET_TYPE_MULTICAST | NDIS_PACKET_TYPE_ALL_MULTICAST | NDIS_PACKET_TYPE_BROADCAST | NDIS_PACKET_TYPE_PROMISCUOUS)) return NDIS_STATUS_NOT_SUPPORTED;
		Filter = v; if (Ready) SetFilter();
		return NDIS_STATUS_SUCCESS;
	case OID_GEN_CURRENT_LOOKAHEAD:
		if (Len != 4) { *Read = 0; *Needed = 4; return NDIS_STATUS_INVALID_LENGTH; }
		RtlCopyMemory(&v, Buf, 4); if (v > 1500) return NDIS_STATUS_INVALID_DATA;
		Lookahead = v; return NDIS_STATUS_SUCCESS;
	case OID_802_3_MULTICAST_LIST:
		if (Len % 6) { *Read = 0; return NDIS_STATUS_INVALID_LENGTH; }
		return NDIS_STATUS_SUCCESS;
	}
	*Read = 0; return NDIS_STATUS_INVALID_OID;
}
static BOOLEAN MiniportHang(NDIS_HANDLE C) {
	if (!Ready || (El ? !Starved : !TxCount) || TxOk + TxErr != LastTxOk) { LastTxOk = TxOk + TxErr; Hang = 0; return FALSE; }
	return ++Hang > 2;
}
static NDIS_STATUS MiniportReset(PBOOLEAN Addressing, NDIS_HANDLE C) {
	Resets++; Hang = 0; Starved = FALSE; *Addressing = FALSE; if (Ready) ChipStart();
	return NDIS_STATUS_SUCCESS;
}
static VOID MiniportHalt(NDIS_HANDLE C) {
	BOOLEAN b;
	NdisMCancelTimer(&Timer, &b);
	if (Ready) { Ready = Armed = FALSE; HalPbCardInterrupt(Slot, FALSE); if (El) { Cmd(14, 0); Cmd(3, 0); Cmd(10, 0); } else { W(15, 0); W(0, 0x21); } }
	NdisMDeregisterInterrupt(&Interrupt);
}
static NDIS_STATUS MiniportInit(PNDIS_STATUS Open, PUINT Index, PNDIS_MEDIUM Media, UINT Count, NDIS_HANDLE A, NDIS_HANDLE Config) {
	UINT i;
	for (i = 0; i < Count && Media[i] != NdisMedium802_3; i++);
	if (i == Count) return NDIS_STATUS_UNSUPPORTED_MEDIA;
	*Index = i; Adapter = A;
	NdisMSetAttributes(A, (NDIS_HANDLE)&Slot, FALSE, NdisInterfaceInternal);
	if (NdisMRegisterInterrupt(&Interrupt, A, PB_INT_ANYBUS + PB_INT_NET, PB_INT_ANYBUS + PB_INT_NET, TRUE, FALSE, NdisInterruptLevelSensitive) != NDIS_STATUS_SUCCESS) {
		HalSerialPrint("pbnet: no interrupt\n"); return NDIS_STATUS_FAILURE;
	}
	Serial = ~0u; Rcr = 0x20;
	if (!Attach()) HalSerialPrint("pbnet: no network card, waiting for one\n");
	NdisMInitializeTimer(&Timer, A, (PVOID)MiniportTick, &Slot);
	NdisMSetPeriodicTimer(&Timer, TICK);
	return NDIS_STATUS_SUCCESS;
}
static VOID MiniportEnable(NDIS_HANDLE C) { }	// both chips are re-armed at the end of the DPC
static VOID MiniportDisable(NDIS_HANDLE C) { }

NTSTATUS DriverEntry(PDRIVER_OBJECT D, PUNICODE_STRING Path) {
	NDIS_MINIPORT_CHARACTERISTICS c; NDIS_STATUS s;
	NdisMInitializeWrapper(&Wrapper, D, Path, NULL);
	RtlZeroMemory(&c, sizeof c);
	c.MajorNdisVersion = 3; c.MinorNdisVersion = 0;
	c.CheckForHangHandler = MiniportHang; c.DisableInterruptHandler = MiniportDisable; c.EnableInterruptHandler = MiniportEnable;
	c.HaltHandler = MiniportHalt; c.HandleInterruptHandler = MiniportDpc; c.InitializeHandler = MiniportInit; c.ISRHandler = MiniportIsr;
	c.QueryInformationHandler = MiniportQuery; c.ResetHandler = MiniportReset; c.SendHandler = MiniportSend;
	c.SetInformationHandler = MiniportSet; c.TransferDataHandler = MiniportTransfer;
	s = NdisMRegisterMiniport(Wrapper, &c, sizeof c);
	if (s != NDIS_STATUS_SUCCESS) NdisTerminateWrapper(Wrapper, NULL);
	return s;
}
