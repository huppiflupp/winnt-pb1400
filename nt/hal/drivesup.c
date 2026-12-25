// Disk partitioning related functions.
#include "halp.h"
#include "bugcodes.h"

#include "ntddft.h"
#include "ntdddisk.h"
#include "ntdskreg.h"
#include "stdio.h"
#include "string.h"
// The table is data in the kernel. With dllimport peppc-gcc yields the content of the import slot, that is the address
// of the exported variable, so imported data has to be declared as a pointer to it.
#undef HALDISPATCH
extern __declspec(dllimport) PHAL_DISPATCH KernelHalDispatchTable __asm__("HalDispatchTable");
#define HALDISPATCH KernelHalDispatchTable

ARC_STATUS NvpInitNvram(void);

// The kernel hands out letters disk by disk and gives C: to a drive with removable media (a PC Card slot, even an empty one) if it feels
// like it. Reorder the letters in use: system partition first, then fixed partitions, then CD-ROMs, removable disks last.
typedef struct { CHAR Letter, Rank; CHAR Target[64]; } LETTER;
static LETTER Letters[24];
static void Link(CHAR Letter, PSTRING Target, PUNICODE_STRING u, BOOLEAN Create) {	// \DosDevices\X:
	STRING a; CHAR n[] = "\\DosDevices\\X:"; UNICODE_STRING t;
	n[12] = Letter; RtlInitString(&a, n);
	if (!NT_SUCCESS(RtlAnsiStringToUnicodeString(u, &a, TRUE))) return;
	if (Create) {
		if (NT_SUCCESS(RtlAnsiStringToUnicodeString(&t, Target, TRUE))) { IoCreateSymbolicLink(u, &t); RtlFreeUnicodeString(&t); }
		RtlFreeUnicodeString(u);
	}
}
static void SortLetters(PSTRING SystemDevice, PUCHAR SystemPath) {
	ULONG n = 0, i, k, Order[24]; UNICODE_STRING u; STRING a; BOOLEAN Changed = FALSE; CHAR c;
	for (c = 'C'; c <= 'Z'; c++) {
		OBJECT_ATTRIBUTES o; HANDLE h; WCHAR w[64]; NTSTATUS s; LETTER *l = &Letters[n];
		Link(c, NULL, &u, FALSE);
		InitializeObjectAttributes(&o, &u, OBJ_CASE_INSENSITIVE, NULL, NULL);
		s = ZwOpenSymbolicLinkObject(&h, GENERIC_READ, &o); RtlFreeUnicodeString(&u);
		if (!NT_SUCCESS(s)) continue;
		u.Buffer = w; u.Length = 0; u.MaximumLength = sizeof w - 2;
		s = ZwQuerySymbolicLinkObject(h, &u, NULL); ZwClose(h);
		if (!NT_SUCCESS(s)) continue;
		for (i = 0; i < u.Length / 2; i++) l->Target[i] = (CHAR)w[i];
		l->Target[i] = 0; l->Letter = c; l->Rank = 2; RtlInitString(&a, l->Target);
		if (SystemDevice && RtlEqualString(&a, SystemDevice, TRUE)) l->Rank = 0;
		else if (!strncmp(l->Target, "\\Device\\Harddisk", 16)) {
			PFILE_OBJECT f; PDEVICE_OBJECT d; CHAR p[80];
			l->Rank = 1;
			for (i = 0; l->Target[i] && (i < 16 || l->Target[i] != '\\'); i++) p[i] = l->Target[i];
			strcpy(p + i, "\\Partition0"); RtlInitString(&a, p);
			if (NT_SUCCESS(RtlAnsiStringToUnicodeString(&u, &a, TRUE))) {
				if (NT_SUCCESS(IoGetDeviceObjectPointer(&u, FILE_READ_ATTRIBUTES, &f, &d))) { if (d->Characteristics & FILE_REMOVABLE_MEDIA) l->Rank = 3; ObDereferenceObject(f); }
				RtlFreeUnicodeString(&u);
			}
		}
		n++;
	}
	for (k = 0, c = 0; c < 4; c++) for (i = 0; i < n; i++) if (Letters[i].Rank == c) Order[k++] = i;
	for (i = 0; i < n; i++) if (Order[i] != i) Changed = TRUE;
	if (Changed) for (i = 0; i < n; i++) { Link(Letters[i].Letter, NULL, &u, FALSE); IoDeleteSymbolicLink(&u); RtlFreeUnicodeString(&u); }
	for (i = 0; i < n; i++) {
		LETTER *l = &Letters[Order[i]];
		CHAR m[] = "drive X: ";
		m[6] = Letters[i].Letter; HalSerialPrint(m); HalSerialPrint(l->Target); HalSerialPrint(l->Rank == 3 ? " (removable)\n" : "\n");
		if (!Changed) continue;
		RtlInitString(&a, l->Target); Link(Letters[i].Letter, &a, &u, TRUE);
		if (!l->Rank) SystemPath[0] = Letters[i].Letter;
	}
}

VOID
IoAssignDriveLetters(
    PLOADER_PARAMETER_BLOCK LoaderBlock,
    PSTRING NtDeviceName,
    OUT PUCHAR NtSystemPath,
    OUT PSTRING NtSystemPathString
    )

{
	
	// By this point, we know io is up and running
	// So attempt to init NVRAM here, if it hasn't been already
	NvpInitNvram();
	
	// Just call the kernel implementation
	HalIoAssignDriveLetters(
		LoaderBlock,
		NtDeviceName,
		NtSystemPath,
		NtSystemPathString
	);
	SortLetters(NtDeviceName, NtSystemPath);
}

NTSTATUS
IoReadPartitionTable(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG SectorSize,
    IN BOOLEAN ReturnRecognizedPartitions,
    OUT PDRIVE_LAYOUT_INFORMATION *PartitionBuffer
    )

{
    // Just call the kernel implementation
	
	return HalIoReadPartitionTable(
		DeviceObject,
		SectorSize,
		ReturnRecognizedPartitions,
		PartitionBuffer
	);
}

NTSTATUS
IoSetPartitionInformation(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG SectorSize,
    IN ULONG PartitionNumber,
    IN ULONG PartitionType
    )

{
	// Just call the kernel implementation
	
	return HalIoSetPartitionInformation(
		DeviceObject,
		SectorSize,
		PartitionNumber,
		PartitionType
	);
	
}

NTSTATUS
IoWritePartitionTable(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG SectorSize,
    IN ULONG SectorsPerTrack,
    IN ULONG NumberOfHeads,
    IN PDRIVE_LAYOUT_INFORMATION PartitionBuffer
    )

{
	
	// Just call the kernel implementation
	return HalIoWritePartitionTable(
		DeviceObject,
		SectorSize,
		SectorsPerTrack,
		NumberOfHeads,
		PartitionBuffer
	);
}
