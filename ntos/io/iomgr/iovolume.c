/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Volume parameter blocks, mounting and the file system list
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* GLOBALS ********************************************************************/

LIST_ENTRY IopDiskFileSystemQueueHead;
LIST_ENTRY IopCdRomFileSystemQueueHead;
LIST_ENTRY IopTapeFileSystemQueueHead;
LIST_ENTRY IopNetworkFileSystemQueueHead;
LIST_ENTRY IopFsNotifyChangeQueueHead;
LIST_ENTRY IopFsRegistrationOps;
KSPIN_LOCK IopVpbSpinLock;

/* PRIVATE FUNCTIONS **********************************************************/

CODE_SEG("INIT")
VOID
NTAPI
IoInitVpbImplementation(VOID)
{
    KeInitializeSpinLock(&IopVpbSpinLock);
}

CODE_SEG("INIT")
VOID
NTAPI
IoInitFileSystemImplementation(VOID)
{
    InitializeListHead(&IopDiskFileSystemQueueHead);
    InitializeListHead(&IopCdRomFileSystemQueueHead);
    InitializeListHead(&IopTapeFileSystemQueueHead);
    InitializeListHead(&IopNetworkFileSystemQueueHead);
    InitializeListHead(&IopFsNotifyChangeQueueHead);
    InitializeListHead(&IopFsRegistrationOps);
}

ULONG
NTAPI
IopInterlockedIncrementUlong(
    IN KSPIN_LOCK_QUEUE_NUMBER Queue,
    IN PULONG Ulong)
{
    KIRQL OldIrql;
    ULONG Old;

    UNREFERENCED_PARAMETER(Queue);

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);
    Old = *Ulong;
    (*Ulong)++;
    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    return Old;
}

ULONG
NTAPI
IopInterlockedDecrementUlong(
    IN KSPIN_LOCK_QUEUE_NUMBER Queue,
    IN PULONG Ulong)
{
    KIRQL OldIrql;
    ULONG Old;

    UNREFERENCED_PARAMETER(Queue);

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);
    Old = *Ulong;
    (*Ulong)--;
    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    return Old;
}

NTSTATUS
NTAPI
IopCreateVpb(
    IN PDEVICE_OBJECT DeviceObject)
{
    PEXTENDED_DEVOBJ_EXTENSION Extension = IoGetDevObjExtension(DeviceObject);
    PVPB Vpb;

    Vpb = ExAllocatePoolZero(NonPagedPool, sizeof(VPB), TAG_VPB);
    if (Vpb == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Vpb->Type = IO_TYPE_VPB;
    Vpb->Size = sizeof(VPB);
    Vpb->RealDevice = DeviceObject;

    DeviceObject->Vpb = Vpb;
    Extension->Vpb = Vpb;

    return STATUS_SUCCESS;
}

VOID
NTAPI
IopDereferenceVpbAndFree(
    IN PVPB Vpb)
{
    KIRQL OldIrql;
    BOOLEAN Free = FALSE;

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);

    ASSERT(Vpb->ReferenceCount > 0);
    Vpb->ReferenceCount--;

    if (Vpb->ReferenceCount == 0 &&
        Vpb->RealDevice->Vpb != Vpb &&
        !(Vpb->Flags & VPB_PERSISTENT))
    {
        Free = TRUE;
    }

    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    if (Free) ExFreePoolWithTag(Vpb, TAG_VPB);
}

VOID
NTAPI
IopReleaseStorageVpb(
    IN PDEVICE_OBJECT DeviceObject)
{
    KIRQL OldIrql;
    BOOLEAN Free = FALSE;
    PVPB Vpb;

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);

    Vpb = DeviceObject->Vpb;
    if (Vpb == NULL)
    {
        KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);
        return;
    }

    ASSERT(Vpb->Type == IO_TYPE_VPB);
    ASSERT(Vpb->RealDevice == DeviceObject);

    /* A VPB that nothing mounted or opened goes with its device */
    if (Vpb->ReferenceCount == 0)
    {
        DeviceObject->Vpb = NULL;
        Free = TRUE;
    }
    else
    {
        /* FIXME: a VPB a file system still holds is never freed once its storage device is deleted */
        Vpb->ReferenceCount--;
    }

    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    /* A file system that dismounted may have put a VPB of its own in the device, so the tag is not ours to check */
    if (Free) ExFreePool(Vpb);
}

BOOLEAN
IopReferenceVerifyVpb(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PDEVICE_OBJECT *FileSystemDeviceObject,
    _Out_ PVPB *Vpb)
{
    PVPB LocalVpb;
    KIRQL OldIrql;

    *FileSystemDeviceObject = NULL;
    *Vpb = NULL;

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);

    LocalVpb = DeviceObject->Vpb;

    if (LocalVpb == NULL || !(LocalVpb->Flags & VPB_MOUNTED))
    {
        KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);
        return FALSE;
    }

    LocalVpb->ReferenceCount++;

    *FileSystemDeviceObject = LocalVpb->DeviceObject;
    *Vpb = LocalVpb;

    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    return TRUE;
}

