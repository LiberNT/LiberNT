/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Serialising requests through a device's own queue
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE FUNCTIONS **********************************************************/

static
VOID
IopCallStartIo(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    DeviceObject->CurrentIrp = Irp;
    DeviceObject->DriverObject->DriverStartIo(DeviceObject, Irp);
}

/*
 * A cancel routine compares its packet with CurrentIrp and the queue under the
 * cancel spin lock, so the packet leaves one and enters the other under it.
 */
static
VOID
IopStartNextPacketWorker(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Cancelable,
    _In_ BOOLEAN ByKey,
    _In_ ULONG Key)
{
    PKDEVICE_QUEUE_ENTRY Entry;
    KIRQL OldIrql = PASSIVE_LEVEL;
    PIRP Irp = NULL;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (Cancelable) IoAcquireCancelSpinLock(&OldIrql);

    if (ByKey)
    {
        Entry = KeRemoveByKeyDeviceQueue(&DeviceObject->DeviceQueue, Key);
    }
    else
    {
        Entry = KeRemoveDeviceQueue(&DeviceObject->DeviceQueue);
    }

    if (Entry != NULL) Irp = CONTAINING_RECORD(Entry, IRP, Tail.Overlay.DeviceQueueEntry);

    DeviceObject->CurrentIrp = Irp;

    if (Cancelable)
    {
        if (Irp != NULL && (IoGetDevObjExtension(DeviceObject)->StartIoFlags & DOE_SIO_NO_CANCEL))
        {
            IoSetCancelRoutine(Irp, NULL);
        }

        IoReleaseCancelSpinLock(OldIrql);
    }

    if (Irp != NULL) DeviceObject->DriverObject->DriverStartIo(DeviceObject, Irp);
}

/*
 * Each request is for one packet. While a processor starts packets here, the
 * requests of StartIo and of other processors are only counted, so StartIo is
 * not entered from its own request again and again.
 */
static
VOID
IopStartNextDeferredPacket(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Cancelable,
    _In_ BOOLEAN ByKey,
    _In_ ULONG Key)
{
    PEXTENDED_DEVOBJ_EXTENSION Extension = IoGetDevObjExtension(DeviceObject);
    ULONG Request = (ByKey ? DOE_SIO_WITH_KEY : 0) | (Cancelable ? DOE_SIO_CANCELABLE : 0);
    ULONG Flags;

    Extension->StartIoKey = Key;
    InterlockedAnd((PLONG)&Extension->StartIoFlags, Request | ~(DOE_SIO_WITH_KEY | DOE_SIO_CANCELABLE));
    InterlockedOr((PLONG)&Extension->StartIoFlags, Request);

    if (InterlockedIncrement(&Extension->StartIoCount) != 1) return;

    do
    {
        Flags = Extension->StartIoFlags;
        IopStartNextPacketWorker(DeviceObject,
                                 (Flags & DOE_SIO_CANCELABLE) != 0,
                                 (Flags & DOE_SIO_WITH_KEY) != 0,
                                 Extension->StartIoKey);
    } while (InterlockedDecrement(&Extension->StartIoCount) != 0);
}

static
VOID
IopStartNextPacket(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Cancelable,
    _In_ BOOLEAN ByKey,
    _In_ ULONG Key)
{
    if (IoGetDevObjExtension(DeviceObject)->StartIoFlags & DOE_SIO_DEFERRED)
    {
        IopStartNextDeferredPacket(DeviceObject, Cancelable, ByKey, Key);
    }
    else
    {
        IopStartNextPacketWorker(DeviceObject, Cancelable, ByKey, Key);
    }
}

/* PUBLIC FUNCTIONS ***********************************************************/

VOID
NTAPI
IoStartPacket(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_opt_ PULONG Key,
    _In_opt_ PDRIVER_CANCEL CancelFunction)
{
    BOOLEAN Inserted;
    KIRQL OldIrql;
    KIRQL CancelIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);

    if (CancelFunction != NULL) Irp->CancelRoutine = CancelFunction;

    if (Key != NULL)
    {
        Inserted = KeInsertByKeyDeviceQueue(&DeviceObject->DeviceQueue,
                                            &Irp->Tail.Overlay.DeviceQueueEntry,
                                            *Key);
    }
    else
    {
        Inserted = KeInsertDeviceQueue(&DeviceObject->DeviceQueue,
                                       &Irp->Tail.Overlay.DeviceQueueEntry);
    }

    if (!Inserted)
    {
        if (CancelFunction != NULL && Irp->Cancel)
        {
            IoAcquireCancelSpinLock(&CancelIrql);

            if (IoSetCancelRoutine(Irp, NULL) != NULL)
            {
                Irp->CancelIrql = CancelIrql;
                DeviceObject->CurrentIrp = Irp;
                CancelFunction(DeviceObject, Irp);
                KeLowerIrql(OldIrql);
                return;
            }

            IoReleaseCancelSpinLock(CancelIrql);
        }

        if (CancelFunction != NULL && (IoGetDevObjExtension(DeviceObject)->StartIoFlags & DOE_SIO_NO_CANCEL))
        {
            IoAcquireCancelSpinLock(&CancelIrql);
            IoSetCancelRoutine(Irp, NULL);
            IoReleaseCancelSpinLock(CancelIrql);
        }

        IopCallStartIo(DeviceObject, Irp);
        KeLowerIrql(OldIrql);
        return;
    }

    if (CancelFunction == NULL)
    {
        KeLowerIrql(OldIrql);
        return;
    }

    if (!Irp->Cancel)
    {
        KeLowerIrql(OldIrql);
        return;
    }

    IoAcquireCancelSpinLock(&CancelIrql);

    if (IoSetCancelRoutine(Irp, NULL) != NULL &&
        KeRemoveEntryDeviceQueue(&DeviceObject->DeviceQueue,
                                 &Irp->Tail.Overlay.DeviceQueueEntry))
    {
        Irp->IoStatus.Status = STATUS_CANCELLED;
        Irp->IoStatus.Information = 0;
        IoReleaseCancelSpinLock(CancelIrql);
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        KeLowerIrql(OldIrql);
        return;
    }

    IoReleaseCancelSpinLock(CancelIrql);
    KeLowerIrql(OldIrql);
}

VOID
NTAPI
IoStartNextPacket(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Cancelable)
{
    IopStartNextPacket(DeviceObject, Cancelable, FALSE, 0);
}

VOID
NTAPI
IoStartNextPacketByKey(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Cancelable,
    _In_ ULONG Key)
{
    IopStartNextPacket(DeviceObject, Cancelable, TRUE, Key);
}

VOID
NTAPI
IoSetStartIoAttributes(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN DeferredStartIo,
    _In_ BOOLEAN NonCancelable)
{
    PEXTENDED_DEVOBJ_EXTENSION Extension = IoGetDevObjExtension(DeviceObject);

    if (DeferredStartIo)
    {
        InterlockedOr((PLONG)&Extension->StartIoFlags, DOE_SIO_DEFERRED);
    }
    else
    {
        InterlockedAnd((PLONG)&Extension->StartIoFlags, ~DOE_SIO_DEFERRED);
    }

    if (NonCancelable)
    {
        InterlockedOr((PLONG)&Extension->StartIoFlags, DOE_SIO_NO_CANCEL);
    }
    else
    {
        InterlockedAnd((PLONG)&Extension->StartIoFlags, ~DOE_SIO_NO_CANCEL);
    }
}
