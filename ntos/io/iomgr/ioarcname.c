/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Giving the loader's ARC names an NT name to point at
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#include <ntddcdrm.h>
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

ANSI_STRING IoArcBootDeviceName;
ANSI_STRING IoArcHalDeviceName;
PCHAR IoLoaderArcBootDeviceName = NULL;

/* PRIVATE DATA ***************************************************************/

#define IOP_BOOT_DEVICE_WAIT_ATTEMPTS   50
#define IOP_BOOT_DEVICE_WAIT_MS         200

/* How many links may stand between a firmware name and its device */
#define IOP_DEVICE_LINK_DEPTH           8
#define IOP_DEVICE_NAME_BYTES           (512 * sizeof(WCHAR))

static const UNICODE_STRING IopArcNamePrefix =
    RTL_CONSTANT_STRING(L"\\ArcName\\");

/* PRIVATE FUNCTIONS **********************************************************/

NTSTATUS
IopCreateArcName(
    _In_ PUNICODE_STRING ArcName,
    _In_ PUNICODE_STRING DeviceName)
{
    UNICODE_STRING FullName;
    NTSTATUS Status;
    PWCHAR Buffer;
    USHORT Length;

    PAGED_CODE();

    Length = IopArcNamePrefix.Length + ArcName->Length + sizeof(WCHAR);

    Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_IO);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    FullName.Buffer = Buffer;
    FullName.Length = 0;
    FullName.MaximumLength = Length;

    RtlAppendUnicodeStringToString(&FullName,
                                   (PUNICODE_STRING)&IopArcNamePrefix);
    RtlAppendUnicodeStringToString(&FullName, ArcName);

    Status = IoCreateSymbolicLink(&FullName, DeviceName);

    ExFreePoolWithTag(Buffer, TAG_IO);

    return Status;
}

BOOLEAN
IopVerifyDiskSignature(
    _In_ PDRIVE_LAYOUT_INFORMATION_EX DriveLayout,
    _In_ PARC_DISK_SIGNATURE ArcDiskSignature,
    _Out_ PULONG Signature)
{
    ULONG Index;

    *Signature = 0;

    if (DriveLayout->PartitionStyle == PARTITION_STYLE_MBR)
    {
        if (DriveLayout->Mbr.Signature != ArcDiskSignature->Signature)
        {
            return FALSE;
        }

        *Signature = DriveLayout->Mbr.Signature;

        if (!ArcDiskSignature->ValidPartitionTable) return TRUE;

        for (Index = 0; Index < DriveLayout->PartitionCount; Index++)
        {
            if (DriveLayout->PartitionEntry[Index].Mbr.PartitionType != 0)
            {
                return TRUE;
            }
        }

        return TRUE;
    }

    if (DriveLayout->PartitionStyle != PARTITION_STYLE_GPT) return FALSE;
    if (!ArcDiskSignature->IsGpt) return FALSE;

    return RtlCompareMemory(&DriveLayout->Gpt.DiskId,
                            ArcDiskSignature->GptSignature,
                            sizeof(GUID)) == sizeof(GUID);
}

static
NTSTATUS
IopArcWaitIrp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PKEVENT Event,
    _In_ PIO_STATUS_BLOCK IoStatusBlock)
{
    NTSTATUS Status;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock->Status;
    }

    return Status;
}

static
NTSTATUS
IopArcDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG IoControlCode,
    _Out_writes_bytes_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    IO_STATUS_BLOCK IoStatusBlock;
    KEVENT Event;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    Irp = IoBuildDeviceIoControlRequest(IoControlCode,
                                        DeviceObject,
                                        NULL,
                                        0,
                                        Output,
                                        OutputLength,
                                        FALSE,
                                        &Event,
                                        &IoStatusBlock);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    return IopArcWaitIrp(DeviceObject, Irp, &Event, &IoStatusBlock);
}

