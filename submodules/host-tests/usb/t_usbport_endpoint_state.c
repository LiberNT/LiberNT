/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     State changes of USB endpoints: what the miniport is asked, when they are through and who is woken for them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include <pseh/pseh2.h>

#define USB3_FLAGS (USB_MINIPORT_FLAGS_USB3 | USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE)

static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipes[4];
static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;

static PUSBPORT_ENDPOINT Open(ULONG Index, UCHAR Type)
{
    InitPipe(&Pipes[Index], Type, Type == USB_ENDPOINT_TYPE_CONTROL ? 0 : 0x81 + Index, 64, 1);
    return OpenEndpointOf(&Device, &Pipes[Index]);
}

static VOID Start(ULONG MiniportFlags)
{
    StartController(MiniportFlags, TOTAL_USB20_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
}

static VOID TestChange(VOID)
{
    PUSBPORT_ENDPOINT First, Second;

    Start(0);
    First = Open(0, USB_ENDPOINT_TYPE_BULK);
    Second = Open(1, USB_ENDPOINT_TYPE_BULK);

    Frame = 500;
    SetStateOf(First, USBPORT_ENDPOINT_PAUSED);
    CHECK_CALLS("pause sof ", "pausing");
    HOST_CHECK(StateOf(First) == USBPORT_ENDPOINT_UNKNOWN && First->StateLast == USBPORT_ENDPOINT_ACTIVE);
    HOST_CHECK(First->StateNext == USBPORT_ENDPOINT_PAUSED && First->FrameNumber == 500);
    SetStateOf(Second, USBPORT_ENDPOINT_PAUSED);
    SetStateOf(First, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK_MSG(CountList(&Extension->EpStateChangeList) == 2, "%u changes are queued for two endpoints",
                   (unsigned)CountList(&Extension->EpStateChangeList));
    HOST_CHECK(Extension->EpStateChangeList.Flink == &First->StateChangeLink);
    HOST_CHECK(StateOf(Second) == USBPORT_ENDPOINT_UNKNOWN && !Signals && IsListEmpty(&Extension->WorkerList));

    NextFrame();
    HOST_CHECK(StateOf(First) == USBPORT_ENDPOINT_PAUSED && StateOf(Second) == USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK(IsListEmpty(&Extension->EpStateChangeList) && CountList(&Extension->WorkerList) == 2 && Signals == 2);
    HOST_CHECK(First->LockCounter == -1 && Second->LockCounter == -1);
    Calls[0] = 0;

    USBPORT_QueueEndpointStateChange(First, FALSE);
    USBPORT_QueueEndpointStateChange(Second, TRUE);
    USBPORT_QueueEndpointStateChange(First, TRUE);
    HOST_CHECK(Extension->EpStateChangeList.Flink == &Second->StateChangeLink &&
               Extension->EpStateChangeList.Blink == &First->StateChangeLink && CountList(&Extension->EpStateChangeList) == 2);
}

/* Nothing more is asked of the miniport for an endpoint that is given up; only the worker thread may delete it */
static VOID TestGivenUp(VOID)
{
    static const struct
    {
        const char *Name;
        ULONG MiniportFlags;
        UCHAR Type;
        ULONG Flags;
        ULONG State;
        BOOLEAN AtOnce;
    } Cases[] =
    {
        { "nuked bulk, removed", 0, USB_ENDPOINT_TYPE_BULK, ENDPOINT_FLAG_NUKE, USBPORT_ENDPOINT_REMOVE, TRUE },
        { "nuked bulk, paused", 0, USB_ENDPOINT_TYPE_BULK, ENDPOINT_FLAG_NUKE, USBPORT_ENDPOINT_PAUSED, TRUE },
        { "nuked and aborting, removed", USB3_FLAGS, USB_ENDPOINT_TYPE_BULK, ENDPOINT_FLAG_NUKE | ENDPOINT_FLAG_ABORTING, USBPORT_ENDPOINT_REMOVE, TRUE },
        { "aborting, removed", 0, USB_ENDPOINT_TYPE_BULK, ENDPOINT_FLAG_ABORTING, USBPORT_ENDPOINT_REMOVE, FALSE },
        { "aborting on USB 3, removed", USB3_FLAGS, USB_ENDPOINT_TYPE_BULK, ENDPOINT_FLAG_ABORTING, USBPORT_ENDPOINT_REMOVE, TRUE },
        { "aborting on USB 3, paused", USB3_FLAGS, USB_ENDPOINT_TYPE_BULK, ENDPOINT_FLAG_ABORTING, USBPORT_ENDPOINT_PAUSED, FALSE },
        { "aborting on USB 3 with states", USB3_FLAGS | USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE, USB_ENDPOINT_TYPE_BULK, ENDPOINT_FLAG_ABORTING, USBPORT_ENDPOINT_REMOVE, FALSE },
        { "aborting interrupt on USB 3 with states", USB3_FLAGS | USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE, USB_ENDPOINT_TYPE_INTERRUPT, ENDPOINT_FLAG_ABORTING, USBPORT_ENDPOINT_REMOVE, TRUE },
    };
    PUSBPORT_ENDPOINT Endpoint;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start(Cases[i].MiniportFlags);
        Endpoint = Open(0, Cases[i].Type);
        SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
        HOST_CHECK(CountList(&Extension->EpStateChangeList) == 1);
        Calls[0] = 0;
        InterlockedOr((PLONG)&Endpoint->Flags, Cases[i].Flags);
        SetStateOf(Endpoint, Cases[i].State);
        HOST_CHECK(Endpoint->StateNext == Cases[i].State);
        if (Cases[i].AtOnce)
        {
            CHECK_CALLS("", Cases[i].Name);
            HOST_CHECK_MSG(StateOf(Endpoint) == Cases[i].State && IsListEmpty(&Extension->EpStateChangeList),
                           "%s: the change is not through", Cases[i].Name);
            HOST_CHECK(Signals == 1 && Extension->WorkerList.Flink == &Endpoint->WorkerLink);
        }
        else
        {
            CHECK_CALLS(Cases[i].State == USBPORT_ENDPOINT_REMOVE ? "remove sof " : "pause sof ", Cases[i].Name);
            HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_UNKNOWN && CountList(&Extension->EpStateChangeList) == 1 && !Signals);
        }
    }
}

static VOID TestRootHub(VOID)
{
    PUSBPORT_ENDPOINT Endpoint;

    Start(0);
    Device.IsRootHub = TRUE;
    Endpoint = Open(0, USB_ENDPOINT_TYPE_INTERRUPT);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && !Signals && IsListEmpty(&Extension->WorkerList));
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_REMOVE && Signals == 1 && !IsListEmpty(&Extension->WorkerList));
    HOST_CHECK(IsListEmpty(&Extension->EpStateChangeList));
    CHECK_CALLS("", "a root hub");
}

