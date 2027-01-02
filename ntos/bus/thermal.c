/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI thermal zones and the devices that cool them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <wdmguid.h>
#include <wmistr.h>
#include <wmidata.h>
#include <libernt/drivers/acpi/acpithermal.h>

#define THERMAL_NO_TRIP     MAXULONG
#define THERMAL_ICE_POINT   2732
#define THERMAL_NO_LIMIT    100
#define THERMAL_TOLERANCE   5

typedef struct _BUS_COOLER
{
    LIST_ENTRY ZoneLink, DeviceLink;
    PBUS_DEVICE Zone, Device;
    PVOID Request;
    BOOLEAN Listed, Wanted, Engaged;
    UCHAR Limit;
} BUS_COOLER, *PBUS_COOLER;

/* Taken after a device or bus lock and before the AML lock; it covers every cooler and its lists */
static KMUTEX LbpCoolingMutex;

VOID
LbpInitializeCooling(VOID)
{
    KeInitializeMutex(&LbpCoolingMutex, 0);
}

VOID
LbpAcquireCooling(VOID)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&LbpCoolingMutex, Executive, KernelMode, FALSE, NULL);
}

VOID
LbpReleaseCooling(VOID)
{
    ASSERT(LbpCoolingMutex.OwnerThread == KeGetCurrentThread());
    KeReleaseMutex(&LbpCoolingMutex, FALSE);
}

static VOID
LbpOpenThermal(AML_CONTEXT *Context, BUS_HEAP *Heap, PBUS_DEVICE Device)
{
    ASSERT(LbpAmlOwned());
    LbpOpenContext(Context, Heap);
    Context->EventDevice = Device->Parent;
}

static BOOLEAN
LbpThermalNumber(AML_CONTEXT *Context, AML_NODE *Node, PCSTR Name, PULONG Number)
{
    AML_VALUE Value;

    if (!AmlEvaluate(Context, AmlChild(Node, Name), NULL, 0, &Value) || Value.Kind != AmlInteger || Value.Number >= MAXULONG)
        return FALSE;
    *Number = (ULONG)Value.Number;
    return TRUE;
}

/* Firmware reports a trip point that it does not use as zero or as all ones */
static ULONG
LbpTripPoint(AML_CONTEXT *Context, AML_NODE *Node, PCSTR Name)
{
    ULONG Number;

    return LbpThermalNumber(Context, Node, Name, &Number) && Number > THERMAL_ICE_POINT ? Number : THERMAL_NO_TRIP;
}

static NTSTATUS
LbpReadZone(PBUS_DEVICE Zone, PACPI_THERMAL_INFORMATION_EX Information)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE List;
    CHAR Name[] = "_AC0";
    ULONG Index, Number;
    BOOLEAN Read;

    RtlZeroMemory(Information, sizeof(*Information));
    for (Index = 0; Index < MAX_ACTIVE_COOLING_LEVELS; ++Index)
        Information->ActiveTripPoint[Index] = THERMAL_NO_TRIP;
    LbpAcquireAml();
    if (!Zone->Node || Zone->AmlStopping)
    {
        LbpReleaseAml();
        return STATUS_DELETE_PENDING;
    }
    /* The stamp goes first: a change reported while the objects are read has to end the next wait at once */
    Information->ThermalStamp = (ULONG)ReadAcquire(&Zone->Thermal.Stamp);
    LbpOpenThermal(&Context, &Heap, Zone);
    /* A temperature that cannot be read now is the last one that could: an error would end the watch over the zone */
    Read = LbpThermalNumber(&Context, Zone->Node, "_TMP", &Zone->Thermal.Temperature);
    if (!Read && Zone->AmlStopping)
    {
        LbpFreeHeap(&Heap);
        LbpReleaseAml();
        return STATUS_DELETE_PENDING;
    }
    if (Read == Zone->Thermal.Unread)
        DPRINT1("ACPI: thermal zone %.4s %s, error %u\n", Zone->Node->Name, Read ? "is read again" : "cannot be read", Context.Error);
    Zone->Thermal.Unread = !Read;
    Information->CurrentTemperature = Zone->Thermal.Temperature;
    Information->PassiveTripPoint = LbpTripPoint(&Context, Zone->Node, "_PSV");
    Information->ThermalStandbyTripPoint = LbpTripPoint(&Context, Zone->Node, "_CR3");
    Information->S4TransitionTripPoint = LbpTripPoint(&Context, Zone->Node, "_HOT");
    Information->CriticalTripPoint = LbpTripPoint(&Context, Zone->Node, "_CRT");
    for (Index = 0; Index < MAX_ACTIVE_COOLING_LEVELS; ++Index)
    {
        Name[3] = (CHAR)('0' + Index);
        if (!AmlChild(Zone->Node, Name))
            break;
        Information->ActiveTripPoint[Index] = LbpTripPoint(&Context, Zone->Node, Name);
    }
    Information->ActiveTripPointCount = (UCHAR)Index;
    if (LbpThermalNumber(&Context, Zone->Node, "_TC1", &Number))
        Information->ThermalConstant1 = Number;
    if (LbpThermalNumber(&Context, Zone->Node, "_TC2", &Number))
        Information->ThermalConstant2 = Number;
    if (LbpThermalNumber(&Context, Zone->Node, "_TSP", &Number))
        Information->SamplingPeriod = Number;
    if (LbpThermalNumber(&Context, Zone->Node, "_MTL", &Number) && Number <= THERMAL_NO_LIMIT)
        Information->MinimumThrottle = Number;
    if (LbpThermalNumber(&Context, Zone->Node, "_TZP", &Number) && Number <= MAXULONG / 100)
        Information->PollingPeriod = Number * 100;
    Information->PassiveCoolingDevicesPresent =
        AmlEvaluate(&Context, AmlChild(Zone->Node, "_PSL"), NULL, 0, &List) && List.Kind == AmlPackage && List.Size != 0;
    LbpFreeHeap(&Heap);
    LbpReleaseAml();
    return STATUS_SUCCESS;
}