/* The disk the system starts from is always online, whatever the policy that keeps the others offline */
static
BOOLEAN
IopArcBringDiskOnline(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    GET_DISK_ATTRIBUTES Current;
    SET_DISK_ATTRIBUTES Change;
    IO_STATUS_BLOCK IoStatusBlock;
    KEVENT Event;
    PIRP Irp;

    PAGED_CODE();

    if (!NT_SUCCESS(IopArcDeviceControl(DeviceObject,
                                        IOCTL_DISK_GET_DISK_ATTRIBUTES,
                                        &Current,
                                        sizeof(Current))) ||
        (Current.Attributes & (DISK_ATTRIBUTE_OFFLINE | DISK_ATTRIBUTE_READ_ONLY)) == 0)
    {
        return FALSE;
    }

    RtlZeroMemory(&Change, sizeof(Change));
    Change.Version = sizeof(Change);
    Change.AttributesMask = DISK_ATTRIBUTE_OFFLINE | DISK_ATTRIBUTE_READ_ONLY;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IOCTL_DISK_SET_DISK_ATTRIBUTES,
                                        DeviceObject,
                                        &Change,
                                        sizeof(Change),
                                        NULL,
                                        0,
                                        FALSE,
                                        &Event,
                                        &IoStatusBlock);
    if (Irp == NULL) return FALSE;

    return NT_SUCCESS(IopArcWaitIrp(DeviceObject, Irp, &Event, &IoStatusBlock));
}

/* Reads Length bytes at ByteOffset, rounded up to whole sectors of the device */
static
PULONG
IopArcReadBytes(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG GeometryIoControlCode,
    _In_ ULONGLONG ByteOffset,
    _In_ ULONG Length)
{
    IO_STATUS_BLOCK IoStatusBlock;
    LARGE_INTEGER Offset;
    DISK_GEOMETRY Geometry;
    ULONG ReadLength;
    NTSTATUS Status;
    PVOID Buffer;
    KEVENT Event;
    PIRP Irp;

    Status = IopArcDeviceControl(DeviceObject,
                                 GeometryIoControlCode,
                                 &Geometry,
                                 sizeof(Geometry));
    if (!NT_SUCCESS(Status) || Geometry.BytesPerSector == 0) return NULL;

    ReadLength = ROUND_UP(Length, Geometry.BytesPerSector);

    Buffer = ExAllocatePoolZero(NonPagedPool, ReadLength, TAG_IO);
    if (Buffer == NULL) return NULL;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Offset.QuadPart = (LONGLONG)ByteOffset;

    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_READ,
                                       DeviceObject,
                                       Buffer,
                                       ReadLength,
                                       &Offset,
                                       &Event,
                                       &IoStatusBlock);
    if (Irp == NULL)
    {
        ExFreePoolWithTag(Buffer, TAG_IO);
        return NULL;
    }

    IoGetNextIrpStackLocation(Irp)->Flags |= SL_OVERRIDE_VERIFY_VOLUME;

    Status = IopArcWaitIrp(DeviceObject, Irp, &Event, &IoStatusBlock);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_IO);
        return NULL;
    }

    return Buffer;
}

static
PDRIVE_LAYOUT_INFORMATION_EX
IopArcGetDriveLayout(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PDRIVE_LAYOUT_INFORMATION_EX Layout;
    ULONG Size;
    NTSTATUS Status;

    for (Size = PAGE_SIZE; Size <= 16 * PAGE_SIZE; Size *= 2)
    {
        Layout = ExAllocatePoolZero(NonPagedPool, Size, TAG_IO);
        if (Layout == NULL) return NULL;

        Status = IopArcDeviceControl(DeviceObject,
                                     IOCTL_DISK_GET_DRIVE_LAYOUT_EX,
                                     Layout,
                                     Size);
        if (NT_SUCCESS(Status)) return Layout;

        ExFreePoolWithTag(Layout, TAG_IO);

        if (Status != STATUS_BUFFER_TOO_SMALL) return NULL;
    }

    return NULL;
}

/* The loader stores the value that brings the sum of the sector's ULONGs to zero */
static
BOOLEAN
IopArcChecksumMatches(
    _In_reads_(Count) PULONG Words,
    _In_ ULONG Count,
    _In_ ULONG CheckSum)
{
    ULONG Sum = CheckSum;
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        Sum += Words[Index];
    }

    return Sum == 0;
}

