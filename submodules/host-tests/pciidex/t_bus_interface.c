/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An IDE controller is added on a PCI bus that has version 1 of the standard bus interface and no other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/ide/pciidex/pciidex.c"
#include <hostrt.h>

static PCIIDEX_DRIVER_EXTENSION Extension;
static int Queries, Context;
static int References, Releases, Freed, Removed;
static NTSTATUS Answer;
static BOOLEAN Pend;

PVOID NTAPI IoGetDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientIdentificationAddress)
{
    return &Extension;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    Irp->UserEvent = Event;
    Irp->UserIosb = IoStatusBlock;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)MajorFunction;
    return Irp;
}

static ULONG NTAPI ReadConfig(PVOID Device, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return Device == &Context ? Length : 0;
}

static VOID NTAPI Reference(PVOID Device)
{
    HOST_CHECK(Device == &Context && !References);
    ++References;
}

static VOID NTAPI Dereference(PVOID Device)
{
    HOST_CHECK(Device == &Context && References == 1);
    HOST_CHECK(Freed == 1 && !Removed && KeGetCurrentIrql() == PASSIVE_LEVEL);
    --References;
    ++Releases;
}

static VOID FreeResources(PATA_CONTROLLER Controller)
{
    HOST_CHECK(References == 1 && !Releases && !Removed);
    HOST_CHECK(Controller->BusInterfaceContext == &Context && Controller->GetBusData == ReadConfig);
    ++Freed;
}

/* What IoPciInterfaceVersion pins: any other version is not supported */
static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PBUS_INTERFACE_STANDARD Interface = (PBUS_INTERFACE_STANDARD)Stack->Parameters.QueryInterface.Interface;
    NTSTATUS Status = Answer;

    if (Stack->MinorFunction != IRP_MN_QUERY_INTERFACE)
    {
        if (Stack->MinorFunction == IRP_MN_REMOVE_DEVICE)
        {
            HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS);
            HOST_CHECK(!References && Releases == 1 && Freed == 1);
            ++Removed;
        }
        else
        {
            HOST_CHECK(Stack->MinorFunction == IRP_MN_STOP_DEVICE || Stack->MinorFunction == IRP_MN_SURPRISE_REMOVAL);
            HOST_CHECK(References == 1 && !Releases && !Removed);
        }
        IoFreeIrp(Irp);
        return STATUS_SUCCESS;
    }
    Queries++;
    HOST_CHECK(Stack->MajorFunction == IRP_MJ_PNP && Stack->MinorFunction == IRP_MN_QUERY_INTERFACE);
    HOST_CHECK(IsEqualGUID(Stack->Parameters.QueryInterface.InterfaceType, &GUID_BUS_INTERFACE_STANDARD));
    HOST_CHECK(Stack->Parameters.QueryInterface.Size >= sizeof(*Interface));
    HOST_CHECK(Irp->IoStatus.Status == STATUS_NOT_SUPPORTED);
    if (Stack->Parameters.QueryInterface.Version != 1)
        Status = STATUS_NOT_SUPPORTED;
    if (NT_SUCCESS(Status))
    {
        RtlZeroMemory(Interface, sizeof(*Interface));
        Interface->Size = sizeof(*Interface);
        Interface->Version = 1;
        Interface->Context = &Context;
        Interface->InterfaceReference = Reference;
        Interface->InterfaceDereference = Dereference;
        Interface->GetBusData = ReadConfig;
        Interface->InterfaceReference(Interface->Context);
    }
    Irp->IoStatus.Status = Status;
    if (Pend)
        IoMarkIrpPending(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoFreeIrp(Irp);
    return Pend ? STATUS_PENDING : Status;
}

static VOID SendPnp(PDEVICE_OBJECT Fdo, UCHAR Minor)
{
    PIRP Irp = IoAllocateIrp(Fdo->StackSize, FALSE);
    PIO_STACK_LOCATION Stack = IoGetNextIrpStackLocation(Irp);

    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = Minor;
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    HOST_CHECK(IoCallDriver(Fdo, Irp) == STATUS_SUCCESS);
}

static VOID Add(NTSTATUS BusStatus, UCHAR BeforeRemove)
{
    static DRIVER_OBJECT Bus, Driver;
    static DEVICE_OBJECT Pdo;
    PFDO_DEVICE_EXTENSION Fdo;
    NTSTATUS Status;

    RtlZeroMemory(&Pdo, sizeof(Pdo));
    Bus.MajorFunction[IRP_MJ_PNP] = BusPnp;
    Driver.MajorFunction[IRP_MJ_PNP] = PciIdeXDispatchPnp;
    Pdo.DriverObject = &Bus;
    Pdo.StackSize = 1;
    Queries = References = Releases = Freed = Removed = 0;
    Answer = BusStatus;
    Status = PciIdeXAddDevice(&Driver, &Pdo);
    HOST_CHECK_MSG(Status == BusStatus, "the bus answers 0x%08X, adding the controller 0x%08X", (unsigned)BusStatus,
                   (unsigned)Status);
    HOST_CHECK(Queries == 1);
    HOST_CHECK(References == !!NT_SUCCESS(BusStatus) && !Releases);
    HOST_CHECK(!Pdo.AttachedDevice == !NT_SUCCESS(BusStatus));
    if (!Pdo.AttachedDevice)
        return;
    Fdo = Pdo.AttachedDevice->DeviceExtension;
    HOST_CHECK(Fdo->Controller.BusInterfaceContext == &Context && Fdo->Controller.GetBusData == ReadConfig);
    HOST_CHECK(!(Pdo.AttachedDevice->Flags & DO_DEVICE_INITIALIZING));
    if (BeforeRemove)
        SendPnp(Pdo.AttachedDevice, BeforeRemove);
    Fdo->Controller.FreeResources = FreeResources;
    SendPnp(Pdo.AttachedDevice, IRP_MN_REMOVE_DEVICE);
    HOST_CHECK(Queries == 1 && Releases == 1 && !References);
    HOST_CHECK(Removed == 1 && !Pdo.AttachedDevice && !Driver.DeviceObject);
}

int main(void)
{
    Add(STATUS_SUCCESS, 0);
    Add(STATUS_NOT_SUPPORTED, 0);
    Pend = TRUE;
    Add(STATUS_NOT_SUPPORTED, 0);
    Add(STATUS_SUCCESS, IRP_MN_STOP_DEVICE);
    Add(STATUS_SUCCESS, IRP_MN_SURPRISE_REMOVAL);
    return HOST_CHECK_DONE();
}
