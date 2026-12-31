/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The worker thread sleeps while a USB endpoint has to wait, and is woken when it can go on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define MAX_VISITS 200

static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static PUSBPORT_ENDPOINT Endpoint;
static PUSBPORT_TRANSFER Transfers[4];
static USBPORT_ISO_BLOCK IsoBlocks[4];
static URB Urbs[4];
static ULONG TransferCount, Rounds;
static VOID (*Release)(VOID);

static VOID Start(ULONG MiniportFlags, UCHAR Type)
{
    StartController(MiniportFlags, TOTAL_USB20_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&Pipe, Type, 0x81, 64, 1);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    TransferCount = 0;
}

static VOID Add(ULONG Flags)
{
    ULONG Number = TransferCount++;
    PUSBPORT_TRANSFER Transfer;

    Transfer = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Transfer) + sizeof(USBPORT_MINIPORT_TRANSFER_HEADER) + MINIPORT_TRANSFER_SIZE,
                                           USB_PORT_TAG, __FILE__, __LINE__);
    memset(Transfer, 0, sizeof(*Transfer));
    Transfer->PortTransferLength = sizeof(*Transfer);
    USBPORT_InitializeMiniportTransfer(Transfer);
    Transfer->TransferParameters.TransferCounter = Number;
    Transfer->TransferParameters.TransferBufferLength = 64;
    Transfer->Endpoint = Endpoint;
    Transfer->FdoDevice = &Fdo;
    Transfer->Flags = Flags;
    Transfer->Urb = &Urbs[Number];
    memset(&Urbs[Number], 0, sizeof(URB));
    Urbs[Number].UrbHeader.UsbdDeviceHandle = &Device;
    Urbs[Number].UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    Urbs[Number].UrbControlTransfer.hca.Reserved8[0] = Transfer;
    if (Flags & TRANSFER_FLAG_ISO)
    {
        memset(&IsoBlocks[Number], 0, sizeof(IsoBlocks[Number]));
        IsoBlocks[Number].StartFrame = Frame + 4;
        IsoBlocks[Number].NumberOfPackets = 1;
        Transfer->IsoBlockPtr = &IsoBlocks[Number];
        Urbs[Number].UrbHeader.Function = URB_FUNCTION_ISOCH_TRANSFER;
        Urbs[Number].UrbIsochronousTransfer.NumberOfPackets = 1;
    }
    InsertTailList(&Endpoint->TransferList, &Transfer->TransferLink);
    Transfers[Number] = Transfer;
}

static VOID Abort(ULONG Number)
{
    InterlockedOr((PLONG)&Transfers[Number]->Flags, TRANSFER_FLAG_ABORTED);
}

/* Every round of the worker thread looks at its list; one that does not end lets go of the endpoint after a while */
static VOID CountRounds(PKSPIN_LOCK Lock)
{
    if (Lock == &Extension->EndpointListSpinLock && ++Rounds == MAX_VISITS)
    {
        AcquireHook = NULL;
        Release();
        AcquireHook = CountRounds;
    }
}

static VOID RunWorkerThread(const char *Name)
{
    Rounds = 0;
    USBPORT_InvalidateEndpointHandler(&Fdo, Endpoint, INVALIDATE_ENDPOINT_WORKER_THREAD);
    Signals = 0;
    AcquireHook = CountRounds;
    USBPORT_WorkerThreadHandler(&Fdo);
    AcquireHook = NULL;
    HOST_CHECK_MSG(Rounds < MAX_VISITS / 10, "%s: the worker thread runs without a pause", Name);
    HOST_CHECK_MSG(!Signals || Rounds >= MAX_VISITS, "%s: the worker thread wakes itself", Name);
    HOST_CHECK(IsListEmpty(&Extension->WorkerList) || Rounds >= MAX_VISITS);
}

/* As long as somebody wakes the thread it comes again */
static VOID RunWhileSignaled(VOID)
{
    ULONG i;

    for (i = 0; Signals && i < 20; i++)
    {
        Signals = 0;
        USBPORT_WorkerThreadHandler(&Fdo);
    }
    HOST_CHECK(i < 20);
}

static VOID LetGo(VOID)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_ReleaseEndpointLock(Endpoint);
    KeLowerIrql(OldIrql);
}