static
NTSTATUS
IopArcLinkName(
    _In_ PCSTR ArcName,
    _In_ PCWSTR DeviceName)
{
    UNICODE_STRING UnicodeArcName;
    UNICODE_STRING UnicodeDeviceName;
    ANSI_STRING AnsiArcName;
    NTSTATUS Status;

    RtlInitAnsiString(&AnsiArcName, ArcName);
    Status = RtlAnsiStringToUnicodeString(&UnicodeArcName, &AnsiArcName, TRUE);
    if (!NT_SUCCESS(Status)) return Status;

    RtlInitUnicodeString(&UnicodeDeviceName, DeviceName);
    Status = IopCreateArcName(&UnicodeArcName, &UnicodeDeviceName);

    RtlFreeUnicodeString(&UnicodeArcName);
    return Status;
}

static
VOID
IopArcStoreSystemPartition(
    _In_ PCWSTR PartitionName,
    _In_ PCSTR LoaderPath)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING LinkName, Target, Path;
    WCHAR TargetBuffer[64], PathBuffer[64];
    ANSI_STRING AnsiPath;
    NTSTATUS Status;
    HANDLE Link;

    RtlInitUnicodeString(&LinkName, PartitionName);
    InitializeObjectAttributes(&ObjectAttributes, &LinkName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return;

    RtlInitEmptyUnicodeString(&Target, TargetBuffer, sizeof(TargetBuffer) - sizeof(WCHAR));
    Status = ZwQuerySymbolicLinkObject(Link, &Target, NULL);
    ZwClose(Link);
    if (!NT_SUCCESS(Status)) return;
    TargetBuffer[Target.Length / sizeof(WCHAR)] = UNICODE_NULL;

    RtlInitAnsiString(&AnsiPath, LoaderPath);
    RtlInitEmptyUnicodeString(&Path, PathBuffer, sizeof(PathBuffer) - sizeof(WCHAR));
    Status = RtlAnsiStringToUnicodeString(&Path, &AnsiPath, FALSE);
    if (!NT_SUCCESS(Status)) return;
    PathBuffer[Path.Length / sizeof(WCHAR)] = UNICODE_NULL;

    IopStoreSystemPartitionInformation(&Target, &Path);
}

static
VOID
IopArcLinkDisk(
    _In_ PARC_DISK_SIGNATURE ArcSignature,
    _In_ ULONG Disk,
    _In_ PDRIVE_LAYOUT_INFORMATION_EX Layout,
    _In_opt_ PCSTR LoaderPath)
{
    ANSI_STRING PartitionArcName;
    PPARTITION_INFORMATION_EX Partition;
    CHAR ArcName[256];
    WCHAR DeviceName[64];
    NTSTATUS Status;
    ULONG Index;

    Status = RtlStringCchPrintfW(DeviceName,
                                 RTL_NUMBER_OF(DeviceName),
                                 L"\\Device\\Harddisk%lu\\Partition0",
                                 Disk);
    if (NT_SUCCESS(Status)) IopArcLinkName(ArcSignature->ArcName, DeviceName);

    for (Index = 0; Index < Layout->PartitionCount; Index++)
    {
        Partition = &Layout->PartitionEntry[Index];

        if (Partition->PartitionNumber == 0) continue;

        if (Partition->PartitionStyle == PARTITION_STYLE_MBR &&
            (Partition->Mbr.PartitionType == PARTITION_ENTRY_UNUSED ||
             IsContainerPartition(Partition->Mbr.PartitionType)))
        {
            continue;
        }

        Status = RtlStringCchPrintfA(ArcName,
                                     RTL_NUMBER_OF(ArcName),
                                     "%spartition(%lu)",
                                     ArcSignature->ArcName,
                                     Partition->PartitionNumber);
        if (!NT_SUCCESS(Status)) continue;

        Status = RtlStringCchPrintfW(DeviceName,
                                     RTL_NUMBER_OF(DeviceName),
                                     L"\\Device\\Harddisk%lu\\Partition%lu",
                                     Disk,
                                     Partition->PartitionNumber);
        if (!NT_SUCCESS(Status)) continue;

        Status = IopArcLinkName(ArcName, DeviceName);

        RtlInitAnsiString(&PartitionArcName, ArcName);
        if (LoaderPath != NULL && RtlEqualString(&PartitionArcName, &IoArcHalDeviceName, TRUE))
            IopArcStoreSystemPartition(DeviceName, LoaderPath);
    }
}