NTSTATUS
LbpThermalWmi(PBUS_DEVICE Zone, PIRP Irp)
{
    static const GUID Guid = MSAcpi_ThermalZoneTemperatureGuid;
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Size = Stack->Parameters.WMI.BufferSize;
    PVOID Buffer = Stack->Parameters.WMI.Buffer;
    PWMIREGINFOW Registration = Buffer;
    PWNODE_ALL_DATA All = Buffer;
    PWNODE_SINGLE_INSTANCE Single = Buffer;
    MSAcpi_ThermalZoneTemperature Data = {0};
    ACPI_THERMAL_INFORMATION_EX Info;
    ULONG Offset, Index;
    NTSTATUS Status;

    if (Stack->Parameters.WMI.ProviderId != (ULONG_PTR)Zone->Self)
        return Irp->IoStatus.Status;
    Irp->IoStatus.Information = 0;
    if (Stack->MinorFunction == IRP_MN_REGINFO_EX || Stack->MinorFunction == IRP_MN_REGINFO)
    {
        if (!Buffer || Size < sizeof(*Registration))
        {
            if (Buffer && Size >= sizeof(ULONG))
                *(PULONG)Buffer = sizeof(*Registration);
            return STATUS_BUFFER_TOO_SMALL;
        }
        RtlZeroMemory(Registration, sizeof(*Registration));
        Registration->BufferSize = sizeof(*Registration);
        Registration->GuidCount = 1;
        Registration->WmiRegGuid[0].Guid = Guid;
        Registration->WmiRegGuid[0].Flags = WMIREG_FLAG_INSTANCE_PDO;
        Registration->WmiRegGuid[0].InstanceCount = 1;
        Registration->WmiRegGuid[0].Pdo = (ULONG_PTR)Zone->Self;
        if (Stack->MinorFunction == IRP_MN_REGINFO_EX)
            ObReferenceObject(Zone->Self);
        Irp->IoStatus.Information = sizeof(*Registration);
        return STATUS_SUCCESS;
    }
    if (Stack->MinorFunction != IRP_MN_QUERY_ALL_DATA && Stack->MinorFunction != IRP_MN_QUERY_SINGLE_INSTANCE)
        return STATUS_NOT_SUPPORTED;
    if (!Stack->Parameters.WMI.DataPath || !IsEqualGUID((LPCGUID)Stack->Parameters.WMI.DataPath, &Guid))
        return STATUS_WMI_GUID_NOT_FOUND;
    if (!Buffer || Size < sizeof(WNODE_TOO_SMALL))
        return STATUS_BUFFER_TOO_SMALL;
    if (Stack->MinorFunction == IRP_MN_QUERY_ALL_DATA)
    {
        Offset = ALIGN_UP_BY(sizeof(*All), sizeof(ULONGLONG));
    }
    else
    {
        if (Size < sizeof(*Single) || Single->DataBlockOffset < FIELD_OFFSET(WNODE_SINGLE_INSTANCE, VariableData))
            return STATUS_INVALID_PARAMETER;
        if (Single->InstanceIndex)
            return STATUS_WMI_INSTANCE_NOT_FOUND;
        Offset = Single->DataBlockOffset;
    }
    if (Offset > MAXULONG - sizeof(Data))
        return STATUS_INVALID_PARAMETER;
    if (Size < Offset + sizeof(Data))
    {
        PWNODE_TOO_SMALL Small = Buffer;
        Small->WnodeHeader.Flags = WNODE_FLAG_TOO_SMALL;
        Small->WnodeHeader.BufferSize = sizeof(*Small);
        Small->SizeNeeded = Offset + sizeof(Data);
        Irp->IoStatus.Information = sizeof(*Small);
        return STATUS_SUCCESS;
    }
    Status = LbpReadZone(Zone, &Info);
    if (!NT_SUCCESS(Status))
        return Status;
    Data.ThermalStamp = Info.ThermalStamp;
    Data.ThermalConstant1 = Info.ThermalConstant1;
    Data.ThermalConstant2 = Info.ThermalConstant2;
    Data.SamplingPeriod = Info.SamplingPeriod;
    Data.CurrentTemperature = Info.CurrentTemperature;
    Data.PassiveTripPoint = Info.PassiveTripPoint == THERMAL_NO_TRIP ? 0 : Info.PassiveTripPoint;
    Data.CriticalTripPoint = Info.CriticalTripPoint == THERMAL_NO_TRIP ? 0 : Info.CriticalTripPoint;
    Data.ActiveTripPointCount = min(Info.ActiveTripPointCount, RTL_NUMBER_OF(Data.ActiveTripPoint));
    for (Index = 0; Index < Data.ActiveTripPointCount; ++Index)
        if (Info.ActiveTripPoint[Index] != THERMAL_NO_TRIP)
            Data.ActiveTripPoint[Index] = Info.ActiveTripPoint[Index];

    if (Stack->MinorFunction == IRP_MN_QUERY_ALL_DATA)
    {
        All->WnodeHeader.Flags |= WNODE_FLAG_FIXED_INSTANCE_SIZE;
        All->DataBlockOffset = Offset;
        All->InstanceCount = 1;
        All->OffsetInstanceNameOffsets = 0;
        All->FixedInstanceSize = sizeof(Data);
    }
    else
        Single->SizeDataBlock = sizeof(Data);
    RtlCopyMemory((PUCHAR)Buffer + Offset, &Data, sizeof(Data));
    ((PWNODE_HEADER)Buffer)->BufferSize = Offset + sizeof(Data);
    Irp->IoStatus.Information = Offset + sizeof(Data);
    return STATUS_SUCCESS;
}


