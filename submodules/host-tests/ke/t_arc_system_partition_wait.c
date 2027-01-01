/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A RAM disk boot waits for the disk the loader named as system partition before going on without it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/iomgr/ioarcname.c"
#include <hostrt.h>

/* One MBR disk with one partition, which its bus reports from a given attempt on */
#define DISK_SIGNATURE 0x12345678
static ULONG ArrivesAt, Enumerations;
static ULONG Sector[512 / sizeof(ULONG)];
static UNICODE_STRING Links[4];
static ULONG LinkCount;

static DEVICE_NODE RootNode;
PDEVICE_NODE IopRootDeviceNode = &RootNode;
BOOLEAN IoRemoteBootClient;
static DEVICE_OBJECT DiskDevice;
static FILE_OBJECT DiskFile;
static CONFIGURATION_INFORMATION Configuration;
static NTSTATUS RequestStatus;
static IO_STACK_LOCATION Stack[2];
static IRP Request;

PCONFIGURATION_INFORMATION NTAPI IoGetConfigurationInformation(VOID)
{
    Configuration.DiskCount = HostDelayCalls >= ArrivesAt;
    return &Configuration;
}

NTSTATUS NTAPI PiPerformSyncDeviceAction(PDEVICE_OBJECT DeviceObject, DEVICE_ACTION Action)
{
    HOST_CHECK(Action == PiActionEnumDeviceTree);
    Enumerations++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING Name, ACCESS_MASK Access, PFILE_OBJECT *File, PDEVICE_OBJECT *Device)
{
    UNICODE_STRING Disk = RTL_CONSTANT_STRING(L"\\Device\\Harddisk0\\Partition0");

    HOST_CHECK(RtlEqualUnicodeString(Name, &Disk, TRUE));
    *File = &DiskFile;
    *Device = &DiskDevice;
    return STATUS_SUCCESS;
}

/* A request is answered when it is built and its status given when it is sent */
PIRP NTAPI IoBuildDeviceIoControlRequest(ULONG Code, PDEVICE_OBJECT Device, PVOID Input, ULONG InputLength, PVOID Output,
                                         ULONG OutputLength, BOOLEAN Internal, PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    PDRIVE_LAYOUT_INFORMATION_EX Layout = Output;

    RequestStatus = STATUS_SUCCESS;
    switch (Code)
    {
        case IOCTL_DISK_GET_DISK_ATTRIBUTES:
            RtlZeroMemory(Output, OutputLength);
            break;
        case IOCTL_DISK_SET_DISK_ATTRIBUTES:
            break;
        case IOCTL_DISK_GET_DRIVE_GEOMETRY:
            ((PDISK_GEOMETRY)Output)->BytesPerSector = sizeof(Sector);
            break;
        case IOCTL_DISK_GET_DRIVE_LAYOUT_EX:
            Layout->PartitionStyle = PARTITION_STYLE_MBR;
            Layout->Mbr.Signature = DISK_SIGNATURE;
            Layout->PartitionCount = 1;
            Layout->PartitionEntry[0].PartitionStyle = PARTITION_STYLE_MBR;
            Layout->PartitionEntry[0].PartitionNumber = 1;
            Layout->PartitionEntry[0].Mbr.PartitionType = PARTITION_IFS;
            break;
        default:
            HostFail("device control %#x", Code);
    }
    return &Request;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset,
                                        PKEVENT Event, PIO_STATUS_BLOCK IoStatus)
{
    HOST_CHECK(Major == IRP_MJ_READ && Offset->QuadPart == 0 && Length == sizeof(Sector));
    RtlCopyMemory(Buffer, Sector, sizeof(Sector));
    RequestStatus = STATUS_SUCCESS;
    Request.CurrentLocation = 2;
    Request.Tail.Overlay.CurrentStackLocation = &Stack[1];
    return &Request;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp) { return RequestStatus; }

NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING Link, PUNICODE_STRING Device)
{
    PWCHAR Buffer;

    if (LinkCount == RTL_NUMBER_OF(Links))
        HostFail("more than %u ARC names", LinkCount);
    Buffer = ExAllocatePoolZero(PagedPool, Link->Length + sizeof(WCHAR), TAG_IO);
    RtlCopyMemory(Buffer, Link->Buffer, Link->Length);
    RtlInitUnicodeString(&Links[LinkCount++], Buffer);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwOpenSymbolicLinkObject(PHANDLE Link, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    ULONG Index;

    for (Index = 0; Index < LinkCount; Index++)
    {
        if (RtlEqualUnicodeString(&Links[Index], Attributes->ObjectName, TRUE))
        {
            *Link = &Links[Index];
            return STATUS_SUCCESS;
        }
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

static VOID Run(PCSTR Name, PCHAR Boot, PCHAR Hal, PCHAR DiskName, ULONG Arrival, ULONG Attempts)
{
    ARC_DISK_INFORMATION Information;
    ARC_DISK_SIGNATURE Disk = { .Signature = DISK_SIGNATURE, .ArcName = DiskName, .ValidPartitionTable = TRUE };
    LOADER_PARAMETER_BLOCK LoaderBlock = { .ArcBootDeviceName = Boot, .ArcHalDeviceName = Hal, .ArcDiskInformation = &Information };

    InitializeListHead(&Information.DiskSignatureListHead);
    InsertTailList(&Information.DiskSignatureListHead, &Disk.ListEntry);
    Sector[0] = 0x55AA0001;
    Disk.CheckSum = 0 - Sector[0];
    RtlZeroMemory(&IoArcBootDeviceName, sizeof(IoArcBootDeviceName));
    RtlZeroMemory(&IoArcHalDeviceName, sizeof(IoArcHalDeviceName));
    ArrivesAt = Arrival;
    HostDelayCalls = Enumerations = 0;

    HOST_CHECK(IopCreateArcNames(&LoaderBlock) == STATUS_SUCCESS);
    HOST_CHECK_MSG(HostDelayCalls + 1 == Attempts, "%s: %u attempts, expected %u", Name, HostDelayCalls + 1, Attempts);
    HOST_CHECK_MSG(Enumerations == HostDelayCalls, "%s: %u enumerations after %u waits", Name, Enumerations, HostDelayCalls);
    while (LinkCount != 0)
        ExFreePoolWithTag(Links[--LinkCount].Buffer, TAG_IO);
}

int main(void)
{
    Run("RAM disk boot, system disk arrives at the 4th attempt", "ramdisk(0)", "multi(0)disk(0)rdisk(0)partition(1)",
        "multi(0)disk(0)rdisk(0)", 3, 4);
    Run("RAM disk boot, system disk never arrives", "ramdisk(0)", "multi(0)disk(0)rdisk(0)partition(1)",
        "multi(0)disk(0)rdisk(0)", 1000, IOP_BOOT_DEVICE_WAIT_ATTEMPTS + 1);
    Run("RAM disk boot, the loader saw no such disk", "ramdisk(0)", "multi(0)disk(0)rdisk(0)partition(1)", "cdrom(0)", 1000, 1);
    Run("RAM disk boot, the RAM disk is the system partition", "ramdisk(0)", "ramdisk(0)", "multi(0)disk(0)rdisk(0)", 1000, 1);
    Run("disk boot, boot disk arrives at the 3rd attempt", "multi(0)disk(0)rdisk(0)partition(2)",
        "multi(0)disk(0)rdisk(0)partition(1)", "multi(0)disk(0)rdisk(0)", 2, 3);
    return HOST_CHECK_DONE();
}