static
BOOLEAN
IopArcNameIsPrefixOf(
    _In_ PCSTR ArcName,
    _In_ PANSI_STRING BootName)
{
    ANSI_STRING Prefix;

    RtlInitAnsiString(&Prefix, ArcName);
    return RtlPrefixString(&Prefix, BootName, TRUE);
}

CODE_SEG("INIT")
NTSTATUS
NTAPI
IopCreateArcNamesDisk(
    IN PLOADER_PARAMETER_BLOCK LoaderBlock,
    IN BOOLEAN SingleDisk,
    OUT PBOOLEAN FoundBoot)
{
    PDRIVE_LAYOUT_INFORMATION_EX Layout;
    PARC_DISK_SIGNATURE ArcSignature;
    PCONFIGURATION_INFORMATION Config;
    GET_DISK_ATTRIBUTES Attributes;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    UNICODE_STRING DeviceName;
    WCHAR DeviceBuffer[64];
    PLIST_ENTRY ListHead;
    PLIST_ENTRY Entry;
    PBOOLEAN Bound;
    BOOLEAN Offline;
    ULONG Signature;
    NTSTATUS Status;
    PULONG Sector;
    ULONG Disk;
    ULONG Count;
    ULONG Index;
    ULONG Step;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(SingleDisk);

    *FoundBoot = FALSE;

    if (LoaderBlock->ArcDiskInformation == NULL) return STATUS_SUCCESS;

    Config = IoGetConfigurationInformation();
    ListHead = &LoaderBlock->ArcDiskInformation->DiskSignatureListHead;

    Count = 0;
    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink) Count++;
    if (Count == 0) return STATUS_SUCCESS;

    Bound = ExAllocatePoolZero(PagedPool, Count * sizeof(BOOLEAN), TAG_IO);
    if (Bound == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    for (Step = 0; Step < 2 * Config->DiskCount; Step++)
    {
        Disk = Step % Config->DiskCount;

        Status = RtlStringCchPrintfW(DeviceBuffer,
                                     RTL_NUMBER_OF(DeviceBuffer),
                                     L"\\Device\\Harddisk%lu\\Partition0",
                                     Disk);
        if (!NT_SUCCESS(Status)) continue;

        RtlInitUnicodeString(&DeviceName, DeviceBuffer);

        Status = IoGetDeviceObjectPointer(&DeviceName,
                                          FILE_READ_ATTRIBUTES,
                                          &FileObject,
                                          &DeviceObject);
        if (!NT_SUCCESS(Status)) continue;

        Offline = NT_SUCCESS(IopArcDeviceControl(DeviceObject,
                                                 IOCTL_DISK_GET_DISK_ATTRIBUTES,
                                                 &Attributes,
                                                 sizeof(Attributes))) &&
                  (Attributes.Attributes & DISK_ATTRIBUTE_OFFLINE);
        if (Offline != (Step >= Config->DiskCount))
        {
            ObDereferenceObject(FileObject);
            continue;
        }

        Layout = IopArcGetDriveLayout(DeviceObject);
        Sector = IopArcReadBytes(DeviceObject, IOCTL_DISK_GET_DRIVE_GEOMETRY, 0, 512);

        for (Entry = ListHead->Flink, Index = 0;
             Layout != NULL && Sector != NULL && Entry != ListHead;
             Entry = Entry->Flink, Index++)
        {
            ArcSignature = CONTAINING_RECORD(Entry, ARC_DISK_SIGNATURE, ListEntry);

            ASSERT(Index < Count);
            if (Bound[Index]) continue;
            if (ArcSignature->ArcName == NULL) continue;
            if (!IopVerifyDiskSignature(Layout, ArcSignature, &Signature)) continue;

            /* Disks the loader saw without a signature are told apart by their first sector */
            if (!ArcSignature->IsGpt &&
                !IopArcChecksumMatches(Sector, 512 / sizeof(ULONG), ArcSignature->CheckSum))
            {
                continue;
            }

            Bound[Index] = TRUE;
            IopArcLinkDisk(ArcSignature, Disk, Layout, LoaderBlock->NtHalPathName);

            if (IopArcNameIsPrefixOf(ArcSignature->ArcName, &IoArcBootDeviceName))
            {
                *FoundBoot = TRUE;

                /* Its partitions have to exist before the boot partition is opened */
                if (IopArcBringDiskOnline(DeviceObject))
                    PiPerformSyncDeviceAction(IopRootDeviceNode->PhysicalDeviceObject, PiActionEnumDeviceTree);
            }

            break;
        }

        if (Sector != NULL) ExFreePoolWithTag(Sector, TAG_IO);
        if (Layout != NULL) ExFreePoolWithTag(Layout, TAG_IO);
        ObDereferenceObject(FileObject);
    }

    ExFreePoolWithTag(Bound, TAG_IO);
    return STATUS_SUCCESS;
}