static NTSTATUS
LbpAnswerZone(PBUS_DEVICE Zone, PIRP Irp)
{
    ULONG Out = IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.OutputBufferLength;
    PTHERMAL_INFORMATION Legacy = Irp->AssociatedIrp.SystemBuffer;
    ACPI_THERMAL_INFORMATION_EX Information;
    NTSTATUS Status;

    ASSERT(Legacy != NULL);
    ASSERT(Out >= sizeof(*Legacy));
    Status = LbpReadZone(Zone, &Information);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Out >= sizeof(Information))
    {
        RtlCopyMemory(Legacy, &Information, sizeof(Information));
        Irp->IoStatus.Information = sizeof(Information);
        return STATUS_SUCCESS;
    }
    RtlZeroMemory(Legacy, sizeof(*Legacy));
    Legacy->ThermalStamp = Information.ThermalStamp;
    Legacy->ThermalConstant1 = Information.ThermalConstant1;
    Legacy->ThermalConstant2 = Information.ThermalConstant2;
    Legacy->Processors = KeQueryActiveProcessors();
    Legacy->SamplingPeriod = Information.SamplingPeriod;
    Legacy->CurrentTemperature = Information.CurrentTemperature;
    Legacy->PassiveTripPoint = Information.PassiveTripPoint;
    Legacy->CriticalTripPoint = Information.CriticalTripPoint;
    Legacy->ActiveTripPointCount = Information.ActiveTripPointCount;
    RtlCopyMemory(Legacy->ActiveTripPoint, Information.ActiveTripPoint, sizeof(Legacy->ActiveTripPoint));
    Irp->IoStatus.Information = sizeof(*Legacy);
    return STATUS_SUCCESS;
}

