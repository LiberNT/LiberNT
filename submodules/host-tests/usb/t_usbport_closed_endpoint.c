/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A closed USB endpoint that is still busy neither holds the worker thread nor waits for the controller timer
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/abort.c"
#include "drivers/usb/usbport/complete.c"
#include "drivers/usb/usbport/irpqueue.c"
#include "drivers/usb/usbport/queue.c"
#include "drivers/usb/usbport/async.c"
#include "drivers/usb/usbport/miniport.c"
#include "drivers/usb/usbport/services.c"
#include "drivers/usb/usbport/buffer.c"
#include "drivers/usb/usbport/bounce.c"
#include "drivers/usb/usbport/transfer.c"
#include "drivers/usb/usbport/map.c"
#include "drivers/usb/usbport/timer.c"
#include "drivers/usb/usbport/ttclear.c"
#include "drivers/usb/usbport/idle.c"
#include "drivers/usb/usbport/companion.c"
#include "drivers/usb/usbport/interrupt.c"
#include "drivers/usb/usbport/worker.c"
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
static BOOLEAN ReleaseOnRefusal;

PLIST_ENTRY NTAPI ExInterlockedInsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY ListEntry, PKSPIN_LOCK Lock)
{
    PLIST_ENTRY Last = ListHead->Blink;

    if (Held && ListEntry == &Held->CloseLink)
    {
        HeldRefusals++;
        if (ReleaseOnRefusal)
        {
            ReleaseOnRefusal = FALSE;
            HOST_CHECK(IsListEmpty(ListHead));
            USBPORT_ReleaseEndpointLock(Held);
            HOST_CHECK_MSG(Signals == 0, "the release saw a closed endpoint before the refusal queued it");
        }
    }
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

PIRP NTAPI IoCsqRemoveNextIrp(PIO_CSQ Csq, PVOID PeekContext)
{
    return NULL;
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

typedef enum _CONTROLLER_STATE
{
    TimerStopped,
    RootHubStopped,
    ControllerSuspended
} CONTROLLER_STATE;

static const char *StateNames[] = { "timer stopped", "root hub stopped", "controller suspended" };

static VOID SetControllerState(CONTROLLER_STATE State)
{
    Extension.Flags = USBPORT_FLAG_HC_SUSPEND;
    Extension.TimerFlags = USBPORT_TMFLAG_TIMER_QUEUED;
    if (State == TimerStopped)
        Extension.TimerFlags = 0;
    else if (State == RootHubStopped)
        Extension.Flags |= USBPORT_FLAG_RH_STOPPED;
    else
        Extension.TimerFlags |= USBPORT_TMFLAG_HC_SUSPENDED;
}

static VOID TimerTick(PDEVICE_OBJECT Fdo)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_TimerDpc(&Extension.TimerDpc, Fdo, NULL, NULL);
    KeLowerIrql(OldIrql);
}

static VOID TestHeldEndpoint(PDEVICE_OBJECT Fdo, PUSBPORT_ENDPOINT Endpoint, BOOLEAN Pinned, CONTROLLER_STATE State)
{
    ULONG Deleted = Deletions;
    ULONG Pass;

    RtlZeroMemory(Endpoint, sizeof(*Endpoint));
    InitEndpoint(Endpoint, Fdo);
    if (Pinned)
        Endpoint->TimeoutPin = 1;
    else
        Endpoint->LockCounter = 0;
    SetControllerState(State);
    Held = Endpoint;
    HeldRefusals = 0;
    Signals = 0;

    for (Pass = 0; Pass < 3; Pass++)
    {
        USBPORT_WorkerThreadHandler(Fdo);
        TimerTick(Fdo);
    }
    HOST_CHECK_MSG(HeldRefusals == 3, "pinned %d, %s: %u refusals in three passes", Pinned, StateNames[State],
                   (unsigned)HeldRefusals);
    HOST_CHECK_MSG(Signals == 0, "pinned %d, %s: the worker thread was signalled %u times while the endpoint was held",
                   Pinned, StateNames[State], (unsigned)Signals);
    HOST_CHECK_MSG(Deletions == Deleted && Endpoint->EndpointLink.Flink, "pinned %d, %s: a held endpoint was deleted",
                   Pinned, StateNames[State]);

    if (Pinned)
        USBPORT_ReleaseEndpointPin(Endpoint);
    else
        USBPORT_ReleaseEndpointLock(Endpoint);
    HOST_CHECK_MSG(Signals == 1, "pinned %d, %s: the release did not bring the worker thread back", Pinned,
                   StateNames[State]);

    USBPORT_WorkerThreadHandler(Fdo);
    HOST_CHECK_MSG(Deletions == Deleted + 1 && IsListEmpty(&Extension.EndpointClosedList),
                   "pinned %d, %s: the released endpoint was not deleted", Pinned, StateNames[State]);
    TimerTick(Fdo);
    HOST_CHECK_MSG(Signals == 1, "pinned %d, %s: the worker thread was signalled with nothing left to delete", Pinned,
                   StateNames[State]);
    Held = NULL;
}

static VOID TestReleaseDuringRefusal(PDEVICE_OBJECT Fdo, PUSBPORT_ENDPOINT Endpoint)
{
    ULONG Deleted = Deletions;

    RtlZeroMemory(Endpoint, sizeof(*Endpoint));
    InitEndpoint(Endpoint, Fdo);
    Endpoint->LockCounter = 0;
    SetControllerState(TimerStopped);
    Held = Endpoint;
    HeldRefusals = 0;
    Signals = 0;
    ReleaseOnRefusal = TRUE;

    USBPORT_WorkerThreadHandler(Fdo);
    HOST_CHECK(HeldRefusals == 1 && !ReleaseOnRefusal);
    HOST_CHECK_MSG(Signals == 1, "an endpoint released while its deletion was refused waits for nothing: %u signals",
                   (unsigned)Signals);
    USBPORT_WorkerThreadHandler(Fdo);
    HOST_CHECK_MSG(Deletions == Deleted + 1 && IsListEmpty(&Extension.EndpointClosedList),
                   "the endpoint released during its refusal was not deleted");
    HOST_CHECK(Signals == 1);
    Held = NULL;
}

int main(void)
{
    static USBPORT_MINIPORT_INTERFACE Interface;
    static USBPORT_ENDPOINT Waiting, Idle, Referenced, Pinned;
    static DEVICE_OBJECT Fdo;
    CONTROLLER_STATE State;

    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Interface;
    Extension.Flags = USBPORT_FLAG_HC_SUSPEND;
    InitializeListHead(&Extension.EndpointList);
    InitializeListHead(&Extension.EndpointClosedList);
    InitializeListHead(&Extension.WorkerList);
    InitializeListHead(&Extension.EpStateChangeList);
    Extension.IsrDpcHandlerCounter = -1;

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
    HOST_CHECK_MSG(Signals == 2, "the worker thread released the waiting endpoint without one more pass for it: %u signals",
                   (unsigned)Signals);
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(Signals == 2, "the worker thread is signalled with nothing left to delete");

    for (State = TimerStopped; State <= ControllerSuspended; State++)
    {
        TestHeldEndpoint(&Fdo, &Referenced, FALSE, State);
        TestHeldEndpoint(&Fdo, &Pinned, TRUE, State);
    }
    TestReleaseDuringRefusal(&Fdo, &Referenced);
    return HOST_CHECK_DONE();
}