PVPB
NTAPI
IopCheckVpbMounted(
    IN POPEN_PACKET OpenPacket,
    IN PDEVICE_OBJECT DeviceObject,
    IN PUNICODE_STRING RemainingName,
    OUT PNTSTATUS Status)
{
    BOOLEAN AllowRawMount;
    PVPB Vpb = NULL;
    KIRQL OldIrql;

    PAGED_CODE();

    *Status = STATUS_SUCCESS;

    if (DeviceObject->Vpb == NULL) return NULL;

    AllowRawMount = (OpenPacket->Options & IO_NO_PARAMETER_CHECKING) == 0 &&
                    RemainingName->Length == 0 &&
                    OpenPacket->RelatedFileObject == NULL;

    while (TRUE)
    {
        KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);

        if (DeviceObject->Vpb->Flags & VPB_MOUNTED)
        {
            Vpb = DeviceObject->Vpb;
            Vpb->ReferenceCount++;

            KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

            return Vpb;
        }

        KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

        if (RemainingName->Length == 0 &&
            OpenPacket->RelatedFileObject == NULL &&
            (OpenPacket->DeleteOnly ||
             (OpenPacket->CreateOptions & FILE_NO_INTERMEDIATE_BUFFERING)))
        {
            return NULL;
        }

        *Status = IopMountVolume(DeviceObject,
                                 AllowRawMount,
                                 FALSE,
                                 FALSE,
                                 &Vpb);
        if (!NT_SUCCESS(*Status)) return NULL;

        if (Vpb != NULL) return Vpb;
    }
}

NTSTATUS
IopMountInitializeVpb(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Raw)
{
    PVPB Vpb;
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);

    Vpb = DeviceObject->Vpb;
    if (Vpb == NULL)
    {
        KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);
        return STATUS_UNRECOGNIZED_VOLUME;
    }

    Vpb->Flags |= VPB_MOUNTED;
    if (Raw) Vpb->Flags |= VPB_DIRECT_WRITES_ALLOWED;

    /* The file system named its volume device in the VPB while mounting */
    Vpb->ReferenceCount++;

    /* From the volume device the way back to the storage device goes through the same VPB */
    if (Vpb->DeviceObject != NULL)
    {
        IoGetDevObjExtension(Vpb->DeviceObject)->Vpb = Vpb;
    }

    DeviceObject->Characteristics |= FILE_DEVICE_IS_MOUNTED;

    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    return STATUS_SUCCESS;
}

static
NTSTATUS
IopSendMountVolume(
    _In_ PDEVICE_OBJECT FileSystemDeviceObject,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN AllowRawMount)
{
    PIO_STACK_LOCATION StackPtr;
    IO_STATUS_BLOCK IoStatusBlock;
    PDEVICE_OBJECT TargetDevice;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);

    Irp = IoAllocateIrp(FileSystemDeviceObject->StackSize, FALSE);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    /* A file system that mounts the volume keeps this reference; a failed mount leaves it to us */
    TargetDevice = IoGetAttachedDevice(DeviceObject);
    ObReferenceObject(TargetDevice);

    Irp->UserIosb = &IoStatusBlock;
    Irp->UserEvent = &Event;
    Irp->RequestorMode = KernelMode;
    Irp->Flags = IRP_MOUNT_COMPLETION | IRP_SYNCHRONOUS_PAGING_IO;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    StackPtr->MinorFunction = IRP_MN_MOUNT_VOLUME;
    StackPtr->Flags = AllowRawMount ? SL_ALLOW_RAW_MOUNT : 0;
    StackPtr->Parameters.MountVolume.Vpb = DeviceObject->Vpb;
    StackPtr->Parameters.MountVolume.DeviceObject = TargetDevice;

    Status = IoCallDriver(FileSystemDeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    if (!NT_SUCCESS(Status)) ObDereferenceObject(TargetDevice);

    return Status;
}

NTSTATUS
IopLoadFileSystemDriver(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PIO_STACK_LOCATION StackPtr;
    IO_STATUS_BLOCK IoStatusBlock;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    PAGED_CODE();

    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);

    Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);
    if (Irp == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Irp->UserIosb = &IoStatusBlock;
    Irp->UserEvent = &Event;
    Irp->RequestorMode = KernelMode;
    Irp->Flags = IRP_SYNCHRONOUS_PAGING_IO;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    StackPtr->MinorFunction = IRP_MN_LOAD_FILE_SYSTEM;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    return Status;
}

static
PLIST_ENTRY
IopFileSystemQueueForDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    switch (DeviceObject->DeviceType)
    {
        case FILE_DEVICE_CD_ROM:
        case FILE_DEVICE_CD_ROM_FILE_SYSTEM:
            return &IopCdRomFileSystemQueueHead;

        case FILE_DEVICE_TAPE:
        case FILE_DEVICE_TAPE_FILE_SYSTEM:
            return &IopTapeFileSystemQueueHead;

        case FILE_DEVICE_NETWORK:
        case FILE_DEVICE_NETWORK_FILE_SYSTEM:
            return &IopNetworkFileSystemQueueHead;

        default:
            return &IopDiskFileSystemQueueHead;
    }
}

