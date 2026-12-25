// HAL initialisation for the PowerBook 1400 (603e).
#include "halp.h"
void HalpSetIoBats(void);
void HalpPmuInit(void);
BOOLEAN HalpInitializeDisplay1(void);

CHAR HalpBootDisk[64];
static ULONG Drives;
ULONG HalPbBootDisk(void) {	// N of "multi(1)multi(0)disk(N)"; the firmware says where drive N is, NT may see other drives than it did
	ULONG i, n = 0;
	for (i = 21; HalpBootDisk[i] >= '0' && HalpBootDisk[i] <= '9'; i++) n = n * 10 + HalpBootDisk[i] - '0';
	return n < 8 ? Drives >> n * 4 & 15 ^ 8 : ~0u;	// more than 7: unknown
}
BOOLEAN HalInitSystem(IN ULONG Phase, IN PLOADER_PARAMETER_BLOCK LoaderBlock) {
	PCONFIGURATION_INFORMATION Config; ULONG i;
	HalpSetIoBats();
	if (Phase == 0) {
		KeInitializeSpinLock(&HalpDisplayAdapterLock);
		if (!HalpInitializeDisplay0(LoaderBlock)) return FALSE;
		if (PCR->Prcb->MajorVersion != PRCB_MAJOR_VERSION) KeBugCheck(MISMATCHED_HAL);
		HalSerialPrint("HAL: PowerBook 1400, phase 0\n");
		HalpCurrentTimeIncrement = HalpNewTimeIncrement = MAXIMUM_INCREMENT;
		KeSetTimeIncrement(MAXIMUM_INCREMENT, MINIMUM_INCREMENT);
		HALPCR->PhysicalProcessor = 0;
		HalpCalibrateStall();
		Drives = (ULONG)RUNTIME_BLOCK[RUNTIME_PB_DRIVES];
		// "multi(1)multi(0)disk(2)rdisk(0)partition(2)" without the partition
		for (i = 0; i < 63 && LoaderBlock->ArcBootDeviceName[i] && LoaderBlock->ArcBootDeviceName[i] != 'p'; i++) HalpBootDisk[i] = LoaderBlock->ArcBootDeviceName[i];
		return HalpInitialiseInterrupts();
	}
	HalSerialPrint("HAL: phase 1\n");
	HalpPmuInit();
	if (!HalpInitializeDisplay1() || !HalpCreateSioStructures()) return FALSE;
	// atdisk must not look for x86 controllers
	HalpBugCheckInit();
	Config = IoGetConfigurationInformation();
	Config->AtDiskPrimaryAddressClaimed = TRUE;
	Config->AtDiskSecondaryAddressClaimed = TRUE;
	return TRUE;
}
VOID HalInitializeProcessor(IN ULONG Number) {
	ULONG pvr;
	__asm__ volatile("mfpvr %0" : "=r"(pvr));
	pvr >>= 16;
	if (pvr != 3 && pvr != 6 && pvr != 7) KeBugCheck(UNSUPPORTED_PROCESSOR);
}
