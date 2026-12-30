/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bus relations that cannot be allocated are failed without reading the IRP after its completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/partmgr/partmgr.c"
#include "drivers/storage/partmgr/partition.c"
#include <hostrt.h>

static NTSTATUS WaitForUsage(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(KeAreApcsDisabled() && KeGetCurrentIrql() == PASSIVE_LEVEL);
    return KeWaitForSingleObject(Object, Reason, Mode, Alertable, Timeout);
}

static LONG ReleaseUsage(PKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    HOST_CHECK(KeAreApcsDisabled() && KeGetCurrentIrql() == PASSIVE_LEVEL);
    return KeSetEvent(Event, Increment, Wait);
}

#define KeWaitForSingleObject WaitForUsage
#define KeSetEvent ReleaseUsage
#include "drivers/storage/partmgr/counters.c"
#undef KeSetEvent
#undef KeWaitForSingleObject

static int Completions, Forwarded;

static DEVICE_OBJECT LowerDisk, Filter;
static PDEVICE_OBJECT Disk, Volume;
static PIRP Original;
static NTSTATUS Reply, Completed;
static ULONG AtDisk, AtVolume, AtFilter, LowerCalls, ParentCalls;
static union { IRP Irp; UCHAR Bytes[sizeof(IRP) + 4 * sizeof(IO_STACK_LOCATION)]; } Parent;
static BOOLEAN FailParent;

NTSTATUS NTAPI IoCreateDevice(PDRIVER_OBJECT Driver, ULONG Size, PUNICODE_STRING Name, DEVICE_TYPE Type,
                              ULONG Characteristics, BOOLEAN Exclusive, PDEVICE_OBJECT *Device)
{
    static DEVICE_OBJECT DiskDevice, PartitionDevice;
    static FDO_EXTENSION DiskExtension;
    static PARTITION_EXTENSION PartitionExtension;

    HOST_CHECK(Size == (Name ? sizeof(PartitionExtension) : sizeof(DiskExtension)));
    *Device = Name ? &PartitionDevice : &DiskDevice;
    RtlZeroMemory(*Device, sizeof(**Device));
    (*Device)->DeviceExtension = Name ? (PVOID)&PartitionExtension : (PVOID)&DiskExtension;
    (*Device)->Flags = DO_DEVICE_INITIALIZING;
    (*Device)->DriverObject = Driver;
    Driver->DeviceObject = *Device;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Pdo, const GUID *Guid, PUNICODE_STRING Name, PUNICODE_STRING Link)
{
    RtlZeroMemory(Link, sizeof(*Link));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable) { return STATUS_SUCCESS; }
NTSTATUS NTAPI IoCreateSymbolicLink(PUNICODE_STRING Name, PUNICODE_STRING Target) { return STATUS_SUCCESS; }

NTSTATUS IssueSyncIoControlRequest(UINT32 IoControlCode, PDEVICE_OBJECT DeviceObject, PVOID InputBuffer,
                                   ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength,
                                   BOOLEAN InternalDeviceIoControl)
{
    if (IoControlCode == IOCTL_STORAGE_GET_DEVICE_NUMBER)
    {
        RtlZeroMemory(OutputBuffer, OutputBufferLength);
        return STATUS_SUCCESS;
    }
    return STATUS_INSUFFICIENT_RESOURCES;
}

/* A completed IRP belongs to its owner again, who may already have changed it */
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    if (Irp == &Parent.Irp)
    {
        *Irp->UserIosb = Irp->IoStatus;
        KeSetEvent(Irp->UserEvent, IO_NO_INCREMENT, FALSE);
        return;
    }
    Completed = Irp->IoStatus.Status;
    Completions++;
    Irp->IoStatus.Status = (NTSTATUS)0x12345678;
}

NTSTATUS NTAPI ForwardIrpAndForget(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PFDO_EXTENSION Extension;
    NTSTATUS Status;

    Forwarded++;
    if (!DeviceObject)
        return STATUS_SUCCESS;
    Extension = DeviceObject->DeviceExtension;
    IoCopyCurrentIrpStackLocationToNext(Irp);
    Status = IoCallDriver(Extension->LowerDevice, Irp);
    if (Extension->IsFDO)
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT Device, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER Offset, PKEVENT Event, PIO_STATUS_BLOCK Result)
{
    HOST_CHECK(KeAreApcsDisabled());
    HOST_CHECK(Major == IRP_MJ_PNP && Device == &Filter);
    if (FailParent)
        return NULL;
    HostInitializeIrp(&Parent.Irp, sizeof(Parent), 4);
    Parent.Irp.UserEvent = Event;
    Parent.Irp.UserIosb = Result;
    IoGetNextIrpStackLocation(&Parent.Irp)->MajorFunction = Major;
    return &Parent.Irp;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT Device, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);
    PIO_STACK_LOCATION Source = IoGetCurrentIrpStackLocation(Original);

    HOST_CHECK(Stack->MajorFunction == IRP_MJ_PNP);
    HOST_CHECK(Stack->MinorFunction == Source->MinorFunction);
    if (Stack->MinorFunction == IRP_MN_DEVICE_USAGE_NOTIFICATION)
    {
        HOST_CHECK(KeAreApcsDisabled());
        HOST_CHECK(Stack->Parameters.UsageNotification.Type == Source->Parameters.UsageNotification.Type);
        HOST_CHECK(Stack->Parameters.UsageNotification.InPath == Source->Parameters.UsageNotification.InPath);
    }
    if (Device == Disk)
    {
        IoSetNextIrpStackLocation(Irp);
        return PartMgrDispatch(Device, Irp);
    }
    if (Device == &Filter)
    {
        HOST_CHECK(Irp == &Parent.Irp && Irp != Original);
        ++ParentCalls;
        AtFilter = Volume->Flags & DO_POWER_PAGABLE;
        IoSetNextIrpStackLocation(Irp);
        PartMgrDispatch(Disk, Irp);
        return STATUS_PENDING;
    }
    HOST_CHECK(Device == &LowerDisk);
    ++LowerCalls;
    AtDisk = Disk->Flags & DO_POWER_PAGABLE;
    AtVolume = Volume->Flags & DO_POWER_PAGABLE;
    Irp->IoStatus.Status = Reply;
    return Reply;
}