NTSTATUS
NTAPI
IopMountVolume(
    IN PDEVICE_OBJECT DeviceObject,
    IN BOOLEAN AllowRawMount,
    IN BOOLEAN DeviceIsLocked,
    IN BOOLEAN Alertable,
    OUT PVPB *Vpb)
{
    PDEVICE_OBJECT FileSystemDeviceObject;
    PDEVICE_OBJECT AttachedDevice;
    NTSTATUS Status = STATUS_UNRECOGNIZED_VOLUME;
    PLIST_ENTRY QueueHead;
    PLIST_ENTRY Entry;
    BOOLEAN Retried = FALSE;
    KIRQL OldIrql;

    PAGED_CODE();

    *Vpb = NULL;

    if (!DeviceIsLocked)
    {
        Status = KeWaitForSingleObject(&DeviceObject->DeviceLock,
                                       Executive,
                                       KernelMode,
                                       Alertable,
                                       NULL);
        if (!NT_SUCCESS(Status)) return Status;
    }

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);

    if (DeviceObject->Vpb != NULL &&
        (DeviceObject->Vpb->Flags & VPB_MOUNTED))
    {
        *Vpb = DeviceObject->Vpb;
        (*Vpb)->ReferenceCount++;

        KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

        if (!DeviceIsLocked)
        {
            KeSetEvent(&DeviceObject->DeviceLock, IO_NO_INCREMENT, FALSE);
        }

        return STATUS_SUCCESS;
    }

    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    QueueHead = IopFileSystemQueueForDevice(DeviceObject);
    while (TRUE)
    {
        PDEVICE_OBJECT NeedsDriver = NULL;
        NTSTATUS FailedStatus = STATUS_SUCCESS;

        ExAcquireResourceSharedLite(&IopDatabaseResource, TRUE);

        Status = STATUS_UNRECOGNIZED_VOLUME;

        Entry = QueueHead->Flink;
        while (Entry != QueueHead)
        {
            FileSystemDeviceObject = CONTAINING_RECORD(Entry,
                                                       DEVICE_OBJECT,
                                                       Queue.ListEntry);
            Entry = Entry->Flink;

            if (!AllowRawMount &&
                RawFsIsRawFileSystemDeviceObject(FileSystemDeviceObject))
            {
                continue;
            }

            if ((!NT_SUCCESS(FailedStatus) ||
                 (DeviceObject->Vpb != NULL && (DeviceObject->Vpb->Flags & VPB_RAW_MOUNT))) &&
                !RawFsIsRawFileSystemDeviceObject(FileSystemDeviceObject))
            {
                continue;
            }

            AttachedDevice = IoGetAttachedDevice(FileSystemDeviceObject);

            Status = IopSendMountVolume(AttachedDevice,
                                        DeviceObject,
                                        AllowRawMount);
            if (NT_SUCCESS(Status))
            {
                BOOLEAN Raw;

                Raw = RawFsIsRawFileSystemDeviceObject(FileSystemDeviceObject);

                ExReleaseResourceLite(&IopDatabaseResource);

                Status = IopMountInitializeVpb(DeviceObject, Raw);
                if (NT_SUCCESS(Status)) *Vpb = DeviceObject->Vpb;

                if (!DeviceIsLocked)
                {
                    KeSetEvent(&DeviceObject->DeviceLock,
                               IO_NO_INCREMENT,
                               FALSE);
                }

                return Status;
            }

            if (Status == STATUS_FS_DRIVER_REQUIRED && !Retried)
            {
                NeedsDriver = FileSystemDeviceObject;
                break;
            }

            if (Status != STATUS_UNRECOGNIZED_VOLUME)
            {
                if (!AllowRawMount || RawFsIsRawFileSystemDeviceObject(FileSystemDeviceObject)) break;
                ASSERT(NT_SUCCESS(FailedStatus));
                FailedStatus = Status;
            }
        }

        if (!NT_SUCCESS(FailedStatus)) Status = FailedStatus;

        ExReleaseResourceLite(&IopDatabaseResource);

        if (NeedsDriver == NULL) break;

        Retried = TRUE;

        Status = IopLoadFileSystemDriver(NeedsDriver);
    }

    if (!DeviceIsLocked)
    {
        KeSetEvent(&DeviceObject->DeviceLock, IO_NO_INCREMENT, FALSE);
    }

    return Status;
}

VOID
IopNotifyAlreadyRegisteredFileSystems(
    _In_ PLIST_ENTRY ListHead,
    _In_ PDRIVER_FS_NOTIFICATION Routine,
    _In_ BOOLEAN SkipRaw)
{
    PDEVICE_OBJECT DeviceObject;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    Entry = ListHead->Flink;
    while (Entry != ListHead)
    {
        DeviceObject = CONTAINING_RECORD(Entry,
                                         DEVICE_OBJECT,
                                         Queue.ListEntry);
        Entry = Entry->Flink;

        if (SkipRaw && RawFsIsRawFileSystemDeviceObject(DeviceObject))
        {
            continue;
        }

        Routine(DeviceObject, TRUE);
    }
}

static
NTSTATUS
IopOpenRetrievalVolume(
    _In_ PVPB Vpb,
    _Out_ PHANDLE VolumeHandle)
{
    POBJECT_NAME_INFORMATION Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT Volume;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObQueryNameString(Vpb->RealDevice, NULL, 0, &Length);
    if (Status != STATUS_INFO_LENGTH_MISMATCH && Status != STATUS_BUFFER_TOO_SMALL &&
        Status != STATUS_BUFFER_OVERFLOW)
        return NT_SUCCESS(Status) ? STATUS_OBJECT_NAME_INVALID : Status;

    Name = ExAllocatePoolWithTag(PagedPool, Length, TAG_IO_NAME);
    if (!Name) return STATUS_INSUFFICIENT_RESOURCES;

    Status = ObQueryNameString(Vpb->RealDevice, Name, Length, &Length);
    if (NT_SUCCESS(Status) && !Name->Name.Length)
        Status = STATUS_OBJECT_NAME_INVALID;
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&Attributes, &Name->Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        Status = ZwOpenFile(VolumeHandle, FILE_READ_EA | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
                            &Attributes, &IoStatus, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_SYNCHRONOUS_IO_NONALERT);
    }
    ExFreePoolWithTag(Name, TAG_IO_NAME);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ObReferenceObjectByHandle(*VolumeHandle, 0, IoFileObjectType, KernelMode, (PVOID *)&Volume, NULL);
    if (NT_SUCCESS(Status))
    {
        if (Volume->Vpb != Vpb || !(Volume->Flags & FO_VOLUME_OPEN) || (Volume->Flags & FO_DIRECT_DEVICE_OPEN))
            Status = STATUS_WRONG_VOLUME;
        ObDereferenceObject(Volume);
    }
    if (!NT_SUCCESS(Status)) ZwClose(*VolumeHandle);
    return Status;
}

