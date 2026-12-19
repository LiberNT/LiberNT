/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and enumeration requests the PnP manager dispatches without waiting, and their completions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

typedef enum _PI_DEVICE_REQUEST_STATE
{
    PiRequestDispatching,
    PiRequestDispatched,
    PiRequestAbandoned,
    PiRequestCompleted
} PI_DEVICE_REQUEST_STATE;

typedef struct _PI_DEVICE_COMPLETION_REQUEST
{
    LIST_ENTRY ListEntry;
    PDEVICE_NODE DeviceNode;
    PDEVICE_OBJECT TopDevice;
    PIRP Irp;
    IO_STATUS_BLOCK IoStatus;
    volatile LONG State;
    UCHAR MinorFunction;
    BOOLEAN Walk;
} PI_DEVICE_COMPLETION_REQUEST, *PPI_DEVICE_COMPLETION_REQUEST;

static LIST_ENTRY PiCompletedRequests;
static KSPIN_LOCK PiCompletedRequestsLock;
static KEVENT PiRequestCompletedEvent;
static volatile LONG PiDispatchedRequests;

CODE_SEG("INIT")
VOID
PiInitDeviceCompletionQueue(VOID)
{
    InitializeListHead(&PiCompletedRequests);
    KeInitializeSpinLock(&PiCompletedRequestsLock);
    KeInitializeEvent(&PiRequestCompletedEvent, SynchronizationEvent, FALSE);
    PiDispatchedRequests = 0;
}

