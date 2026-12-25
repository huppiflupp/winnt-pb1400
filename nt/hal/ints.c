// Interrupts of the PowerBook 1400: Whitney ICR, VIA1 (PMU), pseudo-VIA2 (slots, sound), Baboon (IDE), TREX (PC Card).
// All devices share one IRQL. KeRaiseIrql never touches the hardware; an interrupt that arrives while the IRQL is
// already at device level is switched off at its sources (VIA enable registers) and comes back when KeLowerIrql drops below that level.
// The mask in ICR bits 3-5 is not used: the ROM only ever sets it together with an acknowledge, and nobody knows what the real chip does with a
// latched request behind the mask. Switching the VIAs off, acknowledging, and switching them on again for a new edge is what NetBSD does.
#include "halp.h"
#define DEVICE_VECTORS 16
#define DEVICE_IRQL 12
extern __declspec(dllimport) void KiDispatchSoftwareInterrupt(void);
typedef BOOLEAN (*PSECONDARY_DISPATCH)(PVOID InterruptRoutine, PVOID ServiceContext, PVOID TrapFrame);

IDTUsage HalpIDTUsage[MAXIMUM_IDTVECTOR];
static KINTERRUPT MachineCheckInterrupt;
static volatile ULONG Enabled;
static volatile BOOLEAN Masked, Off;	// Off: the sources are switched off; Masked: by an interrupt that came too early
static void Program(void);
static void Quiet(void) {	// interrupts off
	Off = TRUE;
	VIA1(V_IER) = 0x7f; EIEIO(); VIA2_IER = 0x7f; EIEIO();
	PB_ICR = 0x80; EIEIO(); (void)PB_ICR;
}
static void Resume(void) { Masked = Off = FALSE; Program(); }	// a request that is still pending makes a new edge
ULONG HalpIntStat[10];	// per source; 7: requests found by the watchdog, 8: external interrupts, 9: too early

VOID KeLowerIrql(IN KIRQL NewIrql) {
	KIRQL Old = PCR->CurrentIrql;
	if (NewIrql != Old) {
		if (NewIrql > Old) KeBugCheckEx(IRQL_NOT_LESS_OR_EQUAL, NewIrql, Old, 0, (ULONG)__builtin_return_address(0));
		*(volatile KIRQL *)&PCR->CurrentIrql = NewIrql;
		if (Masked && NewIrql < DEVICE_IRQL) {	// interrupts between the two lines are fine: Masked is only set above
			_disable();
			Resume();
			_enable();
		}
		if (NewIrql >= CLOCK2_LEVEL) return;
		if (Old >= CLOCK2_LEVEL) _enable();
	}
	if (NewIrql < DISPATCH_LEVEL && PCR->SoftwareInterrupt) KiDispatchSoftwareInterrupt();
}
VOID KeRaiseIrql(IN KIRQL NewIrql, OUT PKIRQL OldIrql) {
	KIRQL Old = PCR->CurrentIrql;
	*OldIrql = Old;
	if (NewIrql == Old) return;
	if (NewIrql < Old) KeBugCheckEx(IRQL_NOT_GREATER_OR_EQUAL, NewIrql, Old, 0, (ULONG)__builtin_return_address(0));
	if (NewIrql >= CLOCK2_LEVEL) _disable();
	PCR->CurrentIrql = NewIrql;
}

VOID HalpRegisterVector(IN UCHAR ReportFlags, IN ULONG BusInterruptVector, IN ULONG SystemInterruptVector, IN KIRQL SystemIrql) {
	HalpIDTUsage[SystemInterruptVector].Flags = ReportFlags;
	HalpIDTUsage[SystemInterruptVector].Irql = SystemIrql;
	HalpIDTUsage[SystemInterruptVector].BusReleativeVector = (UCHAR)BusInterruptVector;
}
static void Program(void) {
	if (Off) return;	// Resume does it
	VIA1(V_IER) = Enabled & BIT(PB_INT_PMU) ? 0x90 : 0x10; EIEIO();
	VIA2_IER = Enabled & (BIT(PB_INT_IDE0) | BIT(PB_INT_IDE1) | BIT(PB_INT_NET) | BIT(PB_INT_CARD0) | BIT(PB_INT_CARD1)) ? 0x82 : 0x02; EIEIO();
	VIA2_IER = Enabled & BIT(PB_INT_ASC) ? 0x90 : 0x10; EIEIO();
}
void HalDisableSystemInterrupt(ULONG Vector, KIRQL Irql) {
	KIRQL Old;
	if (Vector - DEVICE_VECTORS >= PB_INT_COUNT) return;
	KeRaiseIrql(HIGH_LEVEL, &Old);
	Enabled &= ~BIT(Vector - DEVICE_VECTORS); Program();
	KeLowerIrql(Old);
}
BOOLEAN HalEnableSystemInterrupt(ULONG Vector, KIRQL Irql, KINTERRUPT_MODE InterruptMode) {
	KIRQL Old;
	if (Vector - DEVICE_VECTORS >= PB_INT_COUNT) return FALSE;
	KeRaiseIrql(HIGH_LEVEL, &Old);
	Enabled |= BIT(Vector - DEVICE_VECTORS); Program();
	KeLowerIrql(Old);
	return TRUE;
}
ULONG HalGetInterruptVector(IN INTERFACE_TYPE InterfaceType, IN ULONG BusNumber, IN ULONG Level, IN ULONG Vector, OUT PKIRQL Irql, OUT PKAFFINITY Affinity) {
	*Irql = 0; *Affinity = 0;
	// NDIS insists on the bus type that Setup wrote to the registry; PB_INT_ANYBUS keeps stock ISA and PCI drivers out
	if (Vector >= PB_INT_ANYBUS) Vector -= PB_INT_ANYBUS;
	else if (!HalpBusIsInternal(InterfaceType) || BusNumber != 0) return 0;
	if (Vector >= PB_INT_COUNT) return 0;
	*Irql = DEVICE_IRQL; *Affinity = 1;
	return DEVICE_VECTORS + Vector;
}