static NTSTATUS Send(PDEVICE_OBJECT Device, UCHAR Minor, DEVICE_USAGE_NOTIFICATION_TYPE Type, BOOLEAN InPath)
{
    static union { IRP Irp; UCHAR Bytes[sizeof(IRP) + 4 * sizeof(IO_STACK_LOCATION)]; } Packet;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    LONG References = HostObjectReferences;

    Original = &Packet.Irp;
    HostInitializeIrp(Original, sizeof(Packet), 4);
    IoSetNextIrpStackLocation(Original);
    Stack = IoGetCurrentIrpStackLocation(Original);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Stack->Parameters.UsageNotification.Type = Type;
    Stack->Parameters.UsageNotification.InPath = InPath;
    Original->IoStatus.Status = STATUS_NOT_SUPPORTED;
    AtDisk = AtVolume = AtFilter = MAXULONG;
    LowerCalls = ParentCalls = Forwarded = Completions = 0;
    HOST_CHECK(!KeAreApcsDisabled());
    Status = PartMgrDispatch(Device, Original);
    HOST_CHECK(!KeAreApcsDisabled());
    HOST_CHECK(Completions == 1);
    HOST_CHECK(Status == Completed);
    HOST_CHECK(HostObjectReferences == References);
    return Status;
}

static VOID Notify(DEVICE_USAGE_NOTIFICATION_TYPE Type, BOOLEAN Add, NTSTATUS Result, BOOLEAN Before, BOOLEAN After)
{
    Reply = Result;
    HOST_CHECK(Send(Volume, IRP_MN_DEVICE_USAGE_NOTIFICATION, Type, Add) == Result);
    HOST_CHECK(ParentCalls == 1 && LowerCalls == 1);
    HOST_CHECK(AtFilter == (Before ? DO_POWER_PAGABLE : 0));
    HOST_CHECK(AtVolume == AtFilter && AtDisk == AtFilter);
    HOST_CHECK((Disk->Flags & DO_POWER_PAGABLE) == (After ? DO_POWER_PAGABLE : 0));
    HOST_CHECK((Volume->Flags & DO_POWER_PAGABLE) == (After ? DO_POWER_PAGABLE : 0));
    HOST_CHECK((Disk->Flags & DO_DIRECT_IO) && (Volume->Flags & DO_DIRECT_IO));
}