typedef enum _WAKE
{
    Nobody,
    Thread,
    Dpc,
    Interrupt
} WAKE;

static VOID CheckWake(PUSBPORT_ENDPOINT Endpoint, ULONG Type, WAKE Expected, const char *Name)
{
    BOOLEAN Queued;
    ULONG Before = Signals;

    Calls[0] = 0;
    USBPORT_InvalidateEndpointHandler(&Fdo, Endpoint, Type);
    Queued = KeRemoveQueueDpc(&Extension->WorkerRequestDpc);
    HOST_CHECK_MSG((Signals != Before) == (Expected == Thread) && Queued == (Expected == Dpc), "%s, type %u: thread %u, call %u", Name,
                   (unsigned)Type, (unsigned)(Signals - Before), Queued);
    CHECK_CALLS(Expected == Interrupt ? "sof " : "", Name);
}

static VOID EmptyWorkerList(VOID)
{
    PLIST_ENTRY Entry;

    while (!IsListEmpty(&Extension->WorkerList))
    {
        Entry = RemoveHeadList(&Extension->WorkerList);
        Entry->Flink = Entry->Blink = NULL;
    }
}

static VOID TestInvalidate(VOID)
{
    static const WAKE Wakes[] = { Nobody, Thread, Dpc, Interrupt };
    PUSBPORT_ENDPOINT Endpoint, Second, Hub;
    LIST_ENTRY Link;
    ULONG Type;

    Start(0);
    Endpoint = Open(0, USB_ENDPOINT_TYPE_BULK);
    Second = Open(1, USB_ENDPOINT_TYPE_INTERRUPT);
    Device.IsRootHub = TRUE;
    Hub = Open(2, USB_ENDPOINT_TYPE_INTERRUPT);

    for (Type = INVALIDATE_ENDPOINT_ONLY; Type <= INVALIDATE_ENDPOINT_INT_NEXT_SOF; Type++)
    {
        CheckWake(Endpoint, Type, Wakes[Type], "one endpoint");
        HOST_CHECK(CountList(&Extension->WorkerList) == 1 && Extension->WorkerList.Flink == &Endpoint->WorkerLink);
        CheckWake(Endpoint, Type, Type == INVALIDATE_ENDPOINT_INT_NEXT_SOF ? Nobody : Wakes[Type], "one endpoint again");
        HOST_CHECK(CountList(&Extension->WorkerList) == 1);
        EmptyWorkerList();

        CheckWake(NULL, Type, Wakes[Type], "all endpoints");
        HOST_CHECK(CountList(&Extension->WorkerList) == 2 && !Hub->WorkerLink.Flink && Second->WorkerLink.Flink);
        EmptyWorkerList();

        CheckWake(Hub, Type, Thread, "the root hub");
        HOST_CHECK(CountList(&Extension->WorkerList) == 1);
        EmptyWorkerList();

        InterlockedOr((PLONG)&Extension->Flags, USBPORT_FLAG_HC_SUSPEND);
        CheckWake(Endpoint, Type, Thread, "a suspended controller");
        InterlockedAnd((PLONG)&Extension->Flags, ~USBPORT_FLAG_HC_SUSPEND);
        EmptyWorkerList();

        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_IDLE);
        Second->StateLast = Second->StateNext = USBPORT_ENDPOINT_CLOSED;
        CheckWake(Endpoint, Type, Type == INVALIDATE_ENDPOINT_INT_NEXT_SOF ? Nobody : Wakes[Type], "an idle endpoint");
        CheckWake(Second, Type, Type == INVALIDATE_ENDPOINT_INT_NEXT_SOF ? Nobody : Wakes[Type], "a closed endpoint");
        CheckWake(NULL, Type, Type == INVALIDATE_ENDPOINT_INT_NEXT_SOF ? Nobody : Wakes[Type], "an idle and a closed endpoint");
        HOST_CHECK(IsListEmpty(&Extension->WorkerList));
        InterlockedAnd((PLONG)&Endpoint->Flags, ~ENDPOINT_FLAG_IDLE);
        Second->StateLast = Second->StateNext = USBPORT_ENDPOINT_ACTIVE;

        Link = Endpoint->EndpointLink;
        Endpoint->EndpointLink.Flink = Endpoint->EndpointLink.Blink = NULL;
        CheckWake(Endpoint, Type, Type == INVALIDATE_ENDPOINT_INT_NEXT_SOF ? Nobody : Wakes[Type], "an endpoint not yet published");
        HOST_CHECK(IsListEmpty(&Extension->WorkerList));
        Endpoint->EndpointLink = Link;
    }
}

