/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Routines that the miniport wants to have called after some time
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

/* Requests are refused until USBPORT_AllowAsyncCallbacks */
VOID
USBPORT_InitializeAsyncCallbacks(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_ASYNC_CALLBACKS Callbacks = &FdoExtension->AsyncCallbacks;

    KeInitializeSpinLock(&FdoExtension->RootHubSpinLock);
    KeInitializeSpinLock(&Callbacks->SpinLock);
    KeInitializeEvent(&Callbacks->Ended, NotificationEvent, TRUE);
    Callbacks->IsStopped = TRUE;
}

static
VOID
USBPORT_SetAsyncCallbacksStopped(
    _Inout_ PUSBPORT_ASYNC_CALLBACKS Callbacks,
    _In_ BOOLEAN IsStopped)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Callbacks->SpinLock, &OldIrql);
    Callbacks->IsStopped = IsStopped;
    KeReleaseSpinLock(&Callbacks->SpinLock, OldIrql);
}

VOID
USBPORT_AllowAsyncCallbacks(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    USBPORT_SetAsyncCallbacksStopped(&FdoExtension->AsyncCallbacks, FALSE);
}

/* No callback runs any more on return, all that were requested before have run */
VOID
USBPORT_StopAsyncCallbacks(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_ASYNC_CALLBACKS Callbacks = &FdoExtension->AsyncCallbacks;

    USBPORT_SetAsyncCallbacksStopped(Callbacks, TRUE);
    KeWaitForSingleObject(&Callbacks->Ended, Executive, KernelMode, FALSE, NULL);

    /* The last DPC still uses the lock after it has set the event */
    KeFlushQueuedDpcs();
}

static
VOID
NTAPI
USBPORT_AsyncCallbackDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PUSBPORT_ASYNC_CALLBACK_DATA Request = DeferredContext;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = Request->FdoDevice->DeviceExtension;
    PUSBPORT_ASYNC_CALLBACKS Callbacks = &FdoExtension->AsyncCallbacks;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    /* TODO: roothub.c does not hold this lock yet when it calls the miniport */
    KeAcquireSpinLockAtDpcLevel(&FdoExtension->RootHubSpinLock);
    Request->CallbackFunction(FdoExtension->MiniPortExt, &Request->CallbackContext);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->RootHubSpinLock);

    ExFreePoolWithTag(Request, USB_PORT_TAG);

    KeAcquireSpinLockAtDpcLevel(&Callbacks->SpinLock);
    if (--Callbacks->Count == 0)
        KeSetEvent(&Callbacks->Ended, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLockFromDpcLevel(&Callbacks->SpinLock);
}

/* The callback gets a copy of the context. Returns an NTSTATUS, the callback does not run when that is an error */
ULONG
NTAPI
USBPORT_RequestAsyncCallback(
    _In_ PVOID MiniPortExtension,
    _In_ ULONG Milliseconds,
    _In_reads_bytes_(Length) PVOID Context,
    _In_ SIZE_T Length,
    _In_ ASYNC_TIMER_CALLBACK *Callback)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;
    PUSBPORT_ASYNC_CALLBACKS Callbacks = &FdoExtension->AsyncCallbacks;
    PUSBPORT_ASYNC_CALLBACK_DATA Request;
    LARGE_INTEGER DueTime;
    KIRQL OldIrql;

    if (!Length)
        return STATUS_INVALID_PARAMETER;

    if (Length > MAXULONG_PTR - sizeof(*Request))
        return STATUS_INTEGER_OVERFLOW;

    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request) + Length, USB_PORT_TAG);
    if (!Request)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(&Request->CallbackContext, Context, Length);
    Request->FdoDevice = FdoExtension->CommonExtension.SelfDevice;
    Request->CallbackFunction = Callback;
    KeInitializeTimer(&Request->AsyncTimer);
    KeInitializeDpc(&Request->AsyncTimerDpc, USBPORT_AsyncCallbackDpc, Request);
    DueTime.QuadPart = USBPORT_GetDueTime(Milliseconds);

    KeAcquireSpinLock(&Callbacks->SpinLock, &OldIrql);

    if (Callbacks->IsStopped)
    {
        KeReleaseSpinLock(&Callbacks->SpinLock, OldIrql);
        ExFreePoolWithTag(Request, USB_PORT_TAG);
        return STATUS_UNSUCCESSFUL;
    }

    if (Callbacks->Count++ == 0)
        KeClearEvent(&Callbacks->Ended);

    KeSetTimer(&Request->AsyncTimer, DueTime, &Request->AsyncTimerDpc);

    KeReleaseSpinLock(&Callbacks->SpinLock, OldIrql);

    return STATUS_SUCCESS;
}