static VOID NTAPI
LbpCancelZone(PDEVICE_OBJECT Object, PIRP Irp)
{
    UNREFERENCED_PARAMETER(Object);
    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
    IoReleaseCancelSpinLock(Irp->CancelIrql);
    Irp->IoStatus.Status = STATUS_CANCELLED;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

/* A query waits while its stamp is the zone's; both are compared under the lock that a change takes to move the stamp */
static NTSTATUS
LbpAwaitZone(PBUS_DEVICE Zone, PIRP Irp, ULONG Stamp)
{
    BUS_THERMAL *Thermal = &Zone->Thermal;
    NTSTATUS Status = STATUS_SUCCESS;
    PDRIVER_CANCEL Cancel;
    KIRQL Irql;

    IoAcquireCancelSpinLock(&Irql);
    if (Thermal->Removed)
        Status = STATUS_NO_SUCH_DEVICE;
    else if (Irp->Cancel)
        Status = STATUS_CANCELLED;
    else if (Stamp == (ULONG)Thermal->Stamp)
    {
        IoMarkIrpPending(Irp);
        InsertTailList(&Thermal->Irps, &Irp->Tail.Overlay.ListEntry);
        Cancel = IoSetCancelRoutine(Irp, LbpCancelZone);
        ASSERT(!Cancel);
        DBG_UNREFERENCED_LOCAL_VARIABLE(Cancel);
        Status = STATUS_PENDING;
    }
    IoReleaseCancelSpinLock(Irql);
    return Status == STATUS_SUCCESS ? LbpAnswerZone(Zone, Irp) : Status;
}

static VOID
LbpTakeZoneIrps(BUS_THERMAL *Thermal, PLIST_ENTRY Irps)
{
    PDRIVER_CANCEL Cancel;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    InitializeListHead(Irps);
    while (!IsListEmpty(&Thermal->Irps))
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&Thermal->Irps), IRP, Tail.Overlay.ListEntry);
        Cancel = IoSetCancelRoutine(Irp, NULL);
        ASSERT(Cancel == LbpCancelZone);
        DBG_UNREFERENCED_LOCAL_VARIABLE(Cancel);
        InsertTailList(Irps, &Irp->Tail.Overlay.ListEntry);
    }
}

static VOID
LbpZoneChanged(PBUS_DEVICE Zone)
{
    LIST_ENTRY Irps;
    PIRP Irp;
    KIRQL Irql;

    ASSERT(!LbpAmlOwned());
    IoAcquireCancelSpinLock(&Irql);
    InterlockedIncrement(&Zone->Thermal.Stamp);
    LbpTakeZoneIrps(&Zone->Thermal, &Irps);
    IoReleaseCancelSpinLock(Irql);
    while (!IsListEmpty(&Irps))
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&Irps), IRP, Tail.Overlay.ListEntry);
        Irp->IoStatus.Information = 0;
        Irp->IoStatus.Status = LbpAnswerZone(Zone, Irp);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
}

VOID
LbpNotifyThermal(PBUS_DEVICE Zone, ULONG Code)
{
    /* Temperature, trip points and device lists; 0x83 is about _TRT, which nothing here reads */
    if (Code < 0x80 || Code > 0x82 || !NT_SUCCESS(IoAcquireRemoveLock(&Zone->RemoveLock, Zone)))
        return;
    LbpZoneChanged(Zone);
    IoReleaseRemoveLock(&Zone->RemoveLock, Zone);
}

VOID
LbpCreateThermal(PBUS_DEVICE Zone)
{
    ASSERT(!Zone->Thermal.Present);
    ASSERT(IsListEmpty(&Zone->Thermal.Irps));
    Zone->Thermal.Stamp = 1;
    Zone->Thermal.Present = TRUE;
}

VOID
LbpStopThermal(PBUS_DEVICE Zone, BOOLEAN Removed)
{
    LIST_ENTRY Irps;
    PIRP Irp;
    KIRQL Irql;

    ASSERT(Zone->Thermal.Present);
    InitializeListHead(&Irps);
    IoAcquireCancelSpinLock(&Irql);
    Zone->Thermal.Removed = Removed;
    if (Removed)
        LbpTakeZoneIrps(&Zone->Thermal, &Irps);
    IoReleaseCancelSpinLock(Irql);
    while (!IsListEmpty(&Irps))
    {
        Irp = CONTAINING_RECORD(RemoveHeadList(&Irps), IRP, Tail.Overlay.ListEntry);
        Irp->IoStatus.Status = STATUS_NO_SUCH_DEVICE;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }
}

static BOOLEAN
LbpCoolingWanted(PBUS_DEVICE Device)
{
    PLIST_ENTRY Link;

    ASSERT(LbpCoolingMutex.OwnerThread == KeGetCurrentThread());
    for (Link = Device->Coolers.Flink; Link != &Device->Coolers; Link = Link->Flink)
    {
        if (CONTAINING_RECORD(Link, BUS_COOLER, DeviceLink)->Engaged)
            return TRUE;
    }
    return Device->CoolingAsked;
}