/* Once the endpoint is on the worker's list and the list is unlocked, the worker thread can delete it */
static PUSBPORT_ENDPOINT Deleted;

static VOID DeleteOnRelease(PKSPIN_LOCK Lock)
{
    if (Lock == &Extension->EndpointListSpinLock)
    {
        ReleaseHook = NULL;
        USBPORT_FreePoolWithTagDbg(Deleted, USB_PORT_TAG, __FILE__, __LINE__);
    }
}

static VOID TestDeletedWhileInvalidated(VOID)
{
    BOOLEAN Faulted = FALSE;

    Start(0);
    Deleted = Open(0, USB_ENDPOINT_TYPE_BULK);
    ReleaseHook = DeleteOnRelease;
    _SEH2_TRY
    {
        USBPORT_InvalidateEndpointHandler(&Fdo, Deleted, INVALIDATE_ENDPOINT_WORKER_THREAD);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Faulted = TRUE;
    }
    _SEH2_END;
    HOST_CHECK_MSG(!Faulted && !ReleaseHook && Signals == 1, "the endpoint was read after the worker thread could delete it");
}

static VOID TestNuke(VOID)
{
    PUSBPORT_ENDPOINT Endpoint, Second, Hub;

    Start(0);
    Endpoint = Open(0, USB_ENDPOINT_TYPE_BULK);
    Second = Open(1, USB_ENDPOINT_TYPE_INTERRUPT);
    Device.IsRootHub = TRUE;
    Hub = Open(2, USB_ENDPOINT_TYPE_INTERRUPT);
    USBPORT_NukeAllEndpoints(&Fdo);
    HOST_CHECK((Endpoint->Flags & ENDPOINT_FLAG_NUKE) && (Second->Flags & ENDPOINT_FLAG_NUKE) && !(Hub->Flags & ENDPOINT_FLAG_NUKE));
    CHECK_CALLS("", "giving up all endpoints");
}

/* The controller is reset by another processor just before the miniport is called */
static ULONG NukeAt;

static VOID NukeOnAcquire(PKSPIN_LOCK Lock)
{
    if (Lock == &Extension->MiniportSpinLock && !NukeAt--)
    {
        AcquireHook = NULL;
        InterlockedOr((PLONG)&CONTAINING_RECORD(Extension->EndpointList.Flink, USBPORT_ENDPOINT, EndpointLink)->Flags, ENDPOINT_FLAG_NUKE);
        memset(Controller.Miniport, 0, sizeof(Controller.Miniport));
    }
}

