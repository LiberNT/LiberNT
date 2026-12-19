/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The USB function class extension's notification count survives children removed during a delivery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/wdf/cx/ufx01000.c"
#include <hostrt.h>
#include <hostwdf.h>

static UFX_DEVICE_CONTEXT Context;
static UFX_PDO_CONTEXT Pdo;
static USBFN_NOTIFICATION Delivered;
static int Queued, Completed, Requeued;
static NTSTATUS CompletedStatus, RequeueStatus;
static BOOLEAN RemoveInWindow;

static PVOID NTAPI GetTypedContext(PWDF_DRIVER_GLOBALS DriverGlobals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO TypeInfo)
{
    return &Pdo;
}

static NTSTATUS NTAPI MarkMissing(PWDF_DRIVER_GLOBALS DriverGlobals, WDFDEVICE Device)
{
    return STATUS_SUCCESS;
}

/* The worker removes the children while the delivery has dropped the lock to take a request */
static NTSTATUS NTAPI RetrieveNextRequest(PWDF_DRIVER_GLOBALS DriverGlobals, WDFQUEUE Queue, WDFREQUEST *OutRequest)
{
    if (!Queued)
        return STATUS_NO_MORE_ENTRIES;
    Queued--;
    *OutRequest = (WDFREQUEST)&Delivered;
    if (RemoveInWindow)
    {
        RemoveInWindow = FALSE;
        UfxRemoveChildren(&Context);
    }
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI RetrieveOutputBuffer(PWDF_DRIVER_GLOBALS DriverGlobals, WDFREQUEST Request, size_t MinimumRequiredSize,
                                           PVOID *Buffer, size_t *Length)
{
    *Buffer = &Delivered;
    return STATUS_SUCCESS;
}

static VOID NTAPI Complete(PWDF_DRIVER_GLOBALS DriverGlobals, WDFREQUEST Request, NTSTATUS Status)
{
    Completed++;
    CompletedStatus = Status;
}

static NTSTATUS NTAPI Requeue(PWDF_DRIVER_GLOBALS DriverGlobals, WDFREQUEST Request)
{
    Requeued++;
    if (NT_SUCCESS(RequeueStatus))
        Queued++;
    return RequeueStatus;
}

static VOID Deliver(BOOLEAN Remove, NTSTATUS Requeueing)
{
    RtlZeroMemory(&Context, sizeof(Context));
    RtlZeroMemory(&Delivered, sizeof(Delivered));
    KeInitializeSpinLock(&Context.Lock);
    Context.InterfaceCount = 1;
    Context.Interfaces[0].Pdo = (WDFDEVICE)&Pdo;
    Context.Interfaces[0].Notifications[0].Event = UsbfnEventReset;
    Context.Interfaces[0].NotificationCount = 1;
    Context.ChildrenCreated = TRUE;
    Context.Active = TRUE;
    Queued = 1;
    Completed = Requeued = 0;
    RemoveInWindow = Remove;
    RequeueStatus = Requeueing;
    UfxDeliverNotifications(&Context, 0);
}

int main(void)
{
    HostWdfSet(WdfObjectGetTypedContextWorker, GetTypedContext);
    HostWdfSet(WdfPdoMarkMissing, MarkMissing);
    HostWdfSet(WdfIoQueueRetrieveNextRequest, RetrieveNextRequest);
    HostWdfSet(WdfRequestRetrieveOutputBuffer, RetrieveOutputBuffer);
    HostWdfSet(WdfRequestComplete, Complete);
    HostWdfSet(WdfRequestRequeue, Requeue);

    Deliver(FALSE, STATUS_SUCCESS);
    HOST_CHECK_MSG(Completed == 1 && CompletedStatus == STATUS_SUCCESS && Delivered.Event == UsbfnEventReset,
                   "a queued notification was not delivered to a waiting request");
    HOST_CHECK_MSG(!Context.Interfaces[0].NotificationCount, "a delivered notification is still counted");

    Deliver(TRUE, STATUS_SUCCESS);
    HOST_CHECK_MSG(!Context.Interfaces[0].NotificationCount, "children removed during a delivery left the count at %u",
                   (unsigned)Context.Interfaces[0].NotificationCount);
    HOST_CHECK_MSG(!Completed && Requeued == 1 && Queued == 1, "a request was completed with a dropped notification");

    Deliver(TRUE, STATUS_CANCELLED);
    HOST_CHECK_MSG(Completed == 1 && CompletedStatus == STATUS_CANCELLED && !Context.Interfaces[0].NotificationCount,
                   "a request that cannot be put back was completed %d times with 0x%08X", Completed,
                   (unsigned)CompletedStatus);
    return HOST_CHECK_DONE();
}