/* Like Windows 11, this leaves the speed of a fan to the firmware: _FSL is never called, _FIF and _FPS are not read */
static NTSTATUS
LbpDriveCooler(PBUS_DEVICE Device)
{
    BOOLEAN On = LbpCoolingWanted(Device);
    NTSTATUS Status;

    ASSERT(!Device->Pci && !Device->Fdo);
    /* Only LbpDeleteChild takes the node away, and it holds the cooling lock for that */
    if (!Device->Node)
        return STATUS_NO_SUCH_DEVICE;
    Status = LbpSetPower(Device, On ? PowerDeviceD0 : PowerDeviceD3, FALSE);
    if (!NT_SUCCESS(Status))
        DPRINT1("ACPI: cooling device %ws could not be turned %s: 0x%08lx\n", Device->Names->Ids[BusQueryDeviceID], On ? "on" : "off", Status);
    return Status;
}

/* A power-up outside the cooling policy leaves the device on; it gets the state that the zones want back */
VOID
LbpCoolerPowered(PBUS_DEVICE Device)
{
    LbpAcquireCooling();
    if (!Device->Pci && Device->Fan && (Device->CoolingAsked || !IsListEmpty(&Device->Coolers)))
        (void)LbpDriveCooler(Device);
    LbpReleaseCooling();
}

/* No fan keeps its speed over a sleep, and no zone reported a temperature meanwhile */
VOID
LbpWakeThermal(PBUS_DEVICE Bus)
{
    PLIST_ENTRY Link;
    PBUS_DEVICE Device;

    PAGED_CODE();
    ASSERT(Bus->Fdo && !Bus->Pci);
    ASSERT(!LbpAmlOwned());
    KeWaitForSingleObject(&Bus->Lock, Executive, KernelMode, FALSE, NULL);
    for (Link = Bus->Children.Flink; Link != &Bus->Children; Link = Link->Flink)
    {
        Device = CONTAINING_RECORD(Link, BUS_DEVICE, Link);
        if (Device->Fan)
        {
            LbpForgetPower(Device);
            LbpCoolerPowered(Device);
        }
        if (Device->Thermal.Present)
            LbpZoneChanged(Device);
    }
    KeReleaseMutex(&Bus->Lock, FALSE);
}

/* A request keeps the interface its target had when it was made, so one that supports nothing is made again later */
static BOOLEAN
LbpCoolerRequest(PBUS_COOLER Cooler, PO_THERMAL_REQUEST_TYPE Type)
{
    COUNTED_REASON_CONTEXT Reason = {0};

    if (!Cooler->Request)
    {
        Reason.Version = POWER_REQUEST_CONTEXT_VERSION;
        Reason.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
        RtlInitUnicodeString(&Reason.SimpleString, L"ACPI thermal zone");
        if (!NT_SUCCESS(PoCreateThermalRequest(&Cooler->Request, Cooler->Device->Physical, Cooler->Zone->Physical, &Reason, 0)))
        {
            Cooler->Request = NULL;
            return FALSE;
        }
    }
    if (PoGetThermalRequestSupport(Cooler->Request, Type))
        return TRUE;
    if (!PoGetThermalRequestSupport(Cooler->Request, Type == PoThermalRequestActive ? PoThermalRequestPassive : PoThermalRequestActive))
    {
        PoDeleteThermalRequest(Cooler->Request);
        Cooler->Request = NULL;
    }
    return FALSE;
}

/* The driver of a started device owns its power; without a cooling interface there is nothing to ask that driver for */
static NTSTATUS
LbpEngageCooler(PBUS_COOLER Cooler, BOOLEAN On)
{
    Cooler->Engaged = On;
    if (!Cooler->Device->Fan)
    {
        if (LbpCoolerRequest(Cooler, PoThermalRequestActive))
            return PoSetThermalActiveCooling(Cooler->Request, On);
        if (Cooler->Device->Pci || Cooler->Device->Started)
            return STATUS_NOT_SUPPORTED;
    }
    return LbpDriveCooler(Cooler->Device);
}

static VOID
LbpDeleteCooler(PBUS_COOLER Cooler)
{
    ASSERT(LbpCoolingMutex.OwnerThread == KeGetCurrentThread());
    RemoveEntryList(&Cooler->ZoneLink);
    RemoveEntryList(&Cooler->DeviceLink);
    if (Cooler->Request)
        PoDeleteThermalRequest(Cooler->Request);
    ExFreePoolWithTag(Cooler, BUS_TAG);
}

/* A device that goes away leaves every zone, and a zone that goes away leaves its devices in the state they are in */
VOID
LbpForgetCooling(PBUS_DEVICE Device)
{
    ASSERT(LbpCoolingMutex.OwnerThread == KeGetCurrentThread());
    ASSERT(Device->Pci || !Device->Node);
    while (!IsListEmpty(&Device->Thermal.Coolers))
        LbpDeleteCooler(CONTAINING_RECORD(Device->Thermal.Coolers.Flink, BUS_COOLER, ZoneLink));
    while (!IsListEmpty(&Device->Coolers))
        LbpDeleteCooler(CONTAINING_RECORD(Device->Coolers.Flink, BUS_COOLER, DeviceLink));
}

