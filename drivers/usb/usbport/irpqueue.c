/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tables of the requests that have a transfer, and the cancel-safe queues of idle and refused requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* The first parameter of BUGCODE_USB_DRIVER */
#define USBPORT_BUGCODE_INTERNAL_ERROR 1
#define USBPORT_BUGCODE_DOUBLE_SUBMIT  2
#define USBPORT_BUGCODE_IRP_PENDING    4

static
VOID
USBPORT_CompleteIrp(
    _In_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
}

static
PIRP
USBPORT_GetNextIrp(
    _In_ PLIST_ENTRY ListHead,
    _In_opt_ PIRP Irp)
{
    PLIST_ENTRY Entry = Irp ? Irp->Tail.Overlay.ListEntry.Flink : ListHead->Flink;

    return Entry == ListHead ? NULL : CONTAINING_RECORD(Entry, IRP, Tail.Overlay.ListEntry);
}

VOID
NTAPI
USBPORT_InsertIdleIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, IdleIoCsq);

    InsertTailList(&FdoExtension->IdleIrpList, &Irp->Tail.Overlay.ListEntry);
}

VOID
NTAPI
USBPORT_RemoveIdleIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Csq);

    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
}

PIRP
NTAPI
USBPORT_PeekNextIdleIrp(
    _In_ PIO_CSQ Csq,
    _In_opt_ PIRP Irp,
    _In_opt_ PVOID PeekContext)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, IdleIoCsq);

    UNREFERENCED_PARAMETER(PeekContext);

    return USBPORT_GetNextIrp(&FdoExtension->IdleIrpList, Irp);
}

VOID
NTAPI
USBPORT_AcquireIdleLock(
    _In_ PIO_CSQ Csq,
    _Out_ PKIRQL Irql)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, IdleIoCsq);

    KeAcquireSpinLock(&FdoExtension->IdleIoCsqSpinLock, Irql);
}

VOID
NTAPI
USBPORT_ReleaseIdleLock(
    _In_ PIO_CSQ Csq,
    _In_ KIRQL Irql)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, IdleIoCsq);

    KeReleaseSpinLock(&FdoExtension->IdleIoCsqSpinLock, Irql);
}

VOID
NTAPI
USBPORT_CompleteCanceledIdleIrp(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, IdleIoCsq);

    InterlockedDecrement(&FdoExtension->IdleLockCounter);
    USBPORT_CompleteIrp(Irp, STATUS_CANCELLED);
}

VOID
NTAPI
USBPORT_InsertBadRequest(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, BadRequestIoCsq);

    InsertTailList(&FdoExtension->BadRequestList, &Irp->Tail.Overlay.ListEntry);
}

VOID
NTAPI
USBPORT_RemoveBadRequest(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(Csq);

    RemoveEntryList(&Irp->Tail.Overlay.ListEntry);
}

PIRP
NTAPI
USBPORT_PeekNextBadRequest(
    _In_ PIO_CSQ Csq,
    _In_opt_ PIRP Irp,
    _In_opt_ PVOID PeekContext)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, BadRequestIoCsq);

    UNREFERENCED_PARAMETER(PeekContext);

    return USBPORT_GetNextIrp(&FdoExtension->BadRequestList, Irp);
}

VOID
NTAPI
USBPORT_AcquireBadRequestLock(
    _In_ PIO_CSQ Csq,
    _Out_ PKIRQL Irql)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, BadRequestIoCsq);

    KeAcquireSpinLock(&FdoExtension->BadRequestIoCsqSpinLock, Irql);
}

VOID
NTAPI
USBPORT_ReleaseBadRequestLock(
    _In_ PIO_CSQ Csq,
    _In_ KIRQL Irql)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, BadRequestIoCsq);

    KeReleaseSpinLock(&FdoExtension->BadRequestIoCsqSpinLock, Irql);
}

VOID
NTAPI
USBPORT_CompleteCanceledBadRequest(
    _In_ PIO_CSQ Csq,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = CONTAINING_RECORD(Csq, USBPORT_DEVICE_EXTENSION, BadRequestIoCsq);

    InterlockedDecrement(&FdoExtension->BadRequestLockCounter);
    USBPORT_CompleteIrp(Irp, STATUS_CANCELLED);
}

