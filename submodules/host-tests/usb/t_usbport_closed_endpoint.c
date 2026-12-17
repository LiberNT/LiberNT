/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A closed USB endpoint that still waits for the worker thread does not hold that thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "drivers/usb/usbport/endpoint.c"
#include "drivers/usb/usbport/queue.c"
#include "drivers/usb/usbport/usbport.c"
#include <hostrt.h>
#include <stdlib.h>
#undef ExFreePoolWithTag

static USBPORT_DEVICE_EXTENSION Extension;
static PUSBPORT_ENDPOINT Busy;
static ULONG Refusals;
static ULONG Signals;
static ULONG Deletions;

PLIST_ENTRY NTAPI ExInterlockedInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY ListEntry, PKSPIN_LOCK Lock)
{
    PLIST_ENTRY Last = ListHead->Blink;

    if (ListEntry == &Busy->CloseLink && ++Refusals == 2)
    {
        HOST_CHECK_MSG(FALSE, "one pass tried the same busy endpoint again, and only this thread can release it");
        exit(HOST_CHECK_DONE());
    }
    InsertTailList(ListHead, ListEntry);
    return Last == ListHead ? NULL : Last;
}

LONG NTAPI KeSetEvent(PRKEVENT Event, KPRIORITY Increment, BOOLEAN Wait)
{
    if (Event == &Extension.WorkerThreadEvent)
        Signals++;
    return 0;
}

VOID NTAPI ExFreePoolWithTag(PVOID Block, ULONG Tag)
{
    Deletions++;
}

#if DBG
VOID USBPORT_FreePoolWithTagDbg(PVOID P, ULONG Tag, PCSTR File, ULONG Line)
{
    ExFreePoolWithTag(P, Tag);
}
#endif

static VOID InitEndpoint(PUSBPORT_ENDPOINT Endpoint, PDEVICE_OBJECT Fdo)
{
    Endpoint->FdoDevice = Fdo;
    Endpoint->LockCounter = -1;
    Endpoint->StateLast = USBPORT_ENDPOINT_CLOSED;
    Endpoint->StateNext = USBPORT_ENDPOINT_CLOSED;
    InitializeListHead(&Endpoint->PendingTransferList);
    InitializeListHead(&Endpoint->MappingTransferList);
    InitializeListHead(&Endpoint->TransferList);
    InitializeListHead(&Endpoint->CancelList);
    InitializeListHead(&Endpoint->AbortList);
    InsertTailList(&Extension.EndpointList, &Endpoint->EndpointLink);
    InsertTailList(&Extension.EndpointClosedList, &Endpoint->CloseLink);
}

int main(void)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static USBPORT_ENDPOINT Waiting, Idle;
    static DEVICE_OBJECT Fdo;

    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Interface;
    Extension.Flags = USBPORT_FLAG_HC_SUSPEND;
    InitializeListHead(&Extension.EndpointList);
    InitializeListHead(&Extension.EndpointClosedList);
    InitializeListHead(&Extension.WorkerList);
    InitializeListHead(&Extension.EpStateChangeList);

    InitEndpoint(&Waiting, &Fdo);
    InitEndpoint(&Idle, &Fdo);
    InsertTailList(&Extension.WorkerList, &Waiting.WorkerLink);
    Busy = &Waiting;

    USBPORT_FlushClosedEndpointList(&Fdo);
    HOST_CHECK_MSG(Refusals == 1 && Deletions == 1 && !Idle.EndpointLink.Flink,
                   "the pass left the idle endpoint behind the busy one: %u refused, %u deleted",
                   (unsigned)Refusals, (unsigned)Deletions);
    HOST_CHECK_MSG(Extension.EndpointClosedList.Flink == &Waiting.CloseLink, "the busy endpoint is no longer due for deletion");
    HOST_CHECK_MSG(Signals == 1, "nothing makes the worker thread come back for the busy endpoint");

    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(Deletions == 2 && IsListEmpty(&Extension.EndpointClosedList) && IsListEmpty(&Extension.EndpointList),
                   "the next pass did not delete the endpoint: %u deleted", (unsigned)Deletions);
    HOST_CHECK_MSG(Signals == 1, "the worker thread is signalled with nothing left to delete");
    return HOST_CHECK_DONE();
}