static PBUS_COOLER
LbpFindCooler(PBUS_DEVICE Zone, PBUS_DEVICE Device)
{
    PLIST_ENTRY Link;
    PBUS_COOLER Cooler;

    for (Link = Zone->Thermal.Coolers.Flink; Link != &Zone->Thermal.Coolers; Link = Link->Flink)
    {
        Cooler = CONTAINING_RECORD(Link, BUS_COOLER, ZoneLink);
        ASSERT(Cooler->Zone == Zone);
        if (Cooler->Device == Device)
            return Cooler;
    }
    Cooler = ExAllocatePoolWithTag(PagedPool, sizeof(*Cooler), BUS_TAG);
    if (!Cooler)
        return NULL;
    RtlZeroMemory(Cooler, sizeof(*Cooler));
    Cooler->Zone = Zone;
    Cooler->Device = Device;
    Cooler->Limit = THERMAL_NO_LIMIT;
    InsertTailList(&Zone->Thermal.Coolers, &Cooler->ZoneLink);
    InsertTailList(&Device->Coolers, &Cooler->DeviceLink);
    return Cooler;
}

static NTSTATUS
LbpListCoolers(AML_CONTEXT *Context, PBUS_DEVICE Zone, PCSTR Name, BOOLEAN Wanted)
{
    AML_VALUE List;
    PBUS_DEVICE Device;
    PBUS_COOLER Cooler;
    ULONG I;

    if (!AmlEvaluate(Context, AmlChild(Zone->Node, Name), NULL, 0, &List) || List.Kind != AmlPackage)
        return STATUS_ACPI_INVALID_DATA;
    for (I = 0; I < List.Size; ++I)
    {
        if (List.Items[I].Kind != AmlReference || !List.Items[I].Object)
            return STATUS_ACPI_INVALID_DATA;
        Device = LbpController(List.Items[I].Object);
        if (!Device || Device->Fdo)
            continue;
        Cooler = LbpFindCooler(Zone, Device);
        if (!Cooler)
            return STATUS_INSUFFICIENT_RESOURCES;
        Cooler->Listed = TRUE;
        if (Wanted)
            Cooler->Wanted = TRUE;
    }
    return STATUS_SUCCESS;
}

static VOID
LbpUnlistCoolers(PBUS_DEVICE Zone)
{
    PLIST_ENTRY Link;

    for (Link = Zone->Thermal.Coolers.Flink; Link != &Zone->Thermal.Coolers; Link = Link->Flink)
    {
        PBUS_COOLER Cooler = CONTAINING_RECORD(Link, BUS_COOLER, ZoneLink);
        Cooler->Listed = Cooler->Wanted = FALSE;
    }
}

/* _AC0 is the hottest trip point: level N runs the devices of _ALN and of every list after it */
static NTSTATUS
LbpRunCoolers(PBUS_DEVICE Zone, ULONG Level)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    CHAR Name[] = "_AL0";
    PLIST_ENTRY Link, Next;
    PBUS_COOLER Cooler;
    ULONG Index, Lists = 0, Reached = 0, Running = 0;
    BOOLEAN Complete;
    NTSTATUS Status = STATUS_SUCCESS, Result;

    LbpAcquireCooling();
    LbpUnlistCoolers(Zone);
    LbpAcquireAml();
    if (!Zone->Node || Zone->AmlStopping)
    {
        LbpReleaseAml();
        LbpReleaseCooling();
        return STATUS_DELETE_PENDING;
    }
    LbpOpenThermal(&Context, &Heap, Zone);
    for (Index = 0; Index < MAX_ACTIVE_COOLING_LEVELS; ++Index)
    {
        Name[3] = (CHAR)('0' + Index);
        if (!AmlChild(Zone->Node, Name))
            continue;
        ++Lists;
        Reached += Index >= Level;
        Result = LbpListCoolers(&Context, Zone, Name, Index >= Level);
        if (!NT_SUCCESS(Result) && NT_SUCCESS(Status))
            Status = Result;
    }
    LbpFreeHeap(&Heap);
    LbpReleaseAml();

    Complete = NT_SUCCESS(Status);
    for (Link = Zone->Thermal.Coolers.Flink; Link != &Zone->Thermal.Coolers; Link = Link->Flink)
    {
        Cooler = CONTAINING_RECORD(Link, BUS_COOLER, ZoneLink);
        if (!Cooler->Wanted)
            continue;
        Result = LbpEngageCooler(Cooler, TRUE);
        if (NT_SUCCESS(Result))
            ++Running;
        else if (Result != STATUS_NOT_SUPPORTED && NT_SUCCESS(Status))
            Status = Result;
    }
    /* With a list that could not be read, a device that has to keep running looks like one to turn off */
    if (Complete && Lists)
    {
        for (Link = Zone->Thermal.Coolers.Flink; Link != &Zone->Thermal.Coolers; Link = Next)
        {
            Next = Link->Flink;
            Cooler = CONTAINING_RECORD(Link, BUS_COOLER, ZoneLink);
            /* A fan that firmware left on at boot is turned off as well; any other device only when it was turned on here */
            if (Cooler->Wanted || (!Cooler->Engaged && !(Cooler->Listed && Cooler->Device->Fan)))
                continue;
            Result = LbpEngageCooler(Cooler, FALSE);
            if (!NT_SUCCESS(Result) && Result != STATUS_NOT_SUPPORTED && NT_SUCCESS(Status))
                Status = Result;
            if (!Cooler->Listed && Cooler->Limit == THERMAL_NO_LIMIT)
                LbpDeleteCooler(Cooler);
        }
    }
    LbpReleaseCooling();
    if (!Lists)
        return STATUS_NOT_SUPPORTED;
    if (NT_SUCCESS(Status) && Reached && !Running)
        return STATUS_NO_SUCH_DEVICE;
    return Status;
}