CODE_SEG("INIT")
NTSTATUS
NTAPI
IopCreateArcNamesCd(
    IN PLOADER_PARAMETER_BLOCK LoaderBlock,
    IN BOOLEAN SingleDisk,
    OUT PBOOLEAN FoundBoot)
{
    PARC_DISK_SIGNATURE ArcSignature;
    PCONFIGURATION_INFORMATION Config;
    PDEVICE_OBJECT DeviceObject;
    PFILE_OBJECT FileObject;
    UNICODE_STRING DeviceName;
    WCHAR DeviceBuffer[64];
    PLIST_ENTRY ListHead;
    PLIST_ENTRY Entry;
    NTSTATUS Status;
    PULONG Sector;
    ULONG Drive;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(SingleDisk);

    *FoundBoot = FALSE;

    if (LoaderBlock->ArcDiskInformation == NULL) return STATUS_SUCCESS;

    Config = IoGetConfigurationInformation();
    ListHead = &LoaderBlock->ArcDiskInformation->DiskSignatureListHead;

    for (Drive = 0; Drive < Config->CdRomCount; Drive++)
    {
        Status = RtlStringCchPrintfW(DeviceBuffer,
                                     RTL_NUMBER_OF(DeviceBuffer),
                                     L"\\Device\\CdRom%lu",
                                     Drive);
        if (!NT_SUCCESS(Status)) continue;

        RtlInitUnicodeString(&DeviceName, DeviceBuffer);

        Status = IoGetDeviceObjectPointer(&DeviceName,
                                          FILE_READ_ATTRIBUTES,
                                          &FileObject,
                                          &DeviceObject);
        if (!NT_SUCCESS(Status)) continue;

        /* The loader sums the 2048-byte sector 16, where the volume descriptors start */
        Sector = IopArcReadBytes(DeviceObject, IOCTL_CDROM_GET_DRIVE_GEOMETRY, 16 * 2048, 2048);

        for (Entry = ListHead->Flink;
             Sector != NULL && Entry != ListHead;
             Entry = Entry->Flink)
        {
            ArcSignature = CONTAINING_RECORD(Entry, ARC_DISK_SIGNATURE, ListEntry);

            if (ArcSignature->ArcName == NULL) continue;
            if (strstr(ArcSignature->ArcName, "cdrom(") == NULL) continue;
            if (!IopArcChecksumMatches(Sector, 2048 / sizeof(ULONG), ArcSignature->CheckSum)) continue;

            IopArcLinkName(ArcSignature->ArcName, DeviceBuffer);

            if (IopArcNameIsPrefixOf(ArcSignature->ArcName, &IoArcBootDeviceName))
                *FoundBoot = TRUE;

            break;
        }

        if (Sector != NULL) ExFreePoolWithTag(Sector, TAG_IO);
        ObDereferenceObject(FileObject);
    }

    return STATUS_SUCCESS;
}

CODE_SEG("INIT")
static
BOOLEAN
IopArcBootDeviceMayArriveLate(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PCSTR Name = LoaderBlock->ArcBootDeviceName;

    return (BOOLEAN)(Name != NULL &&
                     !IoRemoteBootClient &&
                     _strnicmp(Name, "ramdisk(", 8) != 0 &&
                     strstr(Name, "net(") == NULL);
}

