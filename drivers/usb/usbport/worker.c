/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The worker thread of a controller: root hub start, visits of endpoints and the end of closed ones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

VOID
NTAPI
USBPORT_SignalWorkerThread(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    KeSetEvent(&FdoExtension->WorkerThreadEvent, EVENT_INCREMENT, FALSE);
}

/* Nobody else deletes endpoints, so one that was taken off the list stays until USBPORT_FlushClosedEndpointList */
static
PUSBPORT_ENDPOINT
USBPORT_TakeListedEndpoint(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_ENDPOINT Endpoint = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->EndpointListSpinLock, &OldIrql);

    if (!IsListEmpty(&FdoExtension->WorkerList))
    {
        Endpoint = CONTAINING_RECORD(RemoveHeadList(&FdoExtension->WorkerList), USBPORT_ENDPOINT, WorkerLink);
        Endpoint->WorkerLink.Flink = NULL;
        Endpoint->WorkerLink.Blink = NULL;
    }

    KeReleaseSpinLock(&FdoExtension->EndpointListSpinLock, OldIrql);

    return Endpoint;
}

VOID
NTAPI
USBPORT_WorkerThreadHandler(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT Endpoint;
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->MiniportSpinLock, &OldIrql);
    if (!(FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND))
        FdoExtension->MiniPortInterface->Packet.CheckController(FdoExtension->MiniPortExt);
    KeReleaseSpinLock(&FdoExtension->MiniportSpinLock, OldIrql);

    USBPORT_FlushAllEndpoints(FdoDevice);

    while ((Endpoint = USBPORT_TakeListedEndpoint(FdoExtension)) != NULL)
    {
        KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
        USBPORT_EndpointWorker(Endpoint, FALSE);
        KeLowerIrql(OldIrql);
    }

    USBPORT_FlushClosedEndpointList(FdoDevice);
}

static
VOID
NTAPI
USBPORT_WorkerThread(
    _In_ PVOID StartContext)
{
    PDEVICE_OBJECT FdoDevice = StartContext;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    for (;;)
    {
        /* The wait resets the event, so a signal that comes from here on starts another run */
        KeWaitForSingleObject(&FdoExtension->WorkerThreadEvent, Executive, KernelMode, FALSE, NULL);

        if (FdoExtension->Flags & USBPORT_FLAG_WORKER_THREAD_EXIT)
            break;

        if ((FdoExtension->MiniPortFlags & USBPORT_MPFLAG_INTERRUPTS_ENABLED) &&
            (FdoExtension->Flags & USBPORT_FLAG_RH_INIT_CALLBACK))
        {
            USBPORT_SynchronizeRootHubCallback(FdoDevice, USBPORT_FindUSB2Controller(FdoDevice));
        }

        USBPORT_WorkerThreadHandler(FdoDevice);
    }

    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS
NTAPI
USBPORT_CreateWorkerThread(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    OBJECT_ATTRIBUTES ObjectAttributes;

    KeInitializeEvent(&FdoExtension->WorkerThreadEvent, SynchronizationEvent, FALSE);
    InitializeObjectAttributes(&ObjectAttributes, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);

    return PsCreateSystemThread(&FdoExtension->WorkerThreadHandle,
                                THREAD_ALL_ACCESS,
                                &ObjectAttributes,
                                NULL,
                                NULL,
                                USBPORT_WorkerThread,
                                FdoDevice);
}

VOID
NTAPI
USBPORT_StopWorkerThread(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status;

    /* The transfers that clear the buffers of transaction translators need the thread */
    USBPORT_StopTtClearRundown(FdoExtension);

    if (!FdoExtension->WorkerThreadHandle)
        return;

    InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_WORKER_THREAD_EXIT);
    USBPORT_SignalWorkerThread(FdoDevice);

    Status = ZwWaitForSingleObject(FdoExtension->WorkerThreadHandle, FALSE, NULL);
    ASSERT(Status == STATUS_SUCCESS);
    DBG_UNREFERENCED_LOCAL_VARIABLE(Status);

    ZwClose(FdoExtension->WorkerThreadHandle);
    FdoExtension->WorkerThreadHandle = NULL;
    InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_WORKER_THREAD_EXIT);
}
