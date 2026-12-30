/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     No PCI device object outlives the bus that enumerated it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <wdmguid.h>

#define NDEBUG
#include <debug.h>

#define EDU_VENDOR_DEVICE 0x11E81234UL

static
NTSTATUS
QueryBusInterface(
    _In_ PDEVICE_OBJECT Target,
    _Out_ PBUS_INTERFACE_STANDARD Interface)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Interface, sizeof(*Interface));
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    Stack->Parameters.QueryInterface.Size = sizeof(*Interface);
    Stack->Parameters.QueryInterface.Version = 1;
    Stack->Parameters.QueryInterface.Interface = (PINTERFACE)Interface;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

START_TEST(IoPciOrphanPdo)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\pci");
    PDRIVER_OBJECT Driver;
    PDEVICE_OBJECT *Devices;
    ULONG Count = 0, Index, Answered = 0, Edu = 0;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType,
                                     KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = IoEnumerateDeviceObjectList(Driver, NULL, 0, &Count);
    ok(Status == STATUS_BUFFER_TOO_SMALL && Count != 0, "device count: 0x%lx, %lu\n", Status, Count);
    Devices = ExAllocatePoolZero(NonPagedPool, Count * sizeof(*Devices), 'OPkT');
    if (Devices == NULL || !NT_SUCCESS(IoEnumerateDeviceObjectList(Driver, Devices, Count * sizeof(*Devices), &Count)))
    {
        ok(0, "cannot list the PCI device objects\n");
        if (Devices != NULL)
            ExFreePoolWithTag(Devices, 'OPkT');
        ObDereferenceObject(Driver);
        return;
    }

    for (Index = 0; Index < Count; Index++)
    {
        BUS_INTERFACE_STANDARD Bus;
        ULONG VendorDevice = 0;

        if (NT_SUCCESS(QueryBusInterface(Devices[Index], &Bus)) && Bus.GetBusData != NULL)
        {
            Answered++;
            if (Bus.GetBusData(Bus.Context, PCI_WHICHSPACE_CONFIG, &VendorDevice, 0, sizeof(VendorDevice)) ==
                    sizeof(VendorDevice) &&
                VendorDevice == EDU_VENDOR_DEVICE)
            {
                Edu++;
            }
            if (Bus.InterfaceDereference != NULL)
                Bus.InterfaceDereference(Bus.Context);
        }
        ObDereferenceObject(Devices[Index]);
    }

    ok(Answered != 0, "no PCI device object answered the bus interface\n");
    ok(Edu == 0, "%lu PCI device object(s) still answer for the function of a removed bus\n", Edu);

    ExFreePoolWithTag(Devices, 'OPkT');
    ObDereferenceObject(Driver);
}