static VOID TestUsage(BOOLEAN Pageable)
{
    DRIVER_OBJECT Driver = {0};
    PARTITION_INFORMATION_EX Entry = {0};
    LONG References = HostObjectReferences;
    ULONG Outstanding = HostPoolAllocations - HostPoolFrees;
    PFDO_EXTENSION Fdo;
    PPARTITION_EXTENSION Part;

    InitializeListHead(&PartMgrDiskList);
    ExInitializeFastMutex(&PartMgrDiskListLock);
    LowerDisk.StackSize = 1;
    LowerDisk.Flags = Pageable ? DO_POWER_PAGABLE : 0;
    HOST_CHECK(PartMgrAddDevice(&Driver, &LowerDisk) == STATUS_SUCCESS);
    Disk = Driver.DeviceObject;
    Fdo = Disk->DeviceExtension;
    HOST_CHECK((Disk->Flags & DO_POWER_PAGABLE) == LowerDisk.Flags);
    HOST_CHECK(PartitionCreateDevice(Disk, &Entry, 1, PARTITION_STYLE_MBR, &Volume) == STATUS_SUCCESS);
    Part = Volume->DeviceExtension;
    Disk->AttachedDevice = &Filter;
    Reply = STATUS_SUCCESS;
    HOST_CHECK(Send(Disk, IRP_MN_DEVICE_USAGE_NOTIFICATION, DeviceUsageTypePaging, TRUE) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(!LowerCalls);
    HOST_CHECK(Send(Disk, IRP_MN_START_DEVICE, 0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Send(Volume, IRP_MN_START_DEVICE, 0, FALSE) == STATUS_SUCCESS);

    HOST_CHECK(Send(Disk, IRP_MN_DEVICE_USAGE_NOTIFICATION, DeviceUsageTypeBoot, TRUE) == STATUS_SUCCESS);
    Notify(DeviceUsageTypeBoot, TRUE, STATUS_SUCCESS, Pageable, Pageable);
    FailParent = TRUE;
    HOST_CHECK(Send(Volume, IRP_MN_DEVICE_USAGE_NOTIFICATION, DeviceUsageTypePaging, TRUE) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!LowerCalls && !ParentCalls);
    FailParent = FALSE;
    Notify(DeviceUsageTypePaging, TRUE, STATUS_UNSUCCESSFUL, Pageable, Pageable);
    Notify(DeviceUsageTypePaging, TRUE, STATUS_SUCCESS, Pageable, FALSE);
    FailParent = TRUE;
    HOST_CHECK(Send(Volume, IRP_MN_DEVICE_USAGE_NOTIFICATION, DeviceUsageTypePaging, FALSE) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!LowerCalls && !ParentCalls);
    HOST_CHECK(!((Volume->Flags | Disk->Flags) & DO_POWER_PAGABLE));
    FailParent = FALSE;
    HOST_CHECK(!NT_SUCCESS(Send(Volume, IRP_MN_QUERY_REMOVE_DEVICE, 0, FALSE)));
    HOST_CHECK(!NT_SUCCESS(Send(Disk, IRP_MN_QUERY_STOP_DEVICE, 0, FALSE)));
    Notify(DeviceUsageTypePaging, TRUE, STATUS_SUCCESS, FALSE, FALSE);
    Notify(DeviceUsageTypeDumpFile, TRUE, STATUS_SUCCESS, FALSE, FALSE);
    Notify(DeviceUsageTypePaging, FALSE, STATUS_SUCCESS, FALSE, FALSE);
    Notify(DeviceUsageTypeHibernation, TRUE, STATUS_SUCCESS, FALSE, FALSE);
    Notify(DeviceUsageTypeDumpFile, FALSE, STATUS_SUCCESS, FALSE, FALSE);
    Notify(DeviceUsageTypePaging, FALSE, STATUS_SUCCESS, FALSE, FALSE);
    Notify(DeviceUsageTypeHibernation, FALSE, STATUS_UNSUCCESSFUL, Pageable, FALSE);
    Notify(DeviceUsageTypeHibernation, FALSE, STATUS_SUCCESS, Pageable, Pageable);
    Notify(DeviceUsageTypePaging, TRUE, STATUS_SUCCESS, Pageable, FALSE);
    Notify(DeviceUsageTypePaging, FALSE, STATUS_SUCCESS, Pageable, Pageable);
    Disk->Flags |= DO_POWER_INRUSH;
    Volume->Flags |= DO_POWER_INRUSH;
    Notify(DeviceUsageTypePaging, TRUE, STATUS_SUCCESS, Pageable, FALSE);
    Notify(DeviceUsageTypePaging, FALSE, STATUS_SUCCESS, FALSE, FALSE);
    HOST_CHECK(Send(Volume, IRP_MN_STOP_DEVICE, 0, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Send(Volume, IRP_MN_DEVICE_USAGE_NOTIFICATION, DeviceUsageTypePaging, TRUE) == STATUS_DEVICE_NOT_READY);
    HOST_CHECK(!ParentCalls && !LowerCalls);
    HOST_CHECK(Fdo->RemoveLock.Common.IoCount == 1 && Part->RemoveLock.Common.IoCount == 1);
    RtlFreeUnicodeString(&Part->DeviceName);
    CountersDelete(&Part->Counters);
    ObDereferenceObject(Disk);
    RemoveEntryList(&Fdo->DiskListEntry);
    CountersDelete(&Fdo->Counters);
    IoDetachDevice(&LowerDisk);
    HOST_CHECK(HostObjectReferences == References);
    HOST_CHECK(HostPoolAllocations - HostPoolFrees == Outstanding);
}

int main(void)
{
    static FDO_EXTENSION Fdo;
    static DEVICE_OBJECT Lower;
    static IRP Irp;
    static IO_STACK_LOCATION Stack[2];
    NTSTATUS Status;

    Fdo.EnumeratedPartitionsTotal = 2;
    Fdo.LowerDevice = &Lower;
    KeInitializeEvent(&Fdo.SyncEvent, SynchronizationEvent, TRUE);
    Irp.Tail.Overlay.CurrentStackLocation = &Stack[1];
    Irp.StackCount = 2;
    Irp.CurrentLocation = 2;
    Stack[1].Parameters.QueryDeviceRelations.Type = BusRelations;
    HostPoolFailAfter = 0;
    Status = FdoHandleDeviceRelations(&Fdo, &Irp);
    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "bus relations that cannot be allocated returned 0x%08x", Status);
    HOST_CHECK_MSG(Completions == 1 && Forwarded == 0, "bus relations that cannot be allocated were not completed once");
    TestUsage(TRUE);
    TestUsage(FALSE);
    return HOST_CHECK_DONE();
}
