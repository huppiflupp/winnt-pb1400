// PowerBook 1400 hardware as seen by little-endian NT, shared by the HAL and the drivers.
// Everything behind the 603e is big-endian: a device at physical P with an access of n bytes sits at P ^ (8 - n).
#pragma once
// The HAL keeps two BATs for the lifetime of the system (kernel mode only):
#define PB_IO	0x8C000000u	// physical 0x50F00000, 256 KB, uncached, guarded
#define PB_VRAM	0x88000000u	// physical 0x60000000, 1 MB, uncached
#define PB8(o)	(*(volatile unsigned char *)((PB_IO + (o)) ^ 7))
#define PB16(o)	(*(volatile unsigned short *)((PB_IO + (o)) ^ 6))
#define EIEIO()	__asm__ __volatile__("eieio")

#define VIA1(r)	PB8((r) * 0x200u)
enum { V_SR = 10, V_ACR, V_PCR, V_IFR, V_IER, V_CB1 = 0x10 };
#define VIA2_PB	PB8(0x2000)
#define VIA2_DDRB PB8(0x2400)
#define VIA2_IFR PB8(0x3a00)
#define VIA2_IER PB8(0x3c00)
#define PB_ICR	PB8(0x2a003)
#define BABOON	PB8(0x1a0d9)	// 2: IDE0 asserts its interrupt, 1: IDE1
#define PB_SLOTS PB8(0x3e00)	// slot lines as levels, 0 = request: bit 0 TREX, bit 3 Baboon
#define SCC_CTL	PB8(0x4002)
#define SCC_DAT	PB8(0x4006)

// Interrupt numbers (BusInterruptLevel == BusInterruptVector for HalGetInterruptVector, InterfaceType Internal)
enum { PB_INT_PMU, PB_INT_IDE0, PB_INT_IDE1, PB_INT_NET, PB_INT_ASC, PB_INT_CARD0, PB_INT_CARD1, PB_INT_COUNT, PB_INT_ANYBUS = 0x40 };

#define PB_TB_HZ 8333333

// Runtime pointers from the ARC firmware
#ifndef BIT
#define BIT(x) (1u << (x))
#endif
#define RUNTIME_BLOCK (*(PVOID**)(0x8000403C))
enum { RUNTIME_FRAME_BUFFER, RUNTIME_IN_EMULATOR, RUNTIME_DECREMENTER_FREQUENCY, RUNTIME_PB_DRIVES = 7 };
typedef struct { ULONG PointerArc, Length, Width, Height, Stride; } FRAME_BUFFER, *PFRAME_BUFFER;

// HAL extensions
// PMU transaction, IRQL <= DISPATCH_LEVEL. SendLen: send the argument count first. RespLen < 0: the PMU sends the length.
// Returns the response length (at most 16) or -1.
LONG HalPmuCommand(UCHAR Cmd, BOOLEAN SendLen, LONG n, const UCHAR *Args, LONG RespLen, UCHAR *Resp);
void HalSerialPrint(const char *Text);	// serial port, for debugging
BOOLEAN HalPbProbe(ULONG Offset);	// does anything answer at this offset of the I/O area? Reads, writes 0xa0 and reads again

#include "pbuser.h"

// PC Cards. Kind DISK uses the interrupt PB_INT_CARD0 + slot, network cards PB_INT_NET, whatever slot they are in.
enum { PB_CARD_EMPTY, PB_CARD_BUSY, PB_CARD_READY, PB_CARD_BAD };	// State
enum { PB_CARD_DISK = 1, PB_CARD_NE2000, PB_CARD_3C574, PB_CARD_OTHER };	// Kind
typedef struct {
	volatile UCHAR State, Kind;
	UCHAR Index;
	volatile ULONG Serial;		// changes with every insertion and removal
	ULONG Vendor, Product, Cor;
	PUCHAR Attr, Io;		// attribute memory; I/O space from 0x300 (byte accesses ^ 7, halfwords ^ 6)
	CHAR Name[64];
} PB_CARD, *PPB_CARD;
PPB_CARD HalPbCard(ULONG Slot);			// first call at PASSIVE_LEVEL
void HalPbCardInterrupt(ULONG Slot, BOOLEAN Enable);
BOOLEAN HalPbCardGone(ULONG Slot);		// looks at the card detect lines
// Status of the internal disk for the status line of the HAL. Data in another module: declared as a pointer, because with dllimport peppc-gcc
// yields the content of the import slot. Declared as an array the driver wrote over its own import table (HalPbCardGone became NULL).
#ifndef PB_HAL
extern __declspec(dllimport) volatile ULONG *PbDisk __asm__("HalPbDisk");
#endif
void HalPbDiskNote(ULONG Sector, ULONG Count, PVOID Buffer, ULONG Write);	// log for the blue screen (hal/bugcheck.c)
ULONG HalPbBootDisk(void);			// the disk the firmware started from: channel << 1 | unit; channel 0 internal, 1 bay, 2 slot 0, 3 slot 1