VOID
NTAPI
USBPORT_BadRequestFlush(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PIRP Irp;

    while ((Irp = IoCsqRemoveNextIrp(&FdoExtension->BadRequestIoCsq, NULL)) != NULL)
        USBPORT_CompleteIrp(Irp, STATUS_DEVICE_NOT_CONNECTED);
}

/* Looks for a free place when Irp is NULL */
static
PIRP *
USBPORT_FindInTable(
    _In_ PUSBPORT_IRP_TABLE IrpTable,
    _In_opt_ PIRP Irp)
{
    ULONG Index;

    for (; IrpTable; IrpTable = IrpTable->LinkNextTable)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(IrpTable->irp); Index++)
        {
            if (IrpTable->irp[Index] == Irp)
                return &IrpTable->irp[Index];
        }
    }

    return NULL;
}

static
PIRP
USBPORT_RemoveFromTable(
    _In_ PUSBPORT_IRP_TABLE IrpTable,
    _In_ PIRP Irp)
{
    PIRP *Place = USBPORT_FindInTable(IrpTable, Irp);

    if (!Place)
        return NULL;

    *Place = NULL;
    return Irp;
}

/* FlushPendingTransferSpinLock guards PendingIrpTable, FlushTransferSpinLock guards ActiveIrpTable */
VOID
NTAPI
USBPORT_InsertIrpInTable(
    _In_ PUSBPORT_IRP_TABLE IrpTable,
    _In_ PIRP Irp)
{
    PIRP *Place = USBPORT_FindInTable(IrpTable, NULL);
    PUSBPORT_IRP_TABLE NewTable;

    if (!Place)
    {
        NewTable = ExAllocatePoolWithTag(NonPagedPool, sizeof(*NewTable), USB_PORT_TAG);
        if (!NewTable)
            KeBugCheckEx(BUGCODE_USB_DRIVER, USBPORT_BUGCODE_INTERNAL_ERROR, 0, 0, 0);

        RtlZeroMemory(NewTable, sizeof(*NewTable));

        while (IrpTable->LinkNextTable)
            IrpTable = IrpTable->LinkNextTable;

        IrpTable->LinkNextTable = NewTable;
        Place = &NewTable->irp[0];
    }

    *Place = Irp;
}

PIRP
NTAPI
USBPORT_RemovePendingTransferIrp(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    return USBPORT_RemoveFromTable(FdoExtension->PendingIrpTable, Irp);
}

PIRP
NTAPI
USBPORT_RemoveActiveTransferIrp(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    return USBPORT_RemoveFromTable(FdoExtension->ActiveIrpTable, Irp);
}

BOOLEAN
USBPORT_IsTransferIrpActive(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PIRP Irp)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    return USBPORT_FindInTable(FdoExtension->ActiveIrpTable, Irp) != NULL;
}

/* A client can neither send an URB twice at the same time nor the request that carries it */
VOID
NTAPI
USBPORT_FindUrbInIrpTable(
    _In_ PUSBPORT_IRP_TABLE IrpTable,
    _In_ PURB Urb,
    _In_ PIRP Irp)
{
    PIRP PendingIrp;
    ULONG Index;

    for (; IrpTable; IrpTable = IrpTable->LinkNextTable)
    {
        for (Index = 0; Index < RTL_NUMBER_OF(IrpTable->irp); Index++)
        {
            PendingIrp = IrpTable->irp[Index];

            if (!PendingIrp || URB_FROM_IRP(PendingIrp) != Urb)
                continue;

            if (PendingIrp == Irp)
                KeBugCheckEx(BUGCODE_USB_DRIVER, USBPORT_BUGCODE_IRP_PENDING, (ULONG_PTR)Irp, (ULONG_PTR)Urb, 0);

            KeBugCheckEx(BUGCODE_USB_DRIVER, USBPORT_BUGCODE_DOUBLE_SUBMIT, (ULONG_PTR)PendingIrp, (ULONG_PTR)Irp, (ULONG_PTR)Urb);
        }
    }
}
