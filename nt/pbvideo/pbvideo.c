// Video miniport for the ECSC of the PowerBook 1400: 800 x 600, 16 bpp (xRGB 1555), installed under the name psidisp.sys.
// The CPU runs little-endian, the controller is big-endian. Text setup draws into a shadow in RAM that a timer copies;
// the GDI driver (pbdisp) keeps its own shadow and copies the changed rectangles itself.
#define DEVL 1
#include <ntddk.h>
#include <hal.h>
#include <halppc.h>
#include <arc.h>
#include <miniport.h>
#include <ntstatus.h>
#include <devioctl.h>
#include <ntddvdeo.h>
#define VIDEOPORT_API __declspec(dllimport)
#define _NTOSDEF_ 1
#include <video.h>
#include <winerror.h>
#include "../inc/pb.h"
#include "pbvideo.h"

// Imported data: peppc-gcc yields the content of the import slot, that is the address of the exported variable.
extern __declspec(dllimport) PLOADER_PARAMETER_BLOCK *LoaderBlock __asm__("KeLoaderBlock");

typedef struct {
	BOOLEAN Setup;
	ULONG *Shadow, *Old;
	KTIMER Timer; KDPC Dpc;
} EXT, *PEXT;
static VIDEO_MODE_INFORMATION Mode;
#define SIZE (PB_STRIDE * PB_H)

