/*
 * PROJECT:     ReactOS Storage Stack / SCSIPORT storage port library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Adapter device object (FDO) support routines
 * COPYRIGHT:   Eric Kohl (eric.kohl@reactos.org)
 *              Aleksey Bragin (aleksey@reactos.org)
 *              2020 Victor Perevertkin (victor.perevertkin@reactos.org)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "scsiport.h"

#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

#define ADAPTER_COMPATIBLE_ID L"GEN_SCSIADAPTER"

/* Room for the name of the port with the highest number */
typedef WCHAR DOS_PORT_NAME[sizeof("\\??\\Scsi4294967295:")];

static
VOID
GetDosPortName(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _Out_ DOS_PORT_NAME *Buffer,
    _Out_ PUNICODE_STRING Name)
{
    RtlStringCbPrintfW(*Buffer, sizeof(*Buffer), L"\\??\\Scsi%lu:", Adapter->PortNumber);
    RtlInitUnicodeString(Name, *Buffer);
}

static
NTSTATUS
ConnectInterrupts(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter)
{
    PPORT_CONFIGURATION_INFORMATION Config = Adapter->PortConfig;
    KIRQL Irql[2] = { PASSIVE_LEVEL, PASSIVE_LEVEL };
    KINTERRUPT_MODE Mode[2];
    KAFFINITY Affinity[2];
    ULONG Vector[2];
    BOOLEAN Share;
    NTSTATUS Status;
    ULONG i;

    Adapter->InterruptLevel[0] = Config->BusInterruptLevel;
    Adapter->InterruptLevel[1] = Config->BusInterruptLevel2;
    Vector[0] = Config->BusInterruptVector;
    Vector[1] = Config->BusInterruptVector2;
    Mode[0] = Config->InterruptMode;
    Mode[1] = Config->InterruptMode2;
    Adapter->InterruptCount = (Config->BusInterruptLevel2 || Config->BusInterruptVector2) ? 2 : 1;

    for (i = 0; i < Adapter->InterruptCount; i++)
    {
        Vector[i] = HalGetInterruptVector(Config->AdapterInterfaceType,
                                          Config->SystemIoBusNumber,
                                          Adapter->InterruptLevel[i],
                                          Vector[i],
                                          &Irql[i],
                                          &Affinity[i]);
    }

    for (i = 0; i < Adapter->InterruptCount; i++)
    {
        Share = (Config->AdapterInterfaceType == MicroChannel) || (Mode[i] == LevelSensitive);

        Status = IoConnectInterrupt(&Adapter->Interrupt[i],
                                    ScsiPortIsr,
                                    Adapter,
                                    &Adapter->IrqLock,
                                    Vector[i],
                                    Irql[i],
                                    max(Irql[0], Irql[1]),
                                    Mode[i],
                                    Share,
                                    Affinity[i],
                                    FALSE);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("Could not connect interrupt %lu\n", Vector[i]);
            Adapter->Interrupt[i] = NULL;
            return Status;
        }
    }

    return STATUS_SUCCESS;
}

NTSTATUS
FdoCallHWInitialize(
    _In_ PSCSI_PORT_DEVICE_EXTENSION DeviceExtension)
{
    PPORT_CONFIGURATION_INFORMATION Config = DeviceExtension->PortConfig;
    BOOLEAN Initialized;
    NTSTATUS Status;
    KIRQL OldIrql;

    /* TODO: run miniports that have no interrupt, with a lock in place of the interrupt object */
    if (!DeviceExtension->HwInterrupt || (!Config->BusInterruptLevel && !Config->BusInterruptVector))
    {
        DPRINT1("The adapter has no interrupt\n");
        return STATUS_NOT_SUPPORTED;
    }

    Status = ConnectInterrupts(DeviceExtension);
    if (!NT_SUCCESS(Status))
        return Status;

    if (Config->NumberOfAccessRanges)
        DeviceExtension->IoAddress = (*Config->AccessRanges)[0].RangeStart.LowPart;

    DeviceExtension->Flags |= SCSI_PORT_DISCONNECT_ALLOWED;
    DeviceExtension->ActiveRequestCounter = -1;
    DeviceExtension->MapRegisters = DeviceExtension->AdapterObject && Config->Master && Config->NeedPhysicalAddresses;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    Initialized = KeSynchronizeExecution(DeviceExtension->Interrupt[0],
                                         DeviceExtension->HwInitialize,
                                         DeviceExtension->MiniPortDeviceExtension);

    if (Initialized && (DeviceExtension->InterruptData.Flags & SCSI_PORT_NOTIFICATION_NEEDED))
        ScsiPortDpcForIsr(NULL, DeviceExtension->Common.DeviceObject, NULL, NULL);

    KeLowerIrql(OldIrql);

    if (!Initialized)
    {
        DPRINT1("The miniport could not initialize the adapter\n");
        return STATUS_ADAPTER_HARDWARE_ERROR;
    }

    return STATUS_SUCCESS;
}