static VOID TestNukedBeforeChange(VOID)
{
    PUSBPORT_ENDPOINT Endpoint;

    Start(0);
    Endpoint = Open(0, USB_ENDPOINT_TYPE_BULK);
    NukeAt = 0;
    AcquireHook = NukeOnAcquire;
    SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
    HOST_CHECK(!AcquireHook);
    CHECK_CALLS("", "an endpoint of the controller before its reset");
    HOST_CHECK_MSG(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && Signals == 1 && IsListEmpty(&Extension->EpStateChangeList),
                   "the state change of an endpoint that was given up is still open");
}

static VOID TestQueuedTransfers(VOID)
{
    USBPORT_TRANSFER Pending = { 0 }, Done = { 0 }, Waiting = { 0 }, Sent = { 0 };
    PUSBPORT_ENDPOINT Endpoint;
    ULONG Count = 7;

    Start(0);
    Endpoint = Open(0, USB_ENDPOINT_TYPE_BULK);
    HOST_CHECK(!USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, NULL));
    Endpoint->FlushPendingLock = 1;
    HOST_CHECK(!USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, NULL));
    Endpoint->FlushPendingLock = 2;
    HOST_CHECK(USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, NULL));
    Endpoint->FlushPendingLock = 0;

    InsertTailList(&Endpoint->PendingTransferList, &Pending.TransferLink);
    HOST_CHECK(USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, NULL));
    RemoveEntryList(&Pending.TransferLink);
    InsertTailList(&Endpoint->MappingTransferList, &Pending.MappingLink);
    HOST_CHECK(USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, NULL));
    RemoveEntryList(&Pending.MappingLink);

    Done.Flags = TRANSFER_FLAG_COMPLETED | TRANSFER_FLAG_SUBMITED;
    InsertTailList(&Endpoint->TransferList, &Done.TransferLink);
    HOST_CHECK(!USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, &Count) && !Count);
    InsertTailList(&Endpoint->TransferList, &Waiting.TransferLink);
    HOST_CHECK(USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, &Count) && !Count);
    Sent.Flags = TRANSFER_FLAG_SUBMITED;
    InsertTailList(&Endpoint->TransferList, &Sent.TransferLink);
    HOST_CHECK(USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, &Count) && Count == 1);
    HOST_CHECK(USBPORT_EndpointHasQueuedTransfers(&Fdo, Endpoint, NULL));
    InitializeListHead(&Endpoint->TransferList);
}

static VOID TestLists(VOID)
{
    PUSBPORT_ENDPOINT Endpoint, Second;

    Start(0);
    Endpoint = Open(0, USB_ENDPOINT_TYPE_BULK);
    Second = Open(1, USB_ENDPOINT_TYPE_BULK);
    HOST_CHECK(USBPORT_IsEndpointOnList(Extension, Endpoint) && USBPORT_IsEndpointOnList(Extension, Second));
    HOST_CHECK(!USBPORT_IsEndpointOnList(Extension, NULL) && !USBPORT_IsEndpointOnList(NULL, Endpoint));
    RemoveEntryList(&Endpoint->EndpointLink);
    HOST_CHECK(!USBPORT_IsEndpointOnList(Extension, Endpoint) && USBPORT_IsEndpointOnList(Extension, Second));

    HOST_CHECK(USBPORT_ValidatePipeHandle(&Device, &Pipes[0]) && USBPORT_ValidatePipeHandle(&Device, &Pipes[1]));
    HOST_CHECK(!USBPORT_ValidatePipeHandle(&Device, &Pipes[2]) && !USBPORT_ValidatePipeHandle(&Device, NULL));
    HOST_CHECK(!USBPORT_ValidatePipeHandle(&Device, (PUSBPORT_PIPE_HANDLE)-1));
    USBPORT_RemovePipeHandle(&Device, &Pipes[0]);
    HOST_CHECK(!USBPORT_ValidatePipeHandle(&Device, &Pipes[0]) && !Pipes[0].PipeLink.Flink && !Pipes[0].PipeLink.Blink);
    USBPORT_AddPipeHandle(&Device, &Pipes[0]);
    HOST_CHECK(USBPORT_ValidatePipeHandle(&Device, &Pipes[0]) && Device.PipeHandleList.Blink == &Pipes[0].PipeLink);
}

int main(void)
{
    TestChange();
    TestGivenUp();
    TestRootHub();
    TestInvalidate();
    TestDeletedWhileInvalidated();
    TestNuke();
    TestNukedBeforeChange();
    TestQueuedTransfers();
    TestLists();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
