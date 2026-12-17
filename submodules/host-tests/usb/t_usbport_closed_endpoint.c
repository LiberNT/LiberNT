/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A closed USB endpoint that is still busy neither holds the worker thread nor keeps it polling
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
static PUSBPORT_ENDPOINT Held;
static ULONG HeldRefusals;
static ULONG Refusals;
static ULONG Signals;
static ULONG Deletions;

PLIST_ENTRY NTAPI ExInterlockedInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY ListEntry, PKSPIN_LOCK Lock)
{
    PLIST_ENTRY Last = ListHead->Blink;

    if (Held && ListEntry == &Held->CloseLink)
        HeldRefusals++;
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

static VOID TimerTick(PDEVICE_OBJECT Fdo)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_RetryClosedEndpoints(Fdo);
    KeLowerIrql(OldIrql);
}

static VOID TestHeldEndpoint(PDEVICE_OBJECT Fdo, PUSBPORT_ENDPOINT Endpoint, BOOLEAN Pinned)
{
    ULONG Deleted = Deletions;
    ULONG Pass;

    InitEndpoint(Endpoint, Fdo);
    if (Pinned)
        Endpoint->TimeoutPin = 1;
    else
        Endpoint->LockCounter = 0;
    Held = Endpoint;
    HeldRefusals = 0;
    Signals = 0;

    for (Pass = 0; Pass < 3; Pass++)
    {
        USBPORT_WorkerThreadHandler(Fdo);
        TimerTick(Fdo);
    }
    HOST_CHECK_MSG(HeldRefusals == 3, "pinned %d: %u refusals in three passes", Pinned, (unsigned)HeldRefusals);
    HOST_CHECK_MSG(Signals == 0, "pinned %d: the worker thread was signalled %u times while the endpoint was held",
                   Pinned, (unsigned)Signals);
    HOST_CHECK_MSG(Deletions == Deleted && Endpoint->EndpointLink.Flink, "pinned %d: a held endpoint was deleted", Pinned);

    if (Pinned)
        Endpoint->TimeoutPin = 0;
    else
        Endpoint->LockCounter = -1;
    TimerTick(Fdo);
    HOST_CHECK_MSG(Signals == 1, "pinned %d: nothing brings the worker thread back once the endpoint is released", Pinned);

    USBPORT_WorkerThreadHandler(Fdo);
    HOST_CHECK_MSG(Deletions == Deleted + 1 && IsListEmpty(&Extension.EndpointClosedList),
                   "pinned %d: the released endpoint was not deleted", Pinned);
    TimerTick(Fdo);
    HOST_CHECK_MSG(Signals == 1, "pinned %d: the timer signals the worker thread with nothing left to delete", Pinned);
    Held = NULL;
}

int main(void)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static USBPORT_ENDPOINT Waiting, Idle, Referenced, Pinned;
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

    TestHeldEndpoint(&Fdo, &Referenced, FALSE);
    TestHeldEndpoint(&Fdo, &Pinned, TRUE);
    return HOST_CHECK_DONE();
}
