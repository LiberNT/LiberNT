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
            OpenPacket->DeleteOnly)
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

    InterlockedAnd((PLONG)&DeviceObject->Flags, ~DO_DEVICE_INITIALIZING);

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

static
NTSTATUS
IopReferenceVolumeStorageDevice(
    _In_ PDEVICE_OBJECT VolumeDeviceObject,
    _Outptr_ PDEVICE_OBJECT *StorageDevice)
{
    PDEVICE_OBJECT BaseDevice = IoGetDeviceAttachmentBaseRef(VolumeDeviceObject);
    BOOLEAN IsStorage;
    KIRQL OldIrql;

    KeAcquireSpinLock(&IopVpbSpinLock, &OldIrql);
    IsStorage = BaseDevice->Vpb != NULL && BaseDevice->Vpb->RealDevice == BaseDevice;
    KeReleaseSpinLock(&IopVpbSpinLock, OldIrql);

    if (IsStorage) *StorageDevice = IoGetAttachedDeviceReference(BaseDevice);
    ObDereferenceObject(BaseDevice);

    return IsStorage ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

static
NTSTATUS
IopQueryVolumeDeviceName(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Outptr_ PMOUNTDEV_NAME *DeviceName)
{
    PMOUNTDEV_NAME Name;
    ULONG Size = FIELD_OFFSET(MOUNTDEV_NAME, Name) + MAXIMUM_FILENAME_LENGTH * sizeof(WCHAR);
    ULONG Attempt;
    NTSTATUS Status = STATUS_BUFFER_OVERFLOW;

    for (Attempt = 0; Attempt < 2 && Status == STATUS_BUFFER_OVERFLOW; Attempt++)
    {
        Name = ExAllocatePoolZero(PagedPool, Size, TAG_IO_NAME);
        if (Name == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        Status = FsRtlIssueDeviceIoControl(DeviceObject,
                                           IOCTL_MOUNTDEV_QUERY_DEVICE_NAME,
                                           0,
                                           NULL,
                                           0,
                                           Name,
                                           Size,
                                           NULL);
        if (Status == STATUS_SUCCESS)
        {
            *DeviceName = Name;
            return STATUS_SUCCESS;
        }

        Size = FIELD_OFFSET(MOUNTDEV_NAME, Name) + Name->NameLength;
        if (Size < sizeof(MOUNTDEV_NAME)) Size = sizeof(MOUNTDEV_NAME);
        ExFreePoolWithTag(Name, TAG_IO_NAME);
    }

    return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;
}

static
NTSTATUS
IopQueryDosVolumePath(
    _In_ PMOUNTDEV_NAME DeviceName,
    _Outptr_ PMOUNTMGR_VOLUME_PATHS *VolumePath)
{
    UNICODE_STRING MountManagerName = RTL_CONSTANT_STRING(MOUNTMGR_DEVICE_NAME);
    PMOUNTMGR_VOLUME_PATHS Path;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT MountManager;
    ULONG NameSize = FIELD_OFFSET(MOUNTDEV_NAME, Name) + DeviceName->NameLength;
    ULONG Size = FIELD_OFFSET(MOUNTMGR_VOLUME_PATHS, MultiSz) + MAXIMUM_FILENAME_LENGTH * sizeof(WCHAR);
    ULONG Attempt;
    NTSTATUS Status;

    if (NameSize < sizeof(MOUNTDEV_NAME)) NameSize = sizeof(MOUNTDEV_NAME);

    Status = IoGetDeviceObjectPointer(&MountManagerName, FILE_READ_ATTRIBUTES, &FileObject, &MountManager);
    if (!NT_SUCCESS(Status)) return Status;

    Status = STATUS_BUFFER_OVERFLOW;

    for (Attempt = 0; Attempt < 2 && Status == STATUS_BUFFER_OVERFLOW; Attempt++)
    {
        Path = ExAllocatePoolZero(PagedPool, Size, TAG_IO_NAME);
        if (Path == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        Status = FsRtlIssueDeviceIoControl(MountManager,
                                           IOCTL_MOUNTMGR_QUERY_DOS_VOLUME_PATH,
                                           0,
                                           DeviceName,
                                           NameSize,
                                           Path,
                                           Size,
                                           NULL);
        if (Status == STATUS_SUCCESS)
        {
            *VolumePath = Path;
            break;
        }

        Size = FIELD_OFFSET(MOUNTMGR_VOLUME_PATHS, MultiSz) + Path->MultiSzLength;
        ExFreePoolWithTag(Path, TAG_IO_NAME);
    }

    ObDereferenceObject(FileObject);

    return Status;
}

NTSTATUS
NTAPI
IoVolumeDeviceToDosName(
    _In_ PVOID VolumeDeviceObject,
    _Out_ PUNICODE_STRING DosName)
{
    PMOUNTMGR_VOLUME_PATHS VolumePath = NULL;
    PMOUNTDEV_NAME DeviceName;
    PDEVICE_OBJECT StorageDevice;
    PWCHAR Buffer;
    ULONG Length;
    NTSTATUS Status;

    PAGED_CODE();

    Status = IopReferenceVolumeStorageDevice(VolumeDeviceObject, &StorageDevice);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IopQueryVolumeDeviceName(StorageDevice, &DeviceName);
    ObDereferenceObject(StorageDevice);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IopQueryDosVolumePath(DeviceName, &VolumePath);
    ExFreePoolWithTag(DeviceName, TAG_IO_NAME);
    if (Status != STATUS_SUCCESS) return NT_SUCCESS(Status) ? STATUS_UNSUCCESSFUL : Status;

    Length = 0;
    while (Length + sizeof(WCHAR) <= VolumePath->MultiSzLength &&
           VolumePath->MultiSz[Length / sizeof(WCHAR)] != UNICODE_NULL)
    {
        Length += sizeof(WCHAR);
    }

    if (Length == 0 || Length > UNICODE_STRING_MAX_BYTES - sizeof(WCHAR))
    {
        ExFreePoolWithTag(VolumePath, TAG_IO_NAME);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    Buffer = ExAllocatePoolZero(PagedPool, Length + sizeof(WCHAR), TAG_DEV2DOS);
    if (Buffer == NULL)
    {
        ExFreePoolWithTag(VolumePath, TAG_IO_NAME);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyMemory(Buffer, VolumePath->MultiSz, Length);
    ExFreePoolWithTag(VolumePath, TAG_IO_NAME);

    DosName->Buffer = Buffer;
    DosName->Length = (USHORT)Length;
    DosName->MaximumLength = (USHORT)(Length + sizeof(WCHAR));

    return STATUS_SUCCESS;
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