NTSTATUS
FdoStartAdapter(
    _In_ PSCSI_PORT_DEVICE_EXTENSION DeviceExtension)
{
    PDEVICE_OBJECT DeviceObject = DeviceExtension->Common.DeviceObject;
    UNICODE_STRING DosName;
    DOS_PORT_NAME Buffer;
    NTSTATUS Status;

    IoStartTimer(DeviceObject);

    GetDosPortName(DeviceExtension, &Buffer, &DosName);
    Status = IoCreateSymbolicLink(&DosName, &DeviceExtension->DeviceName);
    if (!NT_SUCCESS(Status))
        return Status;

    RegistryInitAdapterKey(DeviceExtension);

    InterlockedIncrement((PLONG)&IoGetConfigurationInformation()->ScsiPortCount);

    /* The adapter works without its interface too */
    Status = IoRegisterDeviceInterface(DeviceObject, &StoragePortClassGuid, NULL, &DeviceExtension->InterfaceName);
    if (NT_SUCCESS(Status))
        Status = IoSetDeviceInterfaceState(&DeviceExtension->InterfaceName, TRUE);

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("The adapter has no device interface. Status 0x%x\n", Status);
    }

    DeviceExtension->DeviceStarted = TRUE;
    return STATUS_SUCCESS;
}

static
VOID
FreeAdapterMemory(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter)
{
    PMAPPED_ADDRESS Mapping;
    ULONG i;

    /* TODO: delete the logical units */
    if (Adapter->Buses)
    {
        for (i = 0; i < Adapter->NumberOfBuses; i++)
        {
            if (Adapter->Buses[i].RegistryMapKey)
            {
                ZwDeleteKey(Adapter->Buses[i].RegistryMapKey);
                ZwClose(Adapter->Buses[i].RegistryMapKey);
            }
        }

        ExFreePoolWithTag(Adapter->Buses, TAG_SCSIPORT);
    }

    if (Adapter->PortConfig)
        ExFreePoolWithTag(Adapter->PortConfig, TAG_SCSIPORT);

    if (Adapter->SrbExtensionBuffer && Adapter->CommonBufferLength)
    {
        if (Adapter->AdapterObject)
        {
            HalFreeCommonBuffer(Adapter->AdapterObject,
                                Adapter->CommonBufferLength,
                                Adapter->PhysicalAddress,
                                Adapter->SrbExtensionBuffer,
                                FALSE);
        }
        else
        {
            ExFreePoolWithTag(Adapter->SrbExtensionBuffer, TAG_SCSIPORT);
        }
    }

    if (Adapter->SrbInfo)
        ExFreePoolWithTag(Adapter->SrbInfo, TAG_SCSIPORT);

    while (Adapter->MappedAddressList)
    {
        Mapping = Adapter->MappedAddressList;
        Adapter->MappedAddressList = Mapping->NextMappedAddress;
        MmUnmapIoSpace(Mapping->MappedAddress, Mapping->NumberOfBytes);
        ExFreePoolWithTag(Mapping, TAG_SCSIPORT);
    }
}

