#pragma once
// PowerBook 1400 hardware as seen by a little-endian CPU. Everything behind the 603e is big-endian,
// so a device at physical P with an access width of n bytes sits at effective address P ^ (8 - n).
#define PB_IO	0xC0000000u	// BAT: physical 0x50000000
#define PB_VRAM	0xD0000000u	// BAT: physical 0x60000000
#define PB8(p)	(*(volatile unsigned char *)((PB_IO + ((p) - 0x50000000u)) ^ 7))
#define PB16(p)	(*(volatile unsigned short *)((PB_IO + ((p) - 0x50000000u)) ^ 6))
#define EIEIO()	__asm__ __volatile__("eieio")
void PbSerialInit(void);
bool PbProbe(ULONG Physical, bool Write);	// does anything answer at this I/O address? (machine check guarded)
bool PbCardPresent(int Slot);
bool PbCardDisk(int Slot);			// power up the slot; true: CF card, ATA registers at PB_CARD_ATA
UCHAR PbCardRead8(int Slot, ULONG Offset);
void PbCardWrite8(int Slot, ULONG Offset, UCHAR v);
void PbCardIn(int Slot, ULONG Offset, UCHAR *p, ULONG Words);
void PbCardOut(int Slot, ULONG Offset, const UCHAR *p, ULONG Words);
#define PB_CARD_ATA	0x4000300u
void PbSerialPut(char c);
bool PbAdbPoll(unsigned char *reg0);	// true: reg0[0..1] hold keyboard register 0