static VOID TestLocked(VOID)
{
    Start(0, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    HOST_CHECK(InterlockedIncrement(&Endpoint->LockCounter) == 0);
    Release = LetGo;
    RunWorkerThread("a locked endpoint");
    if (Rounds >= MAX_VISITS)
        return;
    CHECK_CALLS("", "a locked endpoint");
    HOST_CHECK(Endpoint->LockCounter == 0);
    LetGo();
    HOST_CHECK_MSG(Signals, "nobody wakes the worker thread when the endpoint is unlocked");
    RunWhileSignaled();
    CHECK_CALLS("poll submit0 ", "an unlocked endpoint");
    HOST_CHECK(Endpoint->LockCounter == -1 && !Endpoint->TimeoutPin && PoolBlocks == 2);

    /* Without a visitor that had to go away, nobody is woken */
    HOST_CHECK(InterlockedIncrement(&Endpoint->LockCounter) == 0);
    LetGo();
    HOST_CHECK(!Signals);
}

static VOID TestSettling(VOID)
{
    Start(0, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Work(Endpoint);
    Abort(0);
    Work(Endpoint);
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_UNKNOWN);
    Calls[0] = 0;
    Release = NextFrame;
    RunWorkerThread("an endpoint that waits for a frame");
    if (Rounds >= MAX_VISITS)
        return;
    CHECK_CALLS("poll ", "an endpoint that waits for a frame");
    NextFrame();
    HOST_CHECK_MSG(Signals, "nobody wakes the worker thread after the frame");
    RunWhileSignaled();
    HOST_CHECK(!strncmp(Calls, "poll abort0 activate sof ", 25) && IsListEmpty(&Endpoint->TransferList));
}

static VOID EndIsoFrames(VOID)
{
    Frame += 10;
}

/* A miniport for USB 3 stops the endpoint, for the others the frames of the transfer have to be over */
static VOID TestIso(ULONG MiniportFlags, const char *Name)
{
    ULONG i;

    Start(MiniportFlags, USB_ENDPOINT_TYPE_ISOCHRONOUS);
    Add(TRANSFER_FLAG_ISO);
    Work(Endpoint);
    Abort(0);
    Work(Endpoint);
    NextFrame();
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED);
    Calls[0] = 0;
    Release = EndIsoFrames;
    RunWorkerThread(Name);
    if (Rounds >= MAX_VISITS)
        return;
    if (MiniportFlags & USB_MINIPORT_FLAGS_USB3)
    {
        HOST_CHECK_MSG(IsListEmpty(&Endpoint->TransferList) && strstr(Calls, "poll abort0 activate "), "%s: \"%s\"", Name, Calls);
        return;
    }
    CHECK_CALLS("poll sof ", Name);
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && CountList(&Endpoint->TransferList) == 1);

    for (i = 0; i < 10 && !IsListEmpty(&Endpoint->TransferList); i++)
    {
        Signals = 0;
        NextFrame();
        HOST_CHECK_MSG(Signals, "%s: nobody wakes the worker thread in frame %u", Name, i);
        USBPORT_WorkerThreadHandler(&Fdo);
    }
    HOST_CHECK_MSG(i == 5 && strstr(Calls, "abort0 "), "%s: the transfer was taken back after %u frames", Name, i);
}

static VOID AbortAll(VOID)
{
    Abort(1);
}

/* A reset of the controller leaves a transfer that nobody has aborted yet on an endpoint that was paused for another one */
static VOID TestLost(VOID)
{
    Start(0, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Add(0);
    Work(Endpoint);
    Abort(0);
    Work(Endpoint);
    NextFrame();
    USBPORT_NukeAllEndpoints(&Fdo);
    Calls[0] = 0;
    Release = AbortAll;
    RunWorkerThread("a lost endpoint");
    if (Rounds >= MAX_VISITS)
        return;
    CHECK_CALLS("", "a lost endpoint");
    HOST_CHECK(CountList(&Endpoint->TransferList) == 1);
    USBPORT_AbortEndpoint(&Fdo, Endpoint, NULL);
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK(IsListEmpty(&Endpoint->TransferList) && IsListEmpty(&Extension->WorkerList));
}

int main(void)
{
    TestLocked();
    TestSettling();
    TestIso(0, "an aborted isochronous transfer");
    TestIso(USB_MINIPORT_FLAGS_USB3 | USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE, "an aborted isochronous transfer on USB 3");
    TestLost();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
