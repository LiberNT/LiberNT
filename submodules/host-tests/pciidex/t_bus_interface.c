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
static NTSTATUS Answer;

PVOID NTAPI IoGetDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientIdentificationAddress)
{
    return &Extension;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    PIRP Irp = IoAllocateIrp(DeviceObject->StackSize, FALSE);

    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)MajorFunction;
    return Irp;
}

static ULONG NTAPI ReadConfig(PVOID Device, ULONG DataType, PVOID Buffer, ULONG Offset, ULONG Length)
{
    return Device == &Context ? Length : 0;
}

/* What IoPciInterfaceVersion pins: any other version is not supported */
static NTSTATUS NTAPI BusPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PBUS_INTERFACE_STANDARD Interface = (PBUS_INTERFACE_STANDARD)Stack->Parameters.QueryInterface.Interface;
    NTSTATUS Status = Answer;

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
        Interface->GetBusData = ReadConfig;
    }
    Irp->IoStatus.Status = Status;
    IoFreeIrp(Irp);
    return Status;
}

static VOID Add(NTSTATUS BusStatus)
{
    static DRIVER_OBJECT Bus, Driver;
    static DEVICE_OBJECT Pdo;
    PFDO_DEVICE_EXTENSION Fdo;
    NTSTATUS Status;

    RtlZeroMemory(&Pdo, sizeof(Pdo));
    Bus.MajorFunction[IRP_MJ_PNP] = BusPnp;
    Pdo.DriverObject = &Bus;
    Pdo.StackSize = 1;
    Queries = 0;
    Answer = BusStatus;
    Status = PciIdeXAddDevice(&Driver, &Pdo);
    HOST_CHECK_MSG(Status == BusStatus, "the bus answers 0x%08X, adding the controller 0x%08X", (unsigned)BusStatus,
                   (unsigned)Status);
    HOST_CHECK(Queries == 1);
    HOST_CHECK(!Pdo.AttachedDevice == !NT_SUCCESS(BusStatus));
    if (!Pdo.AttachedDevice)
        return;
    Fdo = Pdo.AttachedDevice->DeviceExtension;
    HOST_CHECK(Fdo->Controller.BusInterfaceContext == &Context && Fdo->Controller.GetBusData == ReadConfig);
    HOST_CHECK(!(Pdo.AttachedDevice->Flags & DO_DEVICE_INITIALIZING));
}

int main(void)
{
    Add(STATUS_SUCCESS);
    Add(STATUS_NOT_SUPPORTED);
    return HOST_CHECK_DONE();
}