static
NTSTATUS
NTAPI
PiDeviceCompletionRoutine(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PPI_DEVICE_COMPLETION_REQUEST Request = Context;
    LONG Previous;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    ASSERT(Request->Irp == Irp);

    Previous = InterlockedExchange(&Request->State, PiRequestCompleted);
    ASSERT(Previous != PiRequestCompleted);

    /* The dispatcher still running finishes the request itself; an abandoned one belongs to nobody */
    if (Previous != PiRequestDispatched) return STATUS_MORE_PROCESSING_REQUIRED;

    KeAcquireSpinLock(&PiCompletedRequestsLock, &OldIrql);
    InsertTailList(&PiCompletedRequests, &Request->ListEntry);
    KeReleaseSpinLock(&PiCompletedRequestsLock, OldIrql);

    KeSetEvent(&PiRequestCompletedEvent, IO_NO_INCREMENT, FALSE);

    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
VOID
PiFreeDeviceCompletionRequest(
    _In_ PPI_DEVICE_COMPLETION_REQUEST Request)
{
    ASSERT(Request->State == PiRequestCompleted);

    IoFreeIrp(Request->Irp);
    ObDereferenceObject(Request->TopDevice);
    ExFreePoolWithTag(Request, TAG_PNP_DEVACTION);
}

#if DBG
static
PNP_DEVNODE_STATE
PiDeviceRequestPendingState(
    _In_ UCHAR MinorFunction)
{
    ASSERT(MinorFunction == IRP_MN_START_DEVICE || MinorFunction == IRP_MN_QUERY_DEVICE_RELATIONS);
    return MinorFunction == IRP_MN_START_DEVICE ? DeviceNodeStartPending : DeviceNodeEnumeratePending;
}
#endif

/*
 * Sends IRP_MN_START_DEVICE or IRP_MN_QUERY_DEVICE_RELATIONS (BusRelations)
 * without waiting for it. Returns TRUE with the final status block when the
 * stack completed the request before IoCallDriver returned; otherwise the
 * request is outstanding until PiWaitForCompletedRequest hands it back.
 */
BOOLEAN
PiDispatchDeviceRequest(
    _In_ PDEVICE_NODE DeviceNode,
    _In_ UCHAR MinorFunction,
    _In_ BOOLEAN Walk,
    _Out_ PIO_STATUS_BLOCK IoStatus)
{
    PPI_DEVICE_COMPLETION_REQUEST Request;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    LONG Previous;
    LONG Count;

    PAGED_CODE();

    /* Plug and Play requests are dispatched at PASSIVE_LEVEL */
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DeviceNode->State == PiDeviceRequestPendingState(MinorFunction));
    ASSERT(IoStatus != NULL);

    IoStatus->Information = 0;

    Request = ExAllocatePoolZero(NonPagedPool, sizeof(*Request), TAG_PNP_DEVACTION);
    if (Request == NULL)
    {
        IoStatus->Status = STATUS_INSUFFICIENT_RESOURCES;
        return TRUE;
    }

    Request->TopDevice = IoGetAttachedDeviceReference(DeviceNode->PhysicalDeviceObject);
    Request->Irp = IoAllocateIrp(Request->TopDevice->StackSize, FALSE);
    if (Request->Irp == NULL)
    {
        ObDereferenceObject(Request->TopDevice);
        ExFreePoolWithTag(Request, TAG_PNP_DEVACTION);
        IoStatus->Status = STATUS_INSUFFICIENT_RESOURCES;
        return TRUE;
    }

    Request->DeviceNode = DeviceNode;
    Request->MinorFunction = MinorFunction;
    Request->Walk = Walk;
    Request->State = PiRequestDispatching;

    Request->Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Request->Irp->IoStatus.Information = 0;
    Request->Irp->UserIosb = &Request->IoStatus;
    Request->Irp->RequestorMode = KernelMode;
    Request->Irp->Tail.Overlay.Thread = PsGetCurrentThread();

    Stack = IoGetNextIrpStackLocation(Request->Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = MinorFunction;
    Stack->DeviceObject = Request->TopDevice;
    if (MinorFunction == IRP_MN_START_DEVICE)
    {
        Stack->Parameters.StartDevice.AllocatedResources = DeviceNode->ResourceList;
        Stack->Parameters.StartDevice.AllocatedResourcesTranslated = DeviceNode->ResourceListTranslated;
    }
    else
    {
        Stack->Parameters.QueryDeviceRelations.Type = BusRelations;
    }

    IoSetCompletionRoutine(Request->Irp, PiDeviceCompletionRoutine, Request, TRUE, TRUE, TRUE);

    Count = InterlockedIncrement(&PiDispatchedRequests);
    ASSERT(Count > 0);

    Status = IoCallDriver(Request->TopDevice, Request->Irp);

    Previous = InterlockedCompareExchange(&Request->State,
                                          Status == STATUS_PENDING ? PiRequestDispatched : PiRequestAbandoned,
                                          PiRequestDispatching);
    if (Previous == PiRequestDispatching && Status == STATUS_PENDING) return FALSE;

    Count = InterlockedDecrement(&PiDispatchedRequests);
    ASSERT(Count >= 0);

    if (Previous == PiRequestCompleted)
    {
        *IoStatus = Request->Irp->IoStatus;
        PiFreeDeviceCompletionRequest(Request);
        return TRUE;
    }

    /* The packet still belongs to a driver that answered without completing it */
    DPRINT1("PnP: %wZ answered the Plug and Play request 0x%x with %lx without completing it\n",
            &Request->TopDevice->DriverObject->DriverName,
            MinorFunction,
            Status);
    ASSERT(Previous == PiRequestCompleted);

    IoStatus->Status = Status;
    return TRUE;
}

BOOLEAN
PiHasDispatchedRequests(VOID)
{
    LONG Count = ReadAcquire(&PiDispatchedRequests);

    ASSERT(Count >= 0);
    return Count != 0;
}

/* Waits for a dispatched request to complete and hands back its device node, minor function and status block */
PDEVICE_NODE
PiWaitForCompletedRequest(
    _Out_ PUCHAR MinorFunction,
    _Out_ PIO_STATUS_BLOCK IoStatus,
    _Out_ PBOOLEAN Walk)
{
    PPI_DEVICE_COMPLETION_REQUEST Request = NULL;
    PDEVICE_NODE DeviceNode;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    LONG Count;

    PAGED_CODE();

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(PiHasDispatchedRequests());

    while (Request == NULL)
    {
        KeAcquireSpinLock(&PiCompletedRequestsLock, &OldIrql);
        if (!IsListEmpty(&PiCompletedRequests))
        {
            Entry = RemoveHeadList(&PiCompletedRequests);
            Request = CONTAINING_RECORD(Entry, PI_DEVICE_COMPLETION_REQUEST, ListEntry);
        }
        KeReleaseSpinLock(&PiCompletedRequestsLock, OldIrql);

        if (Request == NULL)
        {
            KeWaitForSingleObject(&PiRequestCompletedEvent, Executive, KernelMode, FALSE, NULL);
        }
    }

    Count = InterlockedDecrement(&PiDispatchedRequests);
    ASSERT(Count >= 0);

    DeviceNode = Request->DeviceNode;
    ASSERT(DeviceNode->State == PiDeviceRequestPendingState(Request->MinorFunction));

    *MinorFunction = Request->MinorFunction;
    *IoStatus = Request->Irp->IoStatus;
    *Walk = Request->Walk;

    PiFreeDeviceCompletionRequest(Request);

    return DeviceNode;
}
