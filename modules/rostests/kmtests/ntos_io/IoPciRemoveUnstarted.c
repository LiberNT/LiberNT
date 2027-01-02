/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Removing a PCI bus that was added but never started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
RemoveDevice(
    _In_ PDEVICE_OBJECT Target)
{
    IO_STATUS_BLOCK IoStatus;
    PIO_STACK_LOCATION Stack;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Target, NULL, 0, NULL, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_REMOVE_DEVICE;

    Status = IoCallDriver(Target, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

START_TEST(IoPciRemoveUnstarted)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\pci");
    PDEVICE_OBJECT Pdo, Fdo;
    PDRIVER_OBJECT Driver;
    NTSTATUS Status;

    Status = ObReferenceObjectByName(&Name, OBJ_CASE_INSENSITIVE, NULL, 0, IoDriverObjectType,
                                     KernelMode, NULL, (PVOID *)&Driver);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = IoCreateDevice(KmtDriverObject, 0, NULL, FILE_DEVICE_BUS_EXTENDER, 0, FALSE, &Pdo);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Pdo->Flags &= ~DO_DEVICE_INITIALIZING;
        Status = Driver->DriverExtension->AddDevice(Driver, Pdo);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Fdo = IoGetAttachedDeviceReference(Pdo);
        ok(Fdo != Pdo && Fdo->DriverObject == Driver, "the PCI driver did not attach to the bus\n");
        if (Fdo != Pdo)
        {
            Status = RemoveDevice(Fdo);
            ok(Status != STATUS_INSUFFICIENT_RESOURCES, "the remove request was not sent\n");
            ok_eq_pointer(Pdo->AttachedDevice, NULL);
        }
        ObDereferenceObject(Fdo);
        IoDeleteDevice(Pdo);
    }
    ObDereferenceObject(Driver);
}