NTSTATUS
FdoRemoveAdapter(
    _In_ PSCSI_PORT_DEVICE_EXTENSION DeviceExtension)
{
    PDEVICE_OBJECT DeviceObject = DeviceExtension->Common.DeviceObject;
    UNICODE_STRING DosName;
    DOS_PORT_NAME Buffer;
    KIRQL OldIrql;
    ULONG i;

    IoStopTimer(DeviceObject);

    /* From here on no DPC uses the interrupt or sets the timer of the miniport */
    KeAcquireSpinLock(&DeviceExtension->SpinLock, &OldIrql);
    DeviceExtension->Removing = TRUE;
    KeReleaseSpinLock(&DeviceExtension->SpinLock, OldIrql);
    KeCancelTimer(&DeviceExtension->MiniportTimer);

    if (DeviceExtension->InterfaceName.Buffer)
    {
        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&DeviceExtension->InterfaceName, FALSE)))
        {
            DPRINT1("Could not disable %wZ\n", &DeviceExtension->InterfaceName);
        }

        RtlFreeUnicodeString(&DeviceExtension->InterfaceName);
    }

    GetDosPortName(DeviceExtension, &Buffer, &DosName);
    IoDeleteSymbolicLink(&DosName);

    if (DeviceExtension->DeviceStarted)
        InterlockedDecrement((PLONG)&IoGetConfigurationInformation()->ScsiPortCount);

    for (i = 0; i < DeviceExtension->InterruptCount; i++)
    {
        if (DeviceExtension->Interrupt[i])
            IoDisconnectInterrupt(DeviceExtension->Interrupt[i]);
    }

    /* Nothing queues a DPC any more, wait for those that are left */
    KeFlushQueuedDpcs();

    FreeAdapterMemory(DeviceExtension);

    if (DeviceExtension->Common.LowerDevice)
        IoDetachDevice(DeviceExtension->Common.LowerDevice);

    IoDeleteDevice(DeviceObject);
    return STATUS_SUCCESS;
}

static
ULONG
ListUnits(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _Inout_opt_ PDEVICE_RELATIONS Relations)
{
    PSCSI_PORT_LUN_EXTENSION Unit;
    PLIST_ENTRY Head, Entry;
    ULONG i, Count = 0;

    for (i = 0; i < Adapter->NumberOfBuses; i++)
    {
        Head = &Adapter->Buses[i].LunsListHead;
        for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
        {
            if (Relations)
            {
                Unit = CONTAINING_RECORD(Entry, SCSI_PORT_LUN_EXTENSION, LunEntry);
                ObReferenceObject(Unit->Common.DeviceObject);
                Relations->Objects[Count] = Unit->Common.DeviceObject;
            }

            Count++;
        }
    }

    return Count;
}

static
NTSTATUS
QueryBusRelations(
    _In_ PSCSI_PORT_DEVICE_EXTENSION Adapter,
    _Inout_ PIRP Irp)
{
    PDEVICE_RELATIONS Relations;
    ULONG Count;

    FdoScanAdapter(Adapter);
    Count = ListUnits(Adapter, NULL);

    /* No filter driver above has given relations of its own */
    ASSERT(Irp->IoStatus.Information == 0);

    Relations = ExAllocatePoolWithTag(PagedPool,
                                      FIELD_OFFSET(DEVICE_RELATIONS, Objects[max(Count, 1)]),
                                      TAG_SCSIPORT);
    if (!Relations)
        return STATUS_INSUFFICIENT_RESOURCES;

    Relations->Count = ListUnits(Adapter, Relations);
    Irp->IoStatus.Information = (ULONG_PTR)Relations;
    return STATUS_SUCCESS;
}

static
NTSTATUS
AddCompatibleId(
    _Inout_ PIRP Irp)
{
    PWCHAR Ids = (PWCHAR)Irp->IoStatus.Information;
    PWCHAR End = Ids;
    PWCHAR NewIds;
    SIZE_T Length;

    while (End && *End)
        End += wcslen(End) + 1;

    Length = (End - Ids) * sizeof(WCHAR);

    /* The last string is followed by the terminator of the list */
    NewIds = ExAllocatePoolZero(PagedPool, Length + sizeof(ADAPTER_COMPATIBLE_ID) + sizeof(UNICODE_NULL), TAG_SCSIPORT);
    if (!NewIds)
        return STATUS_INSUFFICIENT_RESOURCES;

    if (Ids)
    {
        RtlCopyMemory(NewIds, Ids, Length);
        ExFreePool(Ids);
    }

    RtlCopyMemory((PUCHAR)NewIds + Length, ADAPTER_COMPATIBLE_ID, sizeof(ADAPTER_COMPATIBLE_ID));
    Irp->IoStatus.Information = (ULONG_PTR)NewIds;
    return STATUS_SUCCESS;
}