static
NTSTATUS
IopQueryRetrievalBase(
    _In_ HANDLE VolumeHandle,
    _Out_ PRETRIEVAL_POINTER_BASE Base)
{
    static const UNICODE_STRING Fat = RTL_CONSTANT_STRING(L"FAT");
    static const UNICODE_STRING Fat32 = RTL_CONSTANT_STRING(L"FAT32");
    static const UNICODE_STRING Ntfs = RTL_CONSTANT_STRING(L"NTFS");
    struct
    {
        FILE_FS_ATTRIBUTE_INFORMATION Attributes;
        WCHAR Name[40];
    } Info;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK IoStatus;
    ULONG Header = FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName);
    BOOLEAN IsFat;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ZwQueryVolumeInformationFile(VolumeHandle, &IoStatus, &Info, sizeof(Info), FileFsAttributeInformation);
    if (!NT_SUCCESS(Status)) return Status;
    if (IoStatus.Information < Header || IoStatus.Information > sizeof(Info) ||
        Info.Attributes.FileSystemNameLength % sizeof(WCHAR) ||
        Info.Attributes.FileSystemNameLength > IoStatus.Information - Header)
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Info.Attributes.FileSystemAttributes & FILE_READ_ONLY_VOLUME)
        return STATUS_MEDIA_WRITE_PROTECTED;

    Name.Buffer = Info.Attributes.FileSystemName;
    Name.Length = Name.MaximumLength = (USHORT)Info.Attributes.FileSystemNameLength;
    IsFat = RtlEqualUnicodeString(&Name, &Fat, TRUE) || RtlEqualUnicodeString(&Name, &Fat32, TRUE);
    if (!IsFat && !RtlEqualUnicodeString(&Name, &Ntfs, TRUE))
        return STATUS_NOT_SUPPORTED;

    Base->FileAreaOffset.QuadPart = -1;
    Status = ZwFsControlFile(VolumeHandle, NULL, NULL, NULL, &IoStatus, FSCTL_GET_RETRIEVAL_POINTER_BASE,
                             NULL, 0, Base, sizeof(*Base));
    if (!NT_SUCCESS(Status)) return Status;
    if (IoStatus.Information != sizeof(*Base)) return STATUS_INFO_LENGTH_MISMATCH;
    if (Base->FileAreaOffset.QuadPart < 0 || (IsFat && !Base->FileAreaOffset.QuadPart))
        return STATUS_DISK_CORRUPT_ERROR;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopQueryFileStorageLayout(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PIOP_FILE_STORAGE_LAYOUT Layout)
{
    PARTITION_INFORMATION_EX Partition;
    DISK_GEOMETRY Geometry;
    FILE_FS_SIZE_INFORMATION Size;
    RETRIEVAL_POINTER_BASE Base;
    IO_STATUS_BLOCK IoStatus;
    PVPB Vpb = FileObject->Vpb;
    HANDLE VolumeHandle;
    ULONG_PTR Returned;
    ULONG SectorSize, ClusterSize;
    ULONG64 FileAreaOffset;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!Vpb || !Vpb->RealDevice || !(Vpb->Flags & VPB_MOUNTED))
        return STATUS_INVALID_DEVICE_STATE;

    Status = IopOpenRetrievalVolume(Vpb, &VolumeHandle);
    if (!NT_SUCCESS(Status)) return Status;
    Status = ZwQueryVolumeInformationFile(VolumeHandle, &IoStatus, &Size, sizeof(Size), FileFsSizeInformation);
    if (NT_SUCCESS(Status) && IoStatus.Information != sizeof(Size))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (NT_SUCCESS(Status))
        Status = IopQueryRetrievalBase(VolumeHandle, &Base);
    ZwClose(VolumeHandle);
    if (!NT_SUCCESS(Status)) return Status;

    Status = FsRtlIssueDeviceIoControl(Vpb->RealDevice, IOCTL_DISK_GET_PARTITION_INFO_EX, 0, NULL, 0,
                                       &Partition, sizeof(Partition), &Returned);
    if (!NT_SUCCESS(Status)) return Status;
    if (Returned != sizeof(Partition)) return STATUS_INFO_LENGTH_MISMATCH;

    Status = FsRtlIssueDeviceIoControl(Vpb->RealDevice, IOCTL_DISK_GET_DRIVE_GEOMETRY, 0, NULL, 0,
                                       &Geometry, sizeof(Geometry), &Returned);
    if (!NT_SUCCESS(Status)) return Status;
    if (Returned != sizeof(Geometry)) return STATUS_INFO_LENGTH_MISMATCH;

    SectorSize = Size.BytesPerSector;
    if (SectorSize != Geometry.BytesPerSector || SectorSize < 512 || SectorSize > PAGE_SIZE ||
        (SectorSize & (SectorSize - 1)) ||
        !Size.SectorsPerAllocationUnit || Size.SectorsPerAllocationUnit > MAXULONG / SectorSize ||
        Size.TotalAllocationUnits.QuadPart <= 0 || Partition.StartingOffset.QuadPart < 0 ||
        Partition.PartitionLength.QuadPart <= 0 ||
        Partition.StartingOffset.QuadPart > MAXLONGLONG - Partition.PartitionLength.QuadPart ||
        Partition.StartingOffset.QuadPart % SectorSize || Partition.PartitionLength.QuadPart % SectorSize ||
        Base.FileAreaOffset.QuadPart >= Partition.PartitionLength.QuadPart / SectorSize)
        return STATUS_DISK_CORRUPT_ERROR;

    ClusterSize = Size.SectorsPerAllocationUnit * SectorSize;
    FileAreaOffset = (ULONG64)Base.FileAreaOffset.QuadPart * SectorSize;
    if ((ULONG64)Size.TotalAllocationUnits.QuadPart > (Partition.PartitionLength.QuadPart - FileAreaOffset) / ClusterSize)
        return STATUS_DISK_CORRUPT_ERROR;

    Layout->Device = Vpb->RealDevice;
    Layout->PartitionOffset = Partition.StartingOffset;
    Layout->FileAreaOffset = FileAreaOffset;
    Layout->ClusterCount = Size.TotalAllocationUnits.QuadPart;
    Layout->ClusterSize = ClusterSize;
    Layout->BytesPerSector = SectorSize;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IopQueryFileExtents(
    _In_ HANDLE FileHandle,
    _In_opt_ HANDLE EventHandle,
    _In_ const IOP_FILE_STORAGE_LAYOUT *Layout,
    _In_ ULONG64 FileSize,
    _Out_writes_bytes_(BufferSize) PRETRIEVAL_POINTERS_BUFFER Extents,
    _In_ ULONG BufferSize)
{
    STARTING_VCN_INPUT_BUFFER Start;
    IO_STATUS_BLOCK IoStatus;
    ULONG Header = FIELD_OFFSET(RETRIEVAL_POINTERS_BUFFER, Extents);
    ULONG64 Vcn = 0;
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();

    if (!FileSize || FileSize > Layout->ClusterCount * Layout->ClusterSize)
        return STATUS_FILE_CORRUPT_ERROR;
    Start.StartingVcn.QuadPart = 0;
    if (EventHandle) ZwClearEvent(EventHandle);
    Status = ZwFsControlFile(FileHandle, EventHandle, NULL, NULL, &IoStatus, FSCTL_GET_RETRIEVAL_POINTERS,
                             &Start, sizeof(Start), Extents, BufferSize);
    if (Status == STATUS_PENDING)
    {
        Status = ZwWaitForSingleObject(EventHandle ? EventHandle : FileHandle, FALSE, NULL);
        if (NT_SUCCESS(Status)) Status = IoStatus.Status;
    }
    if (!NT_SUCCESS(Status)) return Status;
    if (IoStatus.Information < sizeof(*Extents) || IoStatus.Information > BufferSize || !Extents->ExtentCount ||
        Extents->ExtentCount > (IoStatus.Information - Header) / sizeof(Extents->Extents[0]) ||
        Extents->StartingVcn.QuadPart != 0)
        return STATUS_FILE_CORRUPT_ERROR;

    for (Index = 0; Index < Extents->ExtentCount; ++Index)
    {
        ULONG64 Next = Extents->Extents[Index].NextVcn.QuadPart;
        ULONG64 Lcn = Extents->Extents[Index].Lcn.QuadPart;

        if (Next <= Vcn || Next > Layout->ClusterCount || Lcn >= Layout->ClusterCount ||
            Next - Vcn > Layout->ClusterCount - Lcn)
            return STATUS_FILE_CORRUPT_ERROR;
        Vcn = Next;
    }
    return Vcn * Layout->ClusterSize >= FileSize ? STATUS_SUCCESS : STATUS_FILE_CORRUPT_ERROR;
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
NTAPI
IoAcquireVpbSpinLock(
    _Out_ PKIRQL Irql)
{
    KeAcquireSpinLock(&IopVpbSpinLock, Irql);
}

VOID
NTAPI
IoReleaseVpbSpinLock(
    _In_ KIRQL Irql)
{
    KeReleaseSpinLock(&IopVpbSpinLock, Irql);
}

VOID
NTAPI
IoRegisterFileSystem(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PIOP_FS_REGISTRATION_OPS Ops;
    PLIST_ENTRY QueueHead;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    QueueHead = IopFileSystemQueueForDevice(DeviceObject);

    ExAcquireResourceExclusiveLite(&IopDatabaseResource, TRUE);

    if (RawFsIsRawFileSystemDeviceObject(DeviceObject))
    {
        InsertTailList(QueueHead, &DeviceObject->Queue.ListEntry);
    }
    else if (DeviceObject->Flags & DO_LOW_PRIORITY_FILESYSTEM)
    {
        Entry = QueueHead;
        while (Entry->Blink != QueueHead &&
               RawFsIsRawFileSystemDeviceObject(CONTAINING_RECORD(Entry->Blink, DEVICE_OBJECT, Queue.ListEntry)))
        {
            Entry = Entry->Blink;
        }
        InsertTailList(Entry, &DeviceObject->Queue.ListEntry);
    }
    else
    {
        InsertHeadList(QueueHead, &DeviceObject->Queue.ListEntry);
    }

    ExReleaseResourceLite(&IopDatabaseResource);

    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;

    Entry = IopFsRegistrationOps.Flink;
    while (Entry != &IopFsRegistrationOps)
    {
        Ops = CONTAINING_RECORD(Entry, IOP_FS_REGISTRATION_OPS, ListEntry);
        Entry = Entry->Flink;

        Ops->NotificationRoutine(DeviceObject, TRUE);
    }
}

VOID
NTAPI
IoUnregisterFileSystem(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PIOP_FS_REGISTRATION_OPS Ops;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    ExAcquireResourceExclusiveLite(&IopDatabaseResource, TRUE);

    if (DeviceObject->Queue.ListEntry.Flink != NULL)
    {
        RemoveEntryList(&DeviceObject->Queue.ListEntry);
        InitializeListHead(&DeviceObject->Queue.ListEntry);
    }

    ExReleaseResourceLite(&IopDatabaseResource);

    Entry = IopFsRegistrationOps.Flink;
    while (Entry != &IopFsRegistrationOps)
    {
        Ops = CONTAINING_RECORD(Entry, IOP_FS_REGISTRATION_OPS, ListEntry);
        Entry = Entry->Flink;

        Ops->NotificationRoutine(DeviceObject, FALSE);
    }
}

NTSTATUS
NTAPI
IoRegisterFsRegistrationChange(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDRIVER_FS_NOTIFICATION DriverNotificationRoutine)
{
    PIOP_FS_REGISTRATION_OPS Ops;

    PAGED_CODE();

    Ops = ExAllocatePoolZero(NonPagedPool,
                             sizeof(IOP_FS_REGISTRATION_OPS),
                             TAG_FILE_SYSTEM);
    if (Ops == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Ops->DriverObject = DriverObject;
    Ops->NotificationRoutine = DriverNotificationRoutine;

    ExAcquireResourceExclusiveLite(&IopDatabaseResource, TRUE);
    InsertTailList(&IopFsRegistrationOps, &Ops->ListEntry);
    ExReleaseResourceLite(&IopDatabaseResource);

    IopNotifyAlreadyRegisteredFileSystems(&IopDiskFileSystemQueueHead,
                                          DriverNotificationRoutine,
                                          TRUE);
    IopNotifyAlreadyRegisteredFileSystems(&IopCdRomFileSystemQueueHead,
                                          DriverNotificationRoutine,
                                          TRUE);
    IopNotifyAlreadyRegisteredFileSystems(&IopTapeFileSystemQueueHead,
                                          DriverNotificationRoutine,
                                          TRUE);
    IopNotifyAlreadyRegisteredFileSystems(&IopNetworkFileSystemQueueHead,
                                          DriverNotificationRoutine,
                                          TRUE);

    return STATUS_SUCCESS;
}

VOID
NTAPI
IoUnregisterFsRegistrationChange(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDRIVER_FS_NOTIFICATION DriverNotificationRoutine)
{
    PIOP_FS_REGISTRATION_OPS Ops;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    ExAcquireResourceExclusiveLite(&IopDatabaseResource, TRUE);

    Entry = IopFsRegistrationOps.Flink;
    while (Entry != &IopFsRegistrationOps)
    {
        Ops = CONTAINING_RECORD(Entry, IOP_FS_REGISTRATION_OPS, ListEntry);
        Entry = Entry->Flink;

        if (Ops->DriverObject != DriverObject) continue;
        if (Ops->NotificationRoutine != DriverNotificationRoutine) continue;

        RemoveEntryList(&Ops->ListEntry);
        ExFreePoolWithTag(Ops, TAG_FILE_SYSTEM);
        break;
    }

    ExReleaseResourceLite(&IopDatabaseResource);
}

NTSTATUS
NTAPI
IoEnumerateRegisteredFiltersList(
    _Out_writes_bytes_opt_(DriverObjectListSize) PDRIVER_OBJECT *DriverObjectList,
    _In_ ULONG DriverObjectListSize,
    _Out_ PULONG ActualNumberDriverObjects)
{
    PIOP_FS_REGISTRATION_OPS Ops;
    PLIST_ENTRY Entry;
    ULONG Capacity;
    ULONG Count = 0;
    ULONG Stored = 0;

    PAGED_CODE();

    Capacity = DriverObjectListSize / (ULONG)sizeof(PDRIVER_OBJECT);

    ExAcquireResourceSharedLite(&IopDatabaseResource, TRUE);

    Entry = IopFsRegistrationOps.Flink;
    while (Entry != &IopFsRegistrationOps)
    {
        Ops = CONTAINING_RECORD(Entry, IOP_FS_REGISTRATION_OPS, ListEntry);
        Entry = Entry->Flink;

        Count++;

        if (Stored < Capacity)
        {
            ObReferenceObject(Ops->DriverObject);
            DriverObjectList[Stored] = Ops->DriverObject;
            Stored++;
        }
    }

    ExReleaseResourceLite(&IopDatabaseResource);

    *ActualNumberDriverObjects = Count;

    if (Count > Capacity)
    {
        while (Stored != 0)
        {
            Stored--;
            ObDereferenceObject(DriverObjectList[Stored]);
        }

        return STATUS_BUFFER_TOO_SMALL;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoVerifyVolume(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN AllowRawMount)
{
    PIO_STACK_LOCATION StackPtr;
    IO_STATUS_BLOCK IoStatusBlock;
    PDEVICE_OBJECT FileSystem;
    NTSTATUS Status;
    KEVENT Event;
    PVPB Vpb;
    PIRP Irp;

    PAGED_CODE();

    Status = KeWaitForSingleObject(&DeviceObject->DeviceLock,
                                   Executive,
                                   KernelMode,
                                   FALSE,
                                   NULL);
    if (!NT_SUCCESS(Status)) return Status;

    if (!IopReferenceVerifyVpb(DeviceObject, &FileSystem, &Vpb))
    {
        Status = IopMountVolume(DeviceObject, AllowRawMount, TRUE, FALSE, &Vpb);

        KeSetEvent(&DeviceObject->DeviceLock, IO_NO_INCREMENT, FALSE);

        return Status;
    }

    KeInitializeEvent(&Event, SynchronizationEvent, FALSE);

    Irp = IoAllocateIrp(FileSystem->StackSize, FALSE);
    if (Irp == NULL)
    {
        IopDereferenceVpbAndFree(Vpb);
        KeSetEvent(&DeviceObject->DeviceLock, IO_NO_INCREMENT, FALSE);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->UserIosb = &IoStatusBlock;
    Irp->UserEvent = &Event;
    Irp->RequestorMode = KernelMode;
    Irp->Flags = IRP_SYNCHRONOUS_PAGING_IO | IRP_MOUNT_COMPLETION;
    Irp->Tail.Overlay.Thread = PsGetCurrentThread();

    StackPtr = IoGetNextIrpStackLocation(Irp);
    StackPtr->MajorFunction = IRP_MJ_FILE_SYSTEM_CONTROL;
    StackPtr->MinorFunction = IRP_MN_VERIFY_VOLUME;
    StackPtr->Flags = AllowRawMount ? SL_ALLOW_RAW_MOUNT : 0;
    StackPtr->Parameters.VerifyVolume.Vpb = Vpb;
    StackPtr->Parameters.VerifyVolume.DeviceObject = FileSystem;

    Status = IoCallDriver(FileSystem, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    IopDereferenceVpbAndFree(Vpb);

    KeSetEvent(&DeviceObject->DeviceLock, IO_NO_INCREMENT, FALSE);

    return Status;
}

PDEVICE_OBJECT
NTAPI
IoGetBaseFileSystemDeviceObject(
    _In_ PFILE_OBJECT FileObject)
{
    if (FileObject->Vpb != NULL && FileObject->Vpb->DeviceObject != NULL)
    {
        return FileObject->Vpb->DeviceObject;
    }

    if (FileObject->DeviceObject->Vpb != NULL &&
        FileObject->DeviceObject->Vpb->DeviceObject != NULL)
    {
        return FileObject->DeviceObject->Vpb->DeviceObject;
    }

    return FileObject->DeviceObject;
}

NTSTATUS
NTAPI
IoGetDiskDeviceObject(
    _In_ PDEVICE_OBJECT FileSystemDeviceObject,
    _Out_ PDEVICE_OBJECT *DiskDeviceObject)
{
    PEXTENDED_DEVOBJ_EXTENSION Extension;
    KIRQL OldIrql;
    PVPB Vpb;

    Extension = IoGetDevObjExtension(FileSystemDeviceObject);

    if (!(FileSystemDeviceObject->Flags & DO_DEVICE_HAS_NAME) &&
        Extension->Vpb == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);

    Vpb = Extension->Vpb;
    if (Vpb == NULL || Vpb->RealDevice == NULL)
    {
        KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);
        return STATUS_INVALID_PARAMETER;
    }

    if (!(Vpb->Flags & VPB_MOUNTED))
    {
        KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);
        return STATUS_VOLUME_DISMOUNTED;
    }

    ObReferenceObject(Vpb->RealDevice);
    *DiskDeviceObject = Vpb->RealDevice;

    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoSetSystemPartition(
    _In_ PUNICODE_STRING VolumeNameString)
{
    PAGED_CODE();

    IopStoreSystemPartitionInformation(VolumeNameString, VolumeNameString);

    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
IoVolumeDeviceToDosName(
    _In_ PVOID VolumeDeviceObject,
    _Out_ PUNICODE_STRING DosName)
{
    PDEVICE_OBJECT DeviceObject = VolumeDeviceObject;
    OBJECT_NAME_INFORMATION *NameInfo = NULL;
    UNICODE_STRING LinkTarget;
    UNICODE_STRING LinkName;
    OBJECT_ATTRIBUTES ObjectAttributes;
    WCHAR DriveName[] = L"\\??\\A:";
    NTSTATUS Status;
    ULONG Length = 0;
    PWCHAR Buffer;
    WCHAR Letter;
    HANDLE Handle;

    PAGED_CODE();

    Status = ObQueryNameString(DeviceObject, NULL, 0, &Length);
    if (Status != STATUS_INFO_LENGTH_MISMATCH &&
        Status != STATUS_BUFFER_OVERFLOW &&
        Status != STATUS_BUFFER_TOO_SMALL)
    {
        return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
    }

    NameInfo = ExAllocatePoolZero(PagedPool, Length, TAG_IO_NAME);
    if (NameInfo == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Status = ObQueryNameString(DeviceObject, NameInfo, Length, &Length);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(NameInfo, TAG_IO_NAME);
        return Status;
    }

    LinkTarget.Buffer = ExAllocatePoolZero(PagedPool,
                                           MAXIMUM_FILENAME_LENGTH *
                                               sizeof(WCHAR),
                                           TAG_IO_NAME);
    if (LinkTarget.Buffer == NULL)
    {
        ExFreePoolWithTag(NameInfo, TAG_IO_NAME);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    LinkTarget.Length = 0;
    LinkTarget.MaximumLength = MAXIMUM_FILENAME_LENGTH * sizeof(WCHAR);

    for (Letter = L'A'; Letter <= L'Z'; Letter++)
    {
        DriveName[4] = Letter;
        RtlInitUnicodeString(&LinkName, DriveName);

        InitializeObjectAttributes(&ObjectAttributes,
                                   &LinkName,
                                   OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
                                   NULL,
                                   NULL);

        Status = ZwOpenSymbolicLinkObject(&Handle,
                                          SYMBOLIC_LINK_QUERY,
                                          &ObjectAttributes);
        if (!NT_SUCCESS(Status)) continue;

        LinkTarget.Length = 0;

        Status = ZwQuerySymbolicLinkObject(Handle, &LinkTarget, NULL);
        ZwClose(Handle);

        if (!NT_SUCCESS(Status)) continue;

        if (!RtlEqualUnicodeString(&LinkTarget, &NameInfo->Name, TRUE))
        {
            continue;
        }

        Buffer = ExAllocatePoolZero(PagedPool,
                                    3 * sizeof(WCHAR),
                                    TAG_DEV2DOS);
        if (Buffer == NULL)
        {
            ExFreePoolWithTag(LinkTarget.Buffer, TAG_IO_NAME);
            ExFreePoolWithTag(NameInfo, TAG_IO_NAME);
            return STATUS_INSUFFICIENT_RESOURCES;
        }

        Buffer[0] = Letter;
        Buffer[1] = L':';
        Buffer[2] = UNICODE_NULL;

        DosName->Buffer = Buffer;
        DosName->Length = 2 * sizeof(WCHAR);
        DosName->MaximumLength = 3 * sizeof(WCHAR);

        ExFreePoolWithTag(LinkTarget.Buffer, TAG_IO_NAME);
        ExFreePoolWithTag(NameInfo, TAG_IO_NAME);

        return STATUS_SUCCESS;
    }

    ExFreePoolWithTag(LinkTarget.Buffer, TAG_IO_NAME);
    ExFreePoolWithTag(NameInfo, TAG_IO_NAME);

    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS
NTAPI
IoVolumeDeviceToGuidPath(
    _In_ PVOID VolumeDeviceObject,
    _Out_ PUNICODE_STRING GuidPath)
{
    PDEVICE_OBJECT DeviceObject = VolumeDeviceObject;
    PDEVICE_NODE DeviceNode;

    PAGED_CODE();

    DeviceNode = IopGetDeviceNode(DeviceObject);
    if (DeviceNode == NULL) return STATUS_INVALID_PARAMETER;

    /* TODO: the volume manager does not publish a GUID path yet */
    UNREFERENCED_PARAMETER(GuidPath);

    return STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS
NTAPI
IoVolumeDeviceToGuid(
    _In_ PVOID VolumeDeviceObject,
    _Out_ GUID *Guid)
{
    UNICODE_STRING GuidPath;
    NTSTATUS Status;

    PAGED_CODE();

    RtlInitEmptyUnicodeString(&GuidPath, NULL, 0);

    Status = IoVolumeDeviceToGuidPath(VolumeDeviceObject, &GuidPath);
    if (!NT_SUCCESS(Status)) return Status;

    Status = RtlGUIDFromString(&GuidPath, Guid);

    ExFreePool(GuidPath.Buffer);

    return Status;
}

NTSTATUS
NTAPI
IoRegisterFsRegistrationChangeMountAware(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDRIVER_FS_NOTIFICATION DriverNotificationRoutine,
    _In_ BOOLEAN SynchronizeWithMounts)
{
    PAGED_CODE();

    /* TODO: registration is not serialized with mounts in progress, whatever SynchronizeWithMounts says */
    UNREFERENCED_PARAMETER(SynchronizeWithMounts);
    return IoRegisterFsRegistrationChange(DriverObject, DriverNotificationRoutine);
}

static
NTSTATUS
IopVolumeDeviceFromName(
    _In_ PUNICODE_STRING VolumeDeviceName,
    _Out_ PFILE_OBJECT *FileObject,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    if (VolumeDeviceName == NULL || VolumeDeviceName->Buffer == NULL || VolumeDeviceName->Length == 0)
        return STATUS_INVALID_PARAMETER;
    return IoGetDeviceObjectPointer(VolumeDeviceName, FILE_READ_ATTRIBUTES, FileObject, DeviceObject);
}

NTSTATUS
NTAPI
IoVolumeDeviceNameToGuidPath(
    _In_ PUNICODE_STRING VolumeDeviceName,
    _Out_ PUNICODE_STRING GuidPath)
{
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    if (GuidPath == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = IopVolumeDeviceFromName(VolumeDeviceName, &FileObject, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = IoVolumeDeviceToGuidPath(FileObject->DeviceObject, GuidPath);
    ObDereferenceObject(FileObject);
    return Status;
}

NTSTATUS
NTAPI
IoVolumeDeviceNameToGuid(
    _In_ PUNICODE_STRING VolumeDeviceName,
    _Out_ GUID *Guid)
{
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    PAGED_CODE();

    if (Guid == NULL)
        return STATUS_INVALID_PARAMETER;
    Status = IopVolumeDeviceFromName(VolumeDeviceName, &FileObject, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = IoVolumeDeviceToGuid(FileObject->DeviceObject, Guid);
    ObDereferenceObject(FileObject);
    return Status;
}
