#pragma once
// \\.\PBPower (driver pbinput): battery, brightness, light sleep. METHOD_BUFFERED, also for programs.
#define IOCTL_PB_STATUS 0x00222000	// out: PB_POWER
#define IOCTL_PB_BRIGHTNESS 0x00222004	// in: ULONG 1..100 percent
#define IOCTL_PB_SCREEN_OFF 0x00222008	// in: ULONG seconds without input after which the backlight goes off (0: never)
#define IOCTL_PB_SLEEP 0x0022200c	// backlight off now; the next key or click switches it on again and does nothing else
typedef struct {
	UCHAR Raw[8];			// answer of the PMU
	ULONG Present, Ac, Charging;
	LONG Percent;			// -1: unknown
	ULONG Charge, Maximum, Voltage; LONG Current;	// in the units of the PMU
	ULONG Brightness, Dark;		// percent; light off
} PB_POWER;