VOID
SpiAdjustUsageCount(
    _Inout_ PSCSI_PORT_USAGE_COUNTS Usage,
    _In_ PIO_STACK_LOCATION Stack)
{
    volatile LONG *Counter;

    ASSERT(Stack->MajorFunction == IRP_MJ_PNP && Stack->MinorFunction == IRP_MN_DEVICE_USAGE_NOTIFICATION);

    switch (Stack->Parameters.UsageNotification.Type)
    {
        case DeviceUsageTypePaging:
            Counter = &Usage->PagingFiles;
            break;

        case DeviceUsageTypeHibernation:
            Counter = &Usage->HibernationFiles;
            break;

        case DeviceUsageTypeDumpFile:
            Counter = &Usage->DumpFiles;
            break;

        default:
            return;
    }

    IoAdjustPagingPathCount(Counter, Stack->Parameters.UsageNotification.InPath);
    ASSERT(*Counter >= 0);
}

BOOLEAN
SpiIsInUsagePath(
    _In_ PSCSI_PORT_USAGE_COUNTS Usage)
{
    return (BOOLEAN)(Usage->PagingFiles != 0 || Usage->HibernationFiles != 0 || Usage->DumpFiles != 0);
}

NTSTATUS
SpiSendDeviceUsageNotification(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ DEVICE_USAGE_NOTIFICATION_TYPE Type,
    _In_ BOOLEAN InPath)
{
    PDEVICE_OBJECT TopOfStack;
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    TopOfStack = IoGetAttachedDeviceReference(DeviceObject);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, TopOfStack, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
    {
        ObDereferenceObject(TopOfStack);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_DEVICE_USAGE_NOTIFICATION;
    Stack->Parameters.UsageNotification.InPath = InPath;
    Stack->Parameters.UsageNotification.Type = Type;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;

    Status = IoCallDriver(TopOfStack, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }

    ObDereferenceObject(TopOfStack);
    return Status;
}

NTSTATUS
FdoDispatchPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PSCSI_PORT_DEVICE_EXTENSION Adapter = DeviceObject->DeviceExtension;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Forward = FALSE;

    ASSERT(Adapter->Common.IsFDO);

    switch (Stack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            /* TODO: start adapters that the PnP manager finds, those of legacy miniports run already */
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            Forward = TRUE;
            if (Stack->Parameters.QueryDeviceRelations.Type == BusRelations)
            {
                Status = QueryBusRelations(Adapter, Irp);
                Forward = NT_SUCCESS(Status);
                if (Forward)
                    Irp->IoStatus.Status = Status;
            }
            break;

        case IRP_MN_DEVICE_USAGE_NOTIFICATION:
            if (!IoForwardIrpSynchronously(Adapter->Common.LowerDevice, Irp))
            {
                Status = STATUS_UNSUCCESSFUL;
                break;
            }

            Status = Irp->IoStatus.Status;
            if (NT_SUCCESS(Status))
                SpiAdjustUsageCount(&Adapter->Usage, Stack);
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            Forward = TRUE;
            if (SpiIsInUsagePath(&Adapter->Usage))
            {
                Irp->IoStatus.Information |= PNP_DEVICE_NOT_DISABLEABLE;
                Irp->IoStatus.Status = STATUS_SUCCESS;
            }
            break;

        case IRP_MN_QUERY_ID:
            Forward = Stack->Parameters.QueryId.IdType != BusQueryCompatibleIDs;
            if (!Forward)
            {
                Irp->IoStatus.Information = 0;
                IoForwardIrpSynchronously(Adapter->Common.LowerDevice, Irp);
                Status = AddCompatibleId(Irp);
            }
            break;

        /* TODO: stop and remove the adapter */
        default:
            Forward = TRUE;
            break;
    }

    if (Forward)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return IoCallDriver(Adapter->Common.LowerDevice, Irp);
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