static NTSTATUS
LbpLimitCoolers(PBUS_DEVICE Zone, UCHAR Limit)
{
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    PLIST_ENTRY Link;
    PBUS_COOLER Cooler;
    ULONG Limited = 0;
    BOOLEAN Complete;
    NTSTATUS Status, Result;

    ASSERT(Limit <= THERMAL_NO_LIMIT);
    LbpAcquireCooling();
    LbpUnlistCoolers(Zone);
    LbpAcquireAml();
    if (!Zone->Node || Zone->AmlStopping)
    {
        LbpReleaseAml();
        LbpReleaseCooling();
        return STATUS_DELETE_PENDING;
    }
    if (!AmlChild(Zone->Node, "_PSL"))
        Status = STATUS_NOT_SUPPORTED;
    else
    {
        LbpOpenThermal(&Context, &Heap, Zone);
        Status = LbpListCoolers(&Context, Zone, "_PSL", TRUE);
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();

    Complete = NT_SUCCESS(Status);
    for (Link = Zone->Thermal.Coolers.Flink; Link != &Zone->Thermal.Coolers; Link = Link->Flink)
    {
        UCHAR Target;

        Cooler = CONTAINING_RECORD(Link, BUS_COOLER, ZoneLink);
        if (!Cooler->Wanted && (!Complete || Cooler->Limit == THERMAL_NO_LIMIT))
            continue;
        Target = Cooler->Wanted ? Limit : THERMAL_NO_LIMIT;
        Result = LbpCoolerRequest(Cooler, PoThermalRequestPassive) ?
                 PoSetThermalPassiveCooling(Cooler->Request, Target) : STATUS_NOT_SUPPORTED;
        if (NT_SUCCESS(Result))
        {
            Cooler->Limit = Target;
            Limited += Cooler->Wanted;
        }
        else if (NT_SUCCESS(Status))
            Status = Result;
    }
    LbpReleaseCooling();
    if (Complete && Limited)
        return STATUS_SUCCESS;
    return NT_SUCCESS(Status) ? STATUS_NO_SUCH_DEVICE : Status;
}

/* _SCP may move the zone's trip points, so whoever waits for a change reads them again */
static NTSTATUS
LbpSetCoolingPolicy(PBUS_DEVICE Zone, UCHAR Mode)
{
    AML_VALUE Arguments[3] = {
        {.Kind = AmlInteger}, {.Kind = AmlInteger, .Number = THERMAL_TOLERANCE}, {.Kind = AmlInteger, .Number = THERMAL_TOLERANCE}
    };
    BUS_HEAP Heap = {0};
    AML_CONTEXT Context;
    AML_VALUE Result;
    AML_NODE *Method;
    BOOLEAN Set = FALSE;
    ULONG Count;

    LbpAcquireAml();
    if (!Zone->Node || Zone->AmlStopping)
    {
        LbpReleaseAml();
        return STATUS_DELETE_PENDING;
    }
    Method = AmlChild(Zone->Node, "_SCP");
    if (!Method)
    {
        LbpReleaseAml();
        return STATUS_SUCCESS;
    }
    Count = Method->Value.Kind == AmlMethod ? Method->Flags & 7 : 0;
    if (Count == 1 || Count == RTL_NUMBER_OF(Arguments))
    {
        Arguments[0].Number = Mode;
        LbpOpenThermal(&Context, &Heap, Zone);
        Set = AmlEvaluate(&Context, Method, Arguments, Count, &Result) != 0;
        LbpFreeHeap(&Heap);
    }
    LbpReleaseAml();
    if (!Set)
        return STATUS_ACPI_INVALID_DATA;
    LbpZoneChanged(Zone);
    return STATUS_SUCCESS;
}

NTSTATUS
LbpThermalControl(PBUS_DEVICE Zone, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG Code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG In = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG Out = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PUCHAR Buffer = Irp->AssociatedIrp.SystemBuffer;
    ACPI_THERMAL_INFORMATION_EX Information;
    NTSTATUS Status;

    ASSERT(Zone->Thermal.Present);
    if (Code != IOCTL_THERMAL_QUERY_INFORMATION && Code != IOCTL_THERMAL_READ_TEMPERATURE &&
        Code != IOCTL_THERMAL_SET_COOLING_POLICY && Code != IOCTL_RUN_ACTIVE_COOLING_METHOD &&
        Code != IOCTL_THERMAL_SET_PASSIVE_LIMIT)
        return STATUS_NOT_SUPPORTED;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return STATUS_INVALID_DEVICE_STATE;
    if (!Buffer || !In)
        return STATUS_BUFFER_TOO_SMALL;
    switch (Code)
    {
        case IOCTL_THERMAL_QUERY_INFORMATION:
            if (In < sizeof(ULONG) || Out < sizeof(THERMAL_INFORMATION))
                return STATUS_BUFFER_TOO_SMALL;
            return LbpAwaitZone(Zone, Irp, *(PULONG)Buffer);
        case IOCTL_THERMAL_READ_TEMPERATURE:
            if (In < sizeof(THERMAL_WAIT_READ) || Out < sizeof(ULONG))
                return STATUS_BUFFER_TOO_SMALL;
            /* FIXME: a temperature inside the band given is returned at once instead of when it leaves the band */
            Status = LbpReadZone(Zone, &Information);
            if (!NT_SUCCESS(Status))
                return Status;
            *(PULONG)Buffer = Information.CurrentTemperature;
            Irp->IoStatus.Information = sizeof(ULONG);
            return STATUS_SUCCESS;
        case IOCTL_THERMAL_SET_COOLING_POLICY:
            if (*Buffer != ACTIVE_COOLING && *Buffer != PASSIVE_COOLING)
                return STATUS_INVALID_PARAMETER;
            return LbpSetCoolingPolicy(Zone, *Buffer);
        case IOCTL_RUN_ACTIVE_COOLING_METHOD:
            if (*Buffer > MAX_ACTIVE_COOLING_LEVELS)
                return STATUS_INVALID_PARAMETER;
            return LbpRunCoolers(Zone, *Buffer);
        default:
            if (*Buffer > THERMAL_NO_LIMIT)
                return STATUS_INVALID_PARAMETER;
            return LbpLimitCoolers(Zone, *Buffer);
    }
}

static VOID
LbpAskCooling(PVOID Context, BOOLEAN Engaged)
{
    PBUS_DEVICE Device = Context;

    LbpAcquireCooling();
    Device->CoolingAsked = Engaged;
    (void)LbpDriveCooler(Device);
    LbpReleaseCooling();
}

NTSTATUS
LbpQueryCooling(PBUS_DEVICE Device, PIO_STACK_LOCATION Stack, PINTERFACE_REFERENCE Reference, PINTERFACE_DEREFERENCE Dereference)
{
    PTHERMAL_COOLING_INTERFACE Interface = (PVOID)Stack->Parameters.QueryInterface.Interface;

    ASSERT(Device->Fan && !Device->Pci);
    if (!Interface || Stack->Parameters.QueryInterface.Size < sizeof(*Interface) ||
        Stack->Parameters.QueryInterface.Version != THERMAL_COOLING_INTERFACE_VERSION)
        return STATUS_NOT_SUPPORTED;
    RtlZeroMemory(Interface, sizeof(*Interface));
    Interface->Size = sizeof(*Interface);
    Interface->Version = THERMAL_COOLING_INTERFACE_VERSION;
    Interface->Context = Device;
    Interface->InterfaceReference = Reference;
    Interface->InterfaceDereference = Dereference;
    Interface->Flags = ThermalDeviceFlagActiveCooling;
    Interface->ActiveCooling = LbpAskCooling;
    Reference(Device);
    return STATUS_SUCCESS;
}