static void CopyOut(PEXT e) {
	volatile ULONG *d = (volatile ULONG *)PB_VRAM; ULONG i, v;
	for (i = 0; i < SIZE / 4; i++) {
		v = e->Shadow[i];
		if (v == e->Old[i]) continue;
		e->Old[i] = v;
		d[i ^ 1] = v << 16 | v >> 16;
	}
}
static void Tick(PKDPC D, PVOID C, PVOID A, PVOID B) {
	PEXT e = C; LARGE_INTEGER t;
	CopyOut(e);
	t.QuadPart = -1000000; KeSetTimer(&e->Timer, t, &e->Dpc);
}
static VP_STATUS FindAdapter(PVOID Ext, PVOID Context, PWSTR Args, PVIDEO_PORT_CONFIG_INFO c, PUCHAR Again) {
	PEXT e = Ext; PLOADER_PARAMETER_BLOCK L = *LoaderBlock;
	static BOOLEAN Found;
	*Again = FALSE;
	if (Found) return ERROR_DEV_NOT_EXIST;	// videoprt asks once for every VMEBus/PCI bus of the ARC tree
	Found = TRUE;
	if (c->Length < sizeof(VIDEO_PORT_CONFIG_INFO)) return ERROR_INVALID_PARAMETER;
	c->NumEmulatorAccessEntries = 0; c->EmulatorAccessEntries = NULL; c->EmulatorAccessEntriesContext = 0;
	c->VdmPhysicalVideoMemoryAddress.QuadPart = 0; c->VdmPhysicalVideoMemoryLength = 0; c->HardwareStateSize = 0;
	e->Setup = L && L->SetupLoaderBlock;
	HalSerialPrint(e->Setup ? "pbvideo: text setup\n" : "pbvideo: ready\n");
	if (e->Setup) {
		// text setup draws from kernel mode, so plain nonpaged memory will do
		e->Shadow = ExAllocatePool(NonPagedPool, SIZE);
		e->Old = ExAllocatePool(NonPagedPool, SIZE);
		if (!e->Shadow || !e->Old) { HalSerialPrint("pbvideo: no memory\n"); return ERROR_DEV_NOT_EXIST; }
		KeInitializeTimer(&e->Timer); KeInitializeDpc(&e->Dpc, Tick, e);
	}
	Mode.Length = sizeof Mode; Mode.ModeIndex = 0;
	Mode.VisScreenWidth = PB_W; Mode.VisScreenHeight = PB_H; Mode.ScreenStride = PB_STRIDE;
	Mode.NumberOfPlanes = 1; Mode.BitsPerPlane = 16; Mode.Frequency = 60; Mode.XMillimeter = 230; Mode.YMillimeter = 172;
	Mode.NumberRedBits = Mode.NumberGreenBits = Mode.NumberBlueBits = 5;
	Mode.RedMask = 0x7c00; Mode.GreenMask = 0x03e0; Mode.BlueMask = 0x001f;
	Mode.AttributeFlags = VIDEO_MODE_GRAPHICS | VIDEO_MODE_COLOR;
	return NO_ERROR;
}
static BOOLEAN Initialize(PVOID Ext) {
	PEXT e = Ext; ULONG i;
	for (i = 0; i < SIZE / 4; i++) ((volatile ULONG *)PB_VRAM)[i] = 0;
	if (e->Setup) {
		KeCancelTimer(&e->Timer);
		RtlZeroMemory(e->Old, SIZE); RtlZeroMemory(e->Shadow, SIZE);
		Tick(NULL, e, NULL, NULL);
	}
	return TRUE;
}
static VP_STATUS Io(PEXT e, PVIDEO_REQUEST_PACKET p) {
	switch (p->IoControlCode) {
	case IOCTL_VIDEO_MAP_VIDEO_MEMORY: {
		PVIDEO_MEMORY_INFORMATION m = p->OutputBuffer;
		if (p->OutputBufferLength < sizeof *m || p->InputBufferLength < sizeof(VIDEO_MEMORY)) return ERROR_INSUFFICIENT_BUFFER;
		p->StatusBlock->Information = sizeof *m;
		m->VideoRamLength = SIZE;
		m->VideoRamBase = e->Setup ? (PVOID)e->Shadow : (PVOID)PB_VRAM;
		m->FrameBufferBase = m->VideoRamBase; m->FrameBufferLength = SIZE;
		return NO_ERROR; }
	case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
		return NO_ERROR;
	case IOCTL_VIDEO_QUERY_CURRENT_MODE: case IOCTL_VIDEO_QUERY_AVAIL_MODES:
		if (p->OutputBufferLength < sizeof Mode) return ERROR_INSUFFICIENT_BUFFER;
		p->StatusBlock->Information = sizeof Mode; *(PVIDEO_MODE_INFORMATION)p->OutputBuffer = Mode;
		return NO_ERROR;
	case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES: {
		PVIDEO_NUM_MODES n = p->OutputBuffer;
		if (p->OutputBufferLength < sizeof *n) return ERROR_INSUFFICIENT_BUFFER;
		p->StatusBlock->Information = sizeof *n; n->NumModes = 1; n->ModeInformationLength = sizeof Mode;
		return NO_ERROR; }
	case IOCTL_VIDEO_SET_CURRENT_MODE:
		if (((PVIDEO_MODE)p->InputBuffer)->RequestedMode != 0) return ERROR_INVALID_PARAMETER;
		if (!e->Setup) HalSerialPrint("pbvideo: graphics on\n");
		return NO_ERROR;
	case IOCTL_VIDEO_RESET_DEVICE: return NO_ERROR;
	}
	HalSerialPrint("pbvideo: unknown ioctl\n");
	return ERROR_INVALID_FUNCTION;
}
static BOOLEAN StartIo(PVOID Ext, PVIDEO_REQUEST_PACKET p) {
	p->StatusBlock->Information = 0;
	p->StatusBlock->Status = Io(Ext, p);
	return TRUE;
}
ULONG DriverEntry(PVOID Driver, PVOID Path) {
	VIDEO_HW_INITIALIZATION_DATA d;
	RtlZeroMemory(&d, sizeof d);
	d.HwInitDataSize = sizeof d;
	d.HwFindAdapter = FindAdapter; d.HwInitialize = Initialize; d.HwStartIO = StartIo;
	d.HwDeviceExtensionSize = sizeof(EXT);
	d.AdapterInterfaceType = VMEBus;	// videoprt refuses Internal; the HAL treats VMEBus like it
	return VideoPortInitialize(Driver, Path, &d, NULL);
}
