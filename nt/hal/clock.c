// System clock from the decrementer.
#include "halp.h"
ULONG HalpPerformanceFrequency, HalpClockCount, HalpCurrentTimeIncrement, HalpNewTimeIncrement;
#define __mfdec() ({ ULONG r; __asm__ volatile ("mfdec %0" : "=r" (r)); r; })
#define __mtdec(v) __asm__ volatile ("mtdec %0" : : "r" (v))

ULONG HalpUpdateDecrementer(ULONG value) {
	ULONG dec = __mfdec(), newDec = dec + value;
	if (newDec < value || dec > value) newDec = value;
	if ((LONG)dec < 0 && dec + value < value) newDec = dec + value;	// keep the pace despite the latency
	__mtdec(newDec);
	return ~dec;
}
BOOLEAN HalpHandleDecrementerInterrupt(IN PKINTERRUPT Interrupt, PVOID ServiceContext, PVOID TrapFrame) {
	KIRQL OldIrql = PCR->CurrentIrql;
	PCR->CurrentIrql = CLOCK2_LEVEL;
	HalpUpdateDecrementer(HalpClockCount);
	KeUpdateSystemTime(TrapFrame, HalpCurrentTimeIncrement);
	HalpCurrentTimeIncrement = HalpNewTimeIncrement;
	PCR->CurrentIrql = OldIrql;
	HalpDeviceWatchdog(OldIrql, TrapFrame);
	return TRUE;
}
ULONG HalSetTimeIncrement(ULONG DesiredIncrement) {
	KIRQL OldIrql;
	ULONG ms = DesiredIncrement / MINIMUM_INCREMENT;
	if (ms < 1) ms = 1;
	if (ms > 10) ms = 10;
	KeRaiseIrql(HIGH_LEVEL, &OldIrql);
	HalpClockCount = HalpPerformanceFrequency / 1000 * ms;
	HalpNewTimeIncrement = ms * MINIMUM_INCREMENT;
	KeLowerIrql(OldIrql);
	return ms * MINIMUM_INCREMENT;
}
BOOLEAN HalpCalibrateStall(void) {
	PCR->StallScaleFactor = 1;
	HalpPerformanceFrequency = (ULONG)RUNTIME_BLOCK[RUNTIME_DECREMENTER_FREQUENCY];
	HalpClockCount = HalpPerformanceFrequency / 100;
	return TRUE;
}