/* A RAM disk boot loads the drivers of the disk that holds its image, which can report that disk late */
CODE_SEG("INIT")
static
BOOLEAN
IopArcSystemDeviceMayArriveLate(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    PARC_DISK_SIGNATURE ArcSignature;
    PLIST_ENTRY ListHead;
    PLIST_ENTRY Entry;

    if (LoaderBlock->ArcBootDeviceName == NULL ||
        _strnicmp(LoaderBlock->ArcBootDeviceName, "ramdisk(", 8) != 0 ||
        IoArcHalDeviceName.Length == 0 ||
        _strnicmp(IoArcHalDeviceName.Buffer, "ramdisk(", 8) == 0 ||
        LoaderBlock->ArcDiskInformation == NULL)
    {
        return FALSE;
    }

    ListHead = &LoaderBlock->ArcDiskInformation->DiskSignatureListHead;
    for (Entry = ListHead->Flink; Entry != ListHead; Entry = Entry->Flink)
    {
        ArcSignature = CONTAINING_RECORD(Entry, ARC_DISK_SIGNATURE, ListEntry);
        if (ArcSignature->ArcName != NULL && IopArcNameIsPrefixOf(ArcSignature->ArcName, &IoArcHalDeviceName))
            return TRUE;
    }

    return FALSE;
}

CODE_SEG("INIT")
static
BOOLEAN
IopArcNameExists(
    _In_ PANSI_STRING ArcName)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING LinkName;
    CHAR Buffer[256];
    ANSI_STRING Name;
    HANDLE Link;
    NTSTATUS Status;

    if (!NT_SUCCESS(RtlStringCbPrintfA(Buffer, sizeof(Buffer), "\\ArcName\\%.*s", ArcName->Length, ArcName->Buffer)))
        return FALSE;

    RtlInitAnsiString(&Name, Buffer);
    if (!NT_SUCCESS(RtlAnsiStringToUnicodeString(&LinkName, &Name, TRUE)))
        return FALSE;

    InitializeObjectAttributes(&ObjectAttributes, &LinkName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    Status = ZwOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    RtlFreeUnicodeString(&LinkName);
    if (!NT_SUCCESS(Status))
        return FALSE;

    ZwClose(Link);
    return TRUE;
}

CODE_SEG("INIT")
NTSTATUS
NTAPI
IopCreateArcNames(
    IN PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    BOOLEAN FoundBoot = FALSE;
    BOOLEAN FoundSystem = TRUE;
    BOOLEAN WaitSystem;
    LARGE_INTEGER Delay;
    NTSTATUS Status;
    ULONG Attempt;

    PAGED_CODE();
    ASSERT(LoaderBlock != NULL);

    if (LoaderBlock->ArcBootDeviceName != NULL)
    {
        RtlInitAnsiString(&IoArcBootDeviceName,
                          LoaderBlock->ArcBootDeviceName);
    }

    if (LoaderBlock->ArcHalDeviceName != NULL)
    {
        RtlInitAnsiString(&IoArcHalDeviceName,
                          LoaderBlock->ArcHalDeviceName);
    }

    DPRINT("I/O: the loader named boot device %Z, hal device %Z, remote boot %u\n",
            &IoArcBootDeviceName,
            &IoArcHalDeviceName,
            IoRemoteBootClient);

    /* TODO: ARC names for ramdisk and network boot devices */
    if (LoaderBlock->ArcBootDeviceName != NULL &&
        _strnicmp(LoaderBlock->ArcBootDeviceName, "ramdisk(", 8) == 0)
    {
        DPRINT1("I/O: the boot device is a RAM disk, for which no ARC name is built here\n");
    }

    WaitSystem = IopArcSystemDeviceMayArriveLate(LoaderBlock);

    for (Attempt = 0; ; Attempt++)
    {
        Status = IopCreateArcNamesDisk(LoaderBlock, FALSE, &FoundBoot);
        if (!NT_SUCCESS(Status)) return Status;

        DPRINT("I/O: attempt %lu, the disks %s the boot device\n",
                Attempt,
                FoundBoot ? "answered to" : "did not answer to");

        if (!FoundBoot)
        {
            Status = IopCreateArcNamesCd(LoaderBlock, FALSE, &FoundBoot);
            if (!NT_SUCCESS(Status)) return Status;

            DPRINT("I/O: attempt %lu, the CD drives %s the boot device\n",
                    Attempt,
                    FoundBoot ? "answered to" : "did not answer to");
        }

        if (WaitSystem)
            FoundSystem = IopArcNameExists(&IoArcHalDeviceName);

        if (((FoundBoot || !IopArcBootDeviceMayArriveLate(LoaderBlock)) && FoundSystem) ||
            Attempt == IOP_BOOT_DEVICE_WAIT_ATTEMPTS)
        {
            break;
        }

        /* A bus can report the boot disk after the boot drivers' enumeration drained, a USB hub after its port debounce */
        Delay.QuadPart = -(LONGLONG)IOP_BOOT_DEVICE_WAIT_MS * 10000;
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
        PiPerformSyncDeviceAction(IopRootDeviceNode->PhysicalDeviceObject, PiActionEnumDeviceTree);
    }

    ASSERT(Attempt <= IOP_BOOT_DEVICE_WAIT_ATTEMPTS);

    if (!FoundBoot)
    {
        DPRINT1("I/O: no device answered to the ARC boot name %Z\n", &IoArcBootDeviceName);
    }
    else if (Attempt != 0)
    {
        DPRINT("I/O: the boot device %Z answered after %lu ms\n",
                &IoArcBootDeviceName,
                Attempt * IOP_BOOT_DEVICE_WAIT_MS);
    }

    if (!FoundSystem)
    {
        DPRINT1("I/O: no device answered to the ARC system partition name %Z\n", &IoArcHalDeviceName);
    }

    return STATUS_SUCCESS;
}