BOOLEAN HalpDispatchDevice(ULONG n, PVOID TrapFrame) {
	PSECONDARY_DISPATCH Handler = (PSECONDARY_DISPATCH)PCR->InterruptRoutine[DEVICE_VECTORS + n];
	PKINTERRUPT Interrupt;
	if (!(Enabled & BIT(n)) || (ULONG)Handler == (ULONG)PCR->InterruptRoutine[255]) return FALSE;
	HalpIntStat[n]++;
	Interrupt = CONTAINING_RECORD(Handler, KINTERRUPT, DispatchCode[0]);
	return Handler(Interrupt, Interrupt->ServiceContext, TrapFrame);
}
// IRQL below DEVICE_IRQL, interrupts off. TREX and Baboon share a line that latches edges only: serve all sources by level until none is left.
static void Serve(PVOID TrapFrame) {
	KIRQL Old = PCR->CurrentIrql;
	ULONG i, Any; UCHAR f;
	PCR->CurrentIrql = DEVICE_IRQL;
	Quiet();
	for (i = 0; i < 8; i++) {
		VIA2_IFR = 0x02; EIEIO();
		_enable();	// let the decrementer in
		Any = 0;
		f = Enabled & BIT(PB_INT_PMU) ? VIA1(V_IFR) & V_CB1 : 0;
		if (f) { VIA1(V_IFR) = V_CB1; EIEIO(); HalpDispatchDevice(PB_INT_PMU, TrapFrame); Any = 1; }
		f = BABOON;
		if (f & 2) { if (!HalpDispatchDevice(PB_INT_IDE0, TrapFrame)) (void)PB8(0x1a01c); Any = 1; }
		if (f & 1) { if (!HalpDispatchDevice(PB_INT_IDE1, TrapFrame)) (void)PB8(0x1a09c); Any = 1; }
		if (Enabled & BIT(PB_INT_ASC) && VIA2_IFR & 0x10) { HalpDispatchDevice(PB_INT_ASC, TrapFrame); Any = 1; }
		if (HalpCardInterrupt(TrapFrame)) Any = 1;
		_disable();
		if (!Any) break;
	}
	PCR->CurrentIrql = Old;
	Resume();
}
// From the clock interrupt (100 Hz): serve requests whose edge got lost.
void HalpDeviceWatchdog(KIRQL Old, PVOID TrapFrame) {
	static ULONG Seen; ULONG Now;
	HalpStatusTick();
	if (Old >= DEVICE_IRQL || !Enabled) return;
	if (Masked) Resume();	// cannot happen: KeLowerIrql has done it
	Now = (~PB_SLOTS & 9) | (VIA1(V_IFR) & VIA1(V_IER) & V_CB1);
	if (Now & Seen) { HalpIntStat[7]++; Serve(TrapFrame); Now = 0; }
	Seen = Now;
}
static BOOLEAN HandleExternal(IN PKINTERRUPT Interrupt, IN PVOID ServiceContext, IN PVOID TrapFrame) {
	KIRQL Old = PCR->CurrentIrql;
	HalpIntStat[8]++;
	if (Old >= DEVICE_IRQL) {
		Quiet(); Masked = TRUE; HalpIntStat[9]++;	// too early
		return TRUE;
	}
	Serve(TrapFrame);
	return TRUE;
}

BOOLEAN HalpCreateSioStructures(void) {
	_disable();
	KeInitializeInterrupt(&MachineCheckInterrupt, (PKSERVICE_ROUTINE)HalpHandleMachineCheck, NULL, NULL, MACHINE_CHECK_VECTOR,
		MACHINE_CHECK_LEVEL, MACHINE_CHECK_LEVEL, Latched, FALSE, 0, FALSE);
	if (!KeConnectInterrupt(&MachineCheckInterrupt)) KeBugCheck(HAL_INITIALIZATION_FAILED);
	HalpRegisterVector(InternalUsage, MACHINE_CHECK_VECTOR, MACHINE_CHECK_VECTOR, MACHINE_CHECK_LEVEL);
	PCR->InterruptRoutine[EXTERNAL_INTERRUPT_VECTOR] = (PKINTERRUPT_ROUTINE)HandleExternal;
	HalpRegisterVector(InternalUsage, EXTERNAL_INTERRUPT_VECTOR, EXTERNAL_INTERRUPT_VECTOR, HIGH_LEVEL);
	PCR->InterruptRoutine[DECREMENT_VECTOR] = (PKINTERRUPT_ROUTINE)HalpHandleDecrementerInterrupt;
	HalpUpdateDecrementer(1000);
	return TRUE;
}
BOOLEAN HalpInitialiseInterrupts(void) {
	_disable();
	Enabled = 0;
	VIA1(V_IER) = 0x7f; EIEIO(); VIA2_IER = 0x7f; EIEIO();
	VIA2_IFR = 0x7f; EIEIO(); PB_ICR = 0x80; EIEIO();
	PCR->ReservedVectors |= 1 << EXTERNAL_INTERRUPT_VECTOR;
	return TRUE;
}