CODE_SEG("INIT")
VOID
IopMarkBootPartition(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatusBlock;
    UNICODE_STRING DeviceName;
    PFILE_OBJECT FileObject;
    CHAR ArcName[256];
    ANSI_STRING AnsiName;
    NTSTATUS Status;
    HANDLE Handle;

    PAGED_CODE();

    if (LoaderBlock->ArcBootDeviceName == NULL) return;

    Status = RtlStringCchPrintfA(ArcName,
                                 RTL_NUMBER_OF(ArcName),
                                 "\\ArcName\\%s",
                                 LoaderBlock->ArcBootDeviceName);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(INACCESSIBLE_BOOT_DEVICE, (ULONG_PTR)LoaderBlock->ArcBootDeviceName, Status, 0, 0);

    RtlInitAnsiString(&AnsiName, ArcName);
    Status = RtlAnsiStringToUnicodeString(&DeviceName, &AnsiName, TRUE);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(INACCESSIBLE_BOOT_DEVICE, (ULONG_PTR)LoaderBlock->ArcBootDeviceName, Status, 0, 0);

    InitializeObjectAttributes(&ObjectAttributes,
                               &DeviceName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenFile(&Handle,
                        FILE_READ_ATTRIBUTES,
                        &ObjectAttributes,
                        &IoStatusBlock,
                        FILE_SHARE_READ | FILE_SHARE_WRITE,
                        0);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(INACCESSIBLE_BOOT_DEVICE, (ULONG_PTR)&DeviceName, Status, 0, 0);

    Status = ObReferenceObjectByHandle(Handle,
                                       0,
                                       IoFileObjectType,
                                       KernelMode,
                                       (PVOID *)&FileObject,
                                       NULL);
    if (!NT_SUCCESS(Status))
        KeBugCheckEx(INACCESSIBLE_BOOT_DEVICE, (ULONG_PTR)&DeviceName, Status, 0, 0);

    InterlockedOr((PLONG)&FileObject->DeviceObject->Flags, DO_SYSTEM_BOOT_PARTITION);

    Status = IopAnnounceBootDevice(FileObject->DeviceObject);
    if (!NT_SUCCESS(Status))
        DPRINT1("I/O: the drivers of the boot device did not take the boot path (%lx)\n", Status);

    if (!IoInitializeDedicatedCrashDump(FileObject))
        IoInitializeBootPageFileCrashDump(&DeviceName);

    ObDereferenceObject(FileObject);
    ZwClose(Handle);
    RtlFreeUnicodeString(&DeviceName);
}

/* The device a firmware name stands for, as the name of a device object */
CODE_SEG("INIT")
static
NTSTATUS
IopArcQueryDeviceName(
    _In_ PUNICODE_STRING ArcLinkName,
    _Out_ PANSI_STRING NtDeviceName)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Target;
    HANDLE Handle;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes,
                               ArcLinkName,
                               OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                               NULL,
                               NULL);

    Status = ZwOpenSymbolicLinkObject(&Handle, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Target.Length = 0;
    Target.MaximumLength = MAXUSHORT - 1;
    Target.Buffer = ExAllocatePoolZero(PagedPool, Target.MaximumLength, TAG_IO);
    if (Target.Buffer == NULL)
    {
        ZwClose(Handle);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ZwQuerySymbolicLinkObject(Handle, &Target, NULL);
    ZwClose(Handle);

    if (NT_SUCCESS(Status))
    {
        Status = RtlUnicodeStringToAnsiString(NtDeviceName, &Target, TRUE);
    }

    ExFreePoolWithTag(Target.Buffer, TAG_IO);
    return Status;
}

/* Follows the links a name stands for down to the device, in the name's own buffer */
CODE_SEG("INIT")
static
VOID
IopFollowDeviceLinks(
    _Inout_ PUNICODE_STRING Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Handle;
    NTSTATUS Status;
    ULONG Depth;

    PAGED_CODE();

    for (Depth = 0; Depth < IOP_DEVICE_LINK_DEPTH; Depth++)
    {
        InitializeObjectAttributes(&ObjectAttributes, Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = ZwOpenSymbolicLinkObject(&Handle, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
        if (!NT_SUCCESS(Status)) return;

        Status = ZwQuerySymbolicLinkObject(Handle, Name, NULL);
        ZwClose(Handle);
        if (!NT_SUCCESS(Status)) return;

        ASSERT(Name->Length != 0);
        ASSERT(Name->Length <= Name->MaximumLength);
    }
}

CODE_SEG("INIT")
static
NTSTATUS
IopReplaceSymbolicLink(
    _In_ PUNICODE_STRING LinkName,
    _In_ PUNICODE_STRING TargetName)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE Handle;

    PAGED_CODE();

    InitializeObjectAttributes(&ObjectAttributes, LinkName, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenSymbolicLinkObject(&Handle, DELETE, &ObjectAttributes)))
    {
        ZwMakeTemporaryObject(Handle);
        ZwClose(Handle);
    }

    return IoCreateSymbolicLink(LinkName, TargetName);
}

/*
 * The system directory is named through the volume itself. The directory of a
 * disk lets only the system and its administrators through, and a service that
 * holds no right to bypass that has to reach its own files.
 */
CODE_SEG("INIT")
NTSTATUS
NTAPI
IopReassignSystemRoot(
    _In_ PLOADER_PARAMETER_BLOCK LoaderBlock,
    _Out_ PANSI_STRING NtDeviceName)
{
    UNICODE_STRING RootLink = RTL_CONSTANT_STRING(L"\\SystemRoot");
    UNICODE_STRING BootLink = RTL_CONSTANT_STRING(L"\\Device\\BootDevice");
    UNICODE_STRING Target;
    NTSTATUS Status;

    PAGED_CODE();

    RtlInitAnsiString(NtDeviceName, NULL);

    if (LoaderBlock->ArcBootDeviceName == NULL || LoaderBlock->NtBootPathName == NULL)
        return STATUS_INVALID_PARAMETER;

    Target.Length = 0;
    Target.MaximumLength = IOP_DEVICE_NAME_BYTES;
    Target.Buffer = ExAllocatePoolZero(PagedPool, Target.MaximumLength, TAG_IO);
    if (Target.Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = RtlUnicodeStringPrintf(&Target, L"%wZ%hs", &IopArcNamePrefix, LoaderBlock->ArcBootDeviceName);
    if (NT_SUCCESS(Status))
    {
        if (!NT_SUCCESS(IopArcQueryDeviceName(&Target, NtDeviceName)))
            RtlInitAnsiString(NtDeviceName, NULL);

        IopFollowDeviceLinks(&Target);
        Status = IopReplaceSymbolicLink(&BootLink, &Target);
    }

    if (NT_SUCCESS(Status))
        Status = RtlUnicodeStringPrintf(&Target, L"%wZ%hs", &BootLink, LoaderBlock->NtBootPathName);

    if (NT_SUCCESS(Status))
    {
        while (Target.Buffer[Target.Length / sizeof(WCHAR) - 1] == L'\\')
            Target.Length -= sizeof(WCHAR);

        ASSERT(Target.Length >= BootLink.Length);
        Status = IopReplaceSymbolicLink(&RootLink, &Target);
    }

    ExFreePoolWithTag(Target.Buffer, TAG_IO);

    if (!NT_SUCCESS(Status)) RtlFreeAnsiString(NtDeviceName);
    return Status;
}
