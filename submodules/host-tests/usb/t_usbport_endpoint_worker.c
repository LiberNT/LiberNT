/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How the transfers of a USB endpoint are sent, retried, failed and aborted, and how the endpoint is closed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define USB3_FLAGS (USB_MINIPORT_FLAGS_USB3 | USB_MINIPORT_FLAGS_CLOSE_AT_PASSIVE)
#define PENDING_STATUS ((USBD_STATUS)0x7777)

static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static PUSBPORT_ENDPOINT Endpoint;
static PUSBPORT_TRANSFER Transfers[8];
static USBPORT_ISO_BLOCK IsoBlocks[8];
static URB Urbs[8];
static ULONG TransferCount;

static VOID Start(ULONG MiniportFlags, UCHAR Type)
{
    StartController(MiniportFlags, TOTAL_USB20_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&Pipe, Type, Type == USB_ENDPOINT_TYPE_CONTROL ? 0 : 0x81, 64, 1);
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
    Urbs[Number].UrbHeader.Status = PENDING_STATUS;
    Urbs[Number].UrbControlTransfer.hca.Reserved8[0] = Transfer;
    if (Flags & TRANSFER_FLAG_ISO)
    {
        memset(&IsoBlocks[Number], 0, sizeof(IsoBlocks[Number]));
        IsoBlocks[Number].StartFrame = Frame + 5;
        IsoBlocks[Number].NumberOfPackets = 1;
        IsoBlocks[Number].Packets[0].Status = USBD_STATUS_ISO_NOT_ACCESSED_BY_HW;
        Transfer->IsoBlockPtr = &IsoBlocks[Number];
        Urbs[Number].UrbHeader.Function = URB_FUNCTION_ISOCH_TRANSFER;
        Urbs[Number].UrbIsochronousTransfer.NumberOfPackets = 1;
    }
    InsertTailList(&Endpoint->TransferList, &Transfer->TransferLink);
    Transfers[Number] = Transfer;
}

static VOID Mark(ULONG Number, ULONG Flags)
{
    InterlockedOr((PLONG)&Transfers[Number]->Flags, Flags);
}

static BOOLEAN IsSent(ULONG Number)
{
    return (Transfers[Number]->Flags & (TRANSFER_FLAG_SUBMITED | TRANSFER_FLAG_COMPLETED)) == TRANSFER_FLAG_SUBMITED;
}

/* The worker thread gives the transfer back through the list of the finished ones */
static VOID CheckDone(ULONG Number, USBD_STATUS Status, const char *Name)
{
    HOST_CHECK_MSG((Transfers[Number]->Flags & TRANSFER_FLAG_COMPLETED) && Transfers[Number]->USBDStatus == Status,
                   "%s: transfer %u has the flags 0x%x and the status 0x%x", Name, (unsigned)Number, (unsigned)Transfers[Number]->Flags,
                   (unsigned)Transfers[Number]->USBDStatus);
    HOST_CHECK(Extension->DoneTransferList.Blink == &Transfers[Number]->DoneLink && KeRemoveQueueDpc(&Extension->TransferFlushDpc));
}

static VOID CheckCanceled(ULONG Number, USBD_STATUS Status, const char *Name)
{
    HOST_CHECK_MSG(Urbs[Number].UrbHeader.Status == Status, "%s: transfer %u ended with 0x%x, not 0x%x", Name, (unsigned)Number,
                   (unsigned)Urbs[Number].UrbHeader.Status, (unsigned)Status);
}

static VOID TestSend(VOID)
{
    static const struct
    {
        const char *Name;
        ULONG MiniportFlags;
        UCHAR Type;
        BOOLEAN AllAtOnce;
    } Cases[] =
    {
        { "control", 0, USB_ENDPOINT_TYPE_CONTROL, FALSE },
        { "bulk", 0, USB_ENDPOINT_TYPE_BULK, FALSE },
        { "interrupt", 0, USB_ENDPOINT_TYPE_INTERRUPT, FALSE },
        { "isochronous", 0, USB_ENDPOINT_TYPE_ISOCHRONOUS, TRUE },
        { "control on USB 3", USB3_FLAGS, USB_ENDPOINT_TYPE_CONTROL, FALSE },
        { "bulk on USB 3", USB3_FLAGS, USB_ENDPOINT_TYPE_BULK, TRUE },
        { "interrupt on USB 3", USB3_FLAGS, USB_ENDPOINT_TYPE_INTERRUPT, TRUE },
        { "isochronous on USB 3", USB3_FLAGS, USB_ENDPOINT_TYPE_ISOCHRONOUS, TRUE },
    };
    ULONG i, Iso;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start(Cases[i].MiniportFlags, Cases[i].Type);
        Work(Endpoint);
        CHECK_CALLS("poll ", Cases[i].Name);

        Iso = Cases[i].Type == USB_ENDPOINT_TYPE_ISOCHRONOUS ? TRANSFER_FLAG_ISO : 0;
        Add(Iso);
        Add(Iso);
        Add(Iso);
        Work(Endpoint);
        HOST_CHECK(Endpoint->LockCounter == -1);
        CHECK_CALLS(!Cases[i].AllAtOnce ? "poll submit0 " : Iso ? "poll iso0 iso1 iso2 " : "poll submit0 submit1 submit2 ", Cases[i].Name);
        HOST_CHECK(IsSent(0) && IsSent(1) == Cases[i].AllAtOnce && IsSent(2) == Cases[i].AllAtOnce);
        Work(Endpoint);
        CHECK_CALLS("poll ", Cases[i].Name);

        Mark(0, TRANSFER_FLAG_COMPLETED);
        Work(Endpoint);
        CHECK_CALLS(Cases[i].AllAtOnce ? "poll " : "poll submit1 ", Cases[i].Name);
        HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_ACTIVE && !Signals && IsListEmpty(&Extension->WorkerList));
    }
}

static VOID TestRefused(VOID)
{
    static const struct
    {
        MPSTATUS Answer;
        USBD_STATUS Status;
    } Cases[] =
    {
        { MP_STATUS_FAILURE, USBD_STATUS_REQUEST_FAILED },
        { MP_STATUS_NO_RESOURCES, USBD_STATUS_INSUFFICIENT_RESOURCES },
        { MP_STATUS_NO_BANDWIDTH, USBD_STATUS_NO_BANDWIDTH },
        { MP_STATUS_ERROR, USBD_STATUS_REQUEST_FAILED },
        { MP_STATUS_NOT_SUPPORTED, USBD_STATUS_NOT_SUPPORTED },
        { MP_STATUS_HW_ERROR, USBD_STATUS_REQUEST_FAILED },
        { MP_STATUS_UNSUCCESSFUL, USBD_STATUS_REQUEST_FAILED },
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start(0, USB_ENDPOINT_TYPE_BULK);
        Add(0);
        Add(0);
        SubmitStatus = Cases[i].Answer;
        Work(Endpoint);
        CHECK_CALLS("poll submit0 ", "a refused transfer");
        CheckDone(0, Cases[i].Status, "a refused transfer");
        HOST_CHECK(!(Transfers[0]->Flags & TRANSFER_FLAG_SUBMITED) && !Transfers[1]->Flags);
        SubmitStatus = MP_STATUS_SUCCESS;
        Work(Endpoint);
        HOST_CHECK(IsSent(1));
        CHECK_CALLS("poll submit1 ", "the transfer after a refused one");
    }

    Start(0, USB_ENDPOINT_TYPE_ISOCHRONOUS);
    Add(TRANSFER_FLAG_ISO);
    SubmitStatus = MP_STATUS_ERROR;
    Work(Endpoint);
    CheckDone(0, USBD_STATUS_REQUEST_FAILED, "a refused isochronous transfer");
    HOST_CHECK(IsoBlocks[0].Packets[0].Status == USBD_STATUS_ISO_NOT_ACCESSED_BY_HW);

    /* A miniport without room asks again once a transfer is through, if there is one */
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Work(Endpoint);
    Add(0);
    SubmitStatus = MP_STATUS_NO_RESOURCES;
    Work(Endpoint);
    HOST_CHECK(!Transfers[1]->Flags && IsListEmpty(&Extension->DoneTransferList));
    Mark(0, TRANSFER_FLAG_COMPLETED);
    Work(Endpoint);
    CheckDone(1, USBD_STATUS_INSUFFICIENT_RESOURCES, "no room and nothing under way");
}

static VOID TestBusy(VOID)
{
    ULONG64 Now;

    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Add(0);
    Transfers[0]->TimeOut = 20;
    HostSetInterruptTime(5000000);
    Now = KeQueryInterruptTime();
    SubmitStatus = MP_STATUS_BUSY;
    Work(Endpoint);
    CHECK_CALLS("poll submit0 ", "a busy miniport");
    HOST_CHECK(!Transfers[0]->Flags && !Transfers[1]->Flags && IsListEmpty(&Extension->DoneTransferList));
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_ACTIVE && Transfers[0]->Time.QuadPart == Now + 20 * 10000 && !Transfers[1]->Time.QuadPart);

    HostSetInterruptTime(Now + 100000);
    SubmitStatus = MP_STATUS_SUCCESS;
    Work(Endpoint);
    HOST_CHECK(IsSent(0) && IsSent(1));
    CHECK_CALLS("poll submit0 submit1 ", "a miniport that is free again");
    HOST_CHECK_MSG(Transfers[0]->Time.QuadPart == Now + 20 * 10000, "the time for the transfer started again");
}

/* The miniport finishes the transfer it is asked to abort */
static BOOLEAN CompleteOnAbort;

static VOID NTAPI AbortOrComplete(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PVOID MiniPortTransfer, PULONG CompletedLength)
{
    AbortTransfer(MiniPortExtension, MiniPortEndpoint, MiniPortTransfer, CompletedLength);
    if (CompleteOnAbort)
    {
        USBPORT_QueueDoneTransfer(USBPORT_GetMiniportTransferHeader(MiniPortTransfer)->Transfer, USBD_STATUS_SUCCESS);
        KeRemoveQueueDpc(&Extension->TransferFlushDpc);
    }
}

static VOID TestAbort(VOID)
{
    ULONG Blocks;

    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Blocks = PoolBlocks;
    Add(0);
    Add(0);
    Add(0);
    Work(Endpoint);
    Add(0);
    Add(0);
    Calls[0] = 0;
    Mark(0, TRANSFER_FLAG_ABORTED);
    Mark(1, TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_COMPLETED);
    Mark(2, TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_DEVICE_GONE);
    Mark(3, TRANSFER_FLAG_CANCELED | TRANSFER_FLAG_TIMED_OUT);
    AbortedLength = 17;

    Work(Endpoint);
    CHECK_CALLS("poll pause sof ", "a transfer to abort");
    Signals = 0;
    Work(Endpoint);
    HOST_CHECK_MSG(!Signals && !Endpoint->WorkerLink.Flink, "a worker comes again before the endpoint is paused");
    CHECK_CALLS("poll ", "an endpoint that is not paused yet");
    HOST_CHECK(CountList(&Endpoint->TransferList) == 5);

    NextFrame();
    HOST_CHECK_MSG(Signals && Endpoint->WorkerLink.Flink, "nobody comes when the endpoint is paused");
    Signals = 0;
    Work(Endpoint);
    CHECK_CALLS("poll abort0 abort2 activate sof ", "a paused endpoint");
    CheckCanceled(0, USBD_STATUS_CANCELED, "aborted");
    CheckCanceled(1, PENDING_STATUS, "finished before");
    CheckCanceled(2, USBD_STATUS_DEVICE_GONE, "aborted, the device is gone");
    CheckCanceled(3, USBD_STATUS_TIMEOUT, "timed out before it was sent");
    CheckCanceled(4, PENDING_STATUS, "not aborted");
    HOST_CHECK_MSG(Urbs[0].UrbBulkOrInterruptTransfer.TransferBufferLength == 17, "%u bytes of the aborted transfer were moved",
                   (unsigned)Urbs[0].UrbBulkOrInterruptTransfer.TransferBufferLength);
    HOST_CHECK(CountList(&Endpoint->TransferList) == 2 && IsListEmpty(&Endpoint->CancelList) && PoolBlocks == Blocks + 2);

    NextFrame();
    Work(Endpoint);
    HOST_CHECK(IsSent(4));
    CHECK_CALLS("poll submit4 ", "the endpoint is active again");

    Start(0, USB_ENDPOINT_TYPE_BULK);
    Interface.Packet.AbortTransfer = AbortOrComplete;
    CompleteOnAbort = TRUE;
    Add(0);
    Work(Endpoint);
    Mark(0, TRANSFER_FLAG_ABORTED);
    Work(Endpoint);
    NextFrame();
    Work(Endpoint);
    CHECK_CALLS("poll submit0 poll pause sof poll abort0 activate sof ", "a transfer that finishes meanwhile");
    CheckCanceled(0, PENDING_STATUS, "a transfer that finishes meanwhile");
    HOST_CHECK(CountList(&Endpoint->TransferList) == 1 && CountList(&Extension->DoneTransferList) == 1);
    CompleteOnAbort = FALSE;
}

/* The controller can read the packets of an isochronous transfer until their frames are over */
static VOID TestAbortIso(ULONG FirstFrame, const char *Name)
{
    ULONG i;

    Start(0, USB_ENDPOINT_TYPE_ISOCHRONOUS);
    Add(TRANSFER_FLAG_ISO);
    Frame = FirstFrame - 3;
    IsoBlocks[0].StartFrame = FirstFrame + 4;
    Work(Endpoint);
    Mark(0, TRANSFER_FLAG_ABORTED);
    Work(Endpoint);
    Frame = FirstFrame - 1;
    Endpoint->FrameNumber = Frame - 1;
    NextFrame();
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && Frame == FirstFrame);

    for (i = 0; i < 6; i++)
    {
        RemoveEntryList(&Endpoint->WorkerLink);
        Endpoint->WorkerLink.Flink = Endpoint->WorkerLink.Blink = NULL;
        Calls[0] = 0;
        Signals = 0;
        Work(Endpoint);
        HOST_CHECK_MSG(!strcmp(Calls, "poll sof "), "%s: frame %u of the transfer: the miniport saw \"%s\"", Name, i, Calls);
        HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && !Signals && !Endpoint->WorkerLink.Flink);
        NextFrame();
        if (!Frame)
            NextFrame();
        HOST_CHECK_MSG(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && Signals && Endpoint->WorkerLink.Flink,
                       "%s: nobody comes after frame %u", Name, i);
        i += !Frame || Frame == 1;
    }
    Calls[0] = 0;
    Work(Endpoint);
    CHECK_CALLS("poll abort0 activate sof ", Name);
    CheckCanceled(0, USBD_STATUS_CANCELED, Name);
    HOST_CHECK(Urbs[0].UrbIsochronousTransfer.IsoPacket[0].Status == USBD_STATUS_ISO_NOT_ACCESSED_BY_HW);
    HOST_CHECK(Urbs[0].UrbIsochronousTransfer.ErrorCount == 1);
}

static VOID TestAbortSplit(VOID)
{
    PUSBPORT_TRANSFER Parent;

    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(TRANSFER_FLAG_PARENT);
    Parent = Transfers[0];
    RemoveEntryList(&Parent->TransferLink);
    InitializeListHead(&Parent->SplitTransfersList);
    Add(TRANSFER_FLAG_SPLITED);
    Add(TRANSFER_FLAG_SPLITED);
    Transfers[1]->ParentTransfer = Transfers[2]->ParentTransfer = Parent;
    InsertTailList(&Parent->SplitTransfersList, &Transfers[1]->SplitLink);
    InsertTailList(&Parent->SplitTransfersList, &Transfers[2]->SplitLink);
    /* The second part waits for the end of the first one */
    Work(Endpoint);
    HOST_CHECK(IsSent(1) && !IsSent(2));
    Mark(1, TRANSFER_FLAG_ABORTED);
    Mark(2, TRANSFER_FLAG_ABORTED);
    AbortedLength = 10;
    Work(Endpoint);
    NextFrame();
    Calls[0] = 0;
    Work(Endpoint);
    CHECK_CALLS("poll abort1 activate sof ", "the parts of a transfer");
    CheckCanceled(0, USBD_STATUS_CANCELED, "the parts of a transfer");
    HOST_CHECK(Urbs[0].UrbBulkOrInterruptTransfer.TransferBufferLength == 10 && PoolBlocks == 1);
}

static VOID AddParts(ULONG StreamId, ULONG Count)
{
    ULONG First = TransferCount, i;
    PUSBPORT_TRANSFER Parent;

    Add(TRANSFER_FLAG_PARENT);
    Parent = Transfers[First];
    Parent->TransferParameters.Reserved2 = StreamId;
    RemoveEntryList(&Parent->TransferLink);
    InitializeListHead(&Parent->SplitTransfersList);
    for (i = First + 1; i <= First + Count; i++)
    {
        Add(TRANSFER_FLAG_SPLITED);
        Transfers[i]->TransferParameters.Reserved2 = StreamId;
        Transfers[i]->ParentTransfer = Parent;
        InsertTailList(&Parent->SplitTransfersList, &Transfers[i]->SplitLink);
    }
}

static VOID End(ULONG Number)
{
    KIRQL OldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, &Transfers[Number]->TransferParameters, USBD_STATUS_SUCCESS, 64);
    KeLowerIrql(OldIrql);
    USBPORT_FlushDoneTransfers(&Fdo);
}

static VOID CheckSent(const char *Expected, const char *Name)
{
    char Sent[RTL_NUMBER_OF(Transfers) + 1] = "";
    ULONG i;

    for (i = 0; i < TransferCount; i++)
        Sent[i] = Expected[i] == '-' ? '-' : IsSent(i) ? '1' : '0';
    HOST_CHECK_MSG(!strcmp(Sent, Expected), "%s: \"%s\" are with the controller, not \"%s\"", Name, Sent, Expected);
}

/* The device chooses the stream that it goes on with, so a request that waits for its next part holds up its own stream only */
static VOID TestStreams(VOID)
{
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Transfers[0]->TransferParameters.Reserved2 = 3;
    AddParts(1, 2);
    Add(0);
    Transfers[4]->TransferParameters.Reserved2 = 2;
    Add(0);
    Transfers[5]->TransferParameters.Reserved2 = 1;
    Work(Endpoint);
    CheckSent("1-1010", "three streams");

    /* The device ends the part first, and nobody else asks for a visit while the other streams go on */
    Signals = 0;
    End(2);
    USBPORT_WorkerThreadHandler(&Fdo);
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
    CheckSent("1--111", "three streams, one part ended");
    End(3);
    End(5);
    End(4);
    End(0);
    HOST_CHECK(PoolBlocks == 1);

    /* Two streams wait, and a third one takes several requests */
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    AddParts(1, 2);
    AddParts(2, 2);
    Add(0);
    Transfers[6]->TransferParameters.Reserved2 = 1;
    Work(Endpoint);
    CheckSent("-10-100", "two streams wait");
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    AddParts(1, 2);
    Add(0);
    Add(0);
    Transfers[3]->TransferParameters.Reserved2 = Transfers[4]->TransferParameters.Reserved2 = 2;
    Work(Endpoint);
    CheckSent("-1011", "several requests of one stream");

    /* A refused request does not hold up the next one of its stream */
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    AddParts(1, 2);
    Work(Endpoint);
    Add(0);
    Add(0);
    Transfers[3]->TransferParameters.Reserved2 = Transfers[4]->TransferParameters.Reserved2 = 2;
    SubmitStatus = MP_STATUS_FAILURE;
    Work(Endpoint);
    CheckSent("-1000", "a refused request of another stream");
    SubmitStatus = MP_STATUS_SUCCESS;
    Work(Endpoint);
    CheckSent("-1001", "behind a refused request of another stream");

    /* Only the end of a part, or of the last transfer at the controller, asks for a visit */
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Add(0);
    Work(Endpoint);
    KeRemoveQueueDpc(&Extension->WorkerRequestDpc);
    End(0);
    HOST_CHECK(!KeRemoveQueueDpc(&Extension->WorkerRequestDpc));

    /* Without streams the data would come in the wrong order */
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    AddParts(0, 2);
    Add(0);
    Work(Endpoint);
    CheckSent("1-100", "no streams");
    End(0);
    End(2);
    USBPORT_WorkerThreadHandler(&Fdo);
    CheckSent("---11", "no streams, one part ended");
    End(3);
    End(4);
    HOST_CHECK(PoolBlocks == 1);
}

/* An endpoint that is given up ends its transfers without the miniport and is not started again */
static VOID TestGivenUp(VOID)
{
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Add(0);
    Work(Endpoint);
    Add(0);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
    Calls[0] = 0;
    Mark(0, TRANSFER_FLAG_ABORTED);
    Mark(1, TRANSFER_FLAG_ABORTED);
    Mark(2, TRANSFER_FLAG_ABORTED);
    USBPORT_NukeAllEndpoints(&Fdo);
    Work(Endpoint);
    CHECK_CALLS("", "a nuked endpoint");
    CheckCanceled(0, USBD_STATUS_DEVICE_GONE, "a nuked endpoint");
    CheckCanceled(1, USBD_STATUS_DEVICE_GONE, "a nuked endpoint");
    CheckCanceled(2, USBD_STATUS_DEVICE_GONE, "a nuked endpoint");
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && PoolBlocks == 1 && !Signals && !Endpoint->WorkerLink.Flink);

    /* No frame comes any more: the state change is forced, and the transfers are taken back */
    Start(USB3_FLAGS, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Work(Endpoint);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
    Calls[0] = 0;
    Mark(0, TRANSFER_FLAG_ABORTED);
    InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_ABORTING);
    Work(Endpoint);
    CHECK_CALLS("poll abort0 ", "an endpoint of a removed device");
    CheckCanceled(0, USBD_STATUS_CANCELED, "an endpoint of a removed device");
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_PAUSED && !Signals && !Endpoint->WorkerLink.Flink);

    /* A controller that reports its states finishes the change itself */
    Start(USB_MINIPORT_FLAGS_ASYNC_ENDPOINT_STATE, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Work(Endpoint);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_PAUSED);
    Calls[0] = 0;
    Mark(0, TRANSFER_FLAG_ABORTED);
    InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_ABORTING);
    Work(Endpoint);
    CHECK_CALLS("poll ", "an endpoint that still leaves the schedule");
    CheckCanceled(0, PENDING_STATUS, "an endpoint that still leaves the schedule");
    NextFrame();
    HOST_CHECK(Signals && Endpoint->WorkerLink.Flink);
}

/* The controller is reset by another processor just before the miniport is called */
static ULONG NukeAt;

static VOID NukeOnAcquire(PKSPIN_LOCK Lock)
{
    if (Lock == &Extension->MiniportSpinLock && !NukeAt--)
    {
        AcquireHook = NULL;
        InterlockedOr((PLONG)&Endpoint->Flags, ENDPOINT_FLAG_NUKE);
        Calls[0] = 0;
    }
}

static VOID TestNukedBeforeCall(VOID)
{
    Start(0, USB_ENDPOINT_TYPE_BULK);
    NukeAt = 0;
    AcquireHook = NukeOnAcquire;
    Work(Endpoint);
    HOST_CHECK(!AcquireHook);
    CHECK_CALLS("", "a reset before the poll");

    Start(0, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    NukeAt = 1;
    AcquireHook = NukeOnAcquire;
    Work(Endpoint);
    HOST_CHECK(!AcquireHook);
    CHECK_CALLS("", "a reset before the transfer is sent");
    HOST_CHECK(!Transfers[0]->Flags && StateOf(Endpoint) == USBPORT_ENDPOINT_ACTIVE);

    Start(0, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    Work(Endpoint);
    Mark(0, TRANSFER_FLAG_ABORTED);
    Work(Endpoint);
    NextFrame();
    NukeAt = 1;
    AcquireHook = NukeOnAcquire;
    Work(Endpoint);
    HOST_CHECK(!AcquireHook);
    CHECK_CALLS("", "a reset before the transfer is aborted");
    CheckCanceled(0, USBD_STATUS_DEVICE_GONE, "a reset before the transfer is aborted");
}

static VOID TestClose(ULONG MiniportFlags, const char *Name)
{
    Start(MiniportFlags, USB_ENDPOINT_TYPE_INTERRUPT);
    USBPORT_RemovePipeHandle(&Device, &Pipe);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    Work(Endpoint);
    CHECK_CALLS("remove sof poll ", Name);
    HOST_CHECK(IsListEmpty(&Extension->EndpointClosedList));
    NextFrame();
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_REMOVE);
    Work(Endpoint);
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_CLOSED && Endpoint->LockCounter == -1);
    HOST_CHECK(Extension->EndpointClosedList.Flink == &Endpoint->CloseLink && Extension->EndpointClosedList.Blink == &Endpoint->CloseLink);
    Work(Endpoint);
    HOST_CHECK(CountList(&Extension->EndpointClosedList) == 1);
    CHECK_CALLS("poll ", Name);
    USBPORT_WorkerThreadHandler(&Fdo);
    CHECK_CALLS("close-last ", Name);
    HOST_CHECK(!PoolBlocks && !Buffers && !Extension->PeriodicEndpoints && IsListEmpty(&Extension->EndpointList));
}

static VOID TestLocked(VOID)
{
    Start(0, USB_ENDPOINT_TYPE_BULK);
    Add(0);
    HOST_CHECK(InterlockedIncrement(&Endpoint->LockCounter) == 0);
    Work(Endpoint);
    HOST_CHECK_MSG(Endpoint->LockCounter == 0 && (Endpoint->Flags & ENDPOINT_FLAG_VISIT),
                   "an endpoint in use is visited, or its visit is forgotten");
    CHECK_CALLS("", "an endpoint in use");
    KfRaiseIrql(DISPATCH_LEVEL);
    Signals = 0;
    USBPORT_EndpointWorker(Endpoint, TRUE);
    HOST_CHECK(Endpoint->LockCounter == -1);
    HOST_CHECK_MSG(!Signals && !(Endpoint->Flags & ENDPOINT_FLAG_VISIT), "the visit of the holder does not count");
    KeLowerIrql(PASSIVE_LEVEL);
    CHECK_CALLS("poll submit0 ", "an endpoint its visitor has locked");
}

/* USB 2.0, 11.17.5: the translator keeps an aborted transaction until its hub is asked to forget it */
static VOID TestTranslator(VOID)
{
    static USB2_TT_EXTENSION Tt;
    static USBPORT_DEVICE_HANDLE Hub;

    Start(0, USB_ENDPOINT_TYPE_BULK);
    MiniportStatus = USBPORT_ENDPOINT_TT_BUFFER_DIRTY;
    Work(Endpoint);
    CHECK_CALLS("poll ", "an endpoint without a translator");

    Tt.DeviceAddress = 9;
    Endpoint->TtExtension = &Tt;
    Work(Endpoint);
    HOST_CHECK(Endpoint->LockCounter == -1);
    CHECK_CALLS("poll status0 ", "a translator nobody can clear");
    HOST_CHECK(MiniportStatus == USBPORT_ENDPOINT_RUN);

    InitDevice(&Hub, UsbHighSpeed, 9);
    Device.HubDeviceHandle = &Hub;
    HOST_CHECK(USBPORT_StartTtClear(&Fdo) == STATUS_SUCCESS);
    MiniportStatus = USBPORT_ENDPOINT_TT_BUFFER_DIRTY;
    Add(0);
    Work(Endpoint);
    CHECK_CALLS("poll ", "a translator that is cleared");
    HOST_CHECK_MSG(Endpoint->LockCounter == 0 && HostQueuedWorkItems() == 1 && Hub.DeviceHandleLock == 1 && !Transfers[0]->Flags,
                   "the endpoint is not kept for the clearing: lock %d, %u work items", (int)Endpoint->LockCounter,
                   (unsigned)HostQueuedWorkItems());
}

/* USB 2.0, 11.17: the same for a transfer that is taken back while the translator is at work on it */
static VOID TestAbortBehindTranslator(VOID)
{
    static const struct
    {
        const char *Name;
        UCHAR Type;
        BOOLEAN IsSent, IsFinished, IsAlps, HasHub, IsCleared;
    } Cases[] =
    {
        { "bulk", USB_ENDPOINT_TYPE_BULK, TRUE, FALSE, FALSE, TRUE, TRUE },
        { "control", USB_ENDPOINT_TYPE_CONTROL, TRUE, FALSE, FALSE, TRUE, TRUE },
        { "interrupt", USB_ENDPOINT_TYPE_INTERRUPT, TRUE, FALSE, FALSE, TRUE, FALSE },
        { "not sent", USB_ENDPOINT_TYPE_BULK, FALSE, FALSE, FALSE, TRUE, FALSE },
        { "finished meanwhile", USB_ENDPOINT_TYPE_BULK, TRUE, TRUE, FALSE, TRUE, FALSE },
        { "a device whose translator is left alone", USB_ENDPOINT_TYPE_BULK, TRUE, FALSE, TRUE, TRUE, FALSE },
        { "nobody can clear it", USB_ENDPOINT_TYPE_BULK, TRUE, FALSE, FALSE, FALSE, FALSE },
    };
    static USB2_TT_EXTENSION Tt;
    static USBPORT_DEVICE_HANDLE Hub;
    ULONG i, WorkItems;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        WorkItems = HostQueuedWorkItems();
        Start(0, Cases[i].Type);
        InitDevice(&Hub, UsbHighSpeed, 9);
        Tt.DeviceAddress = 9;
        Endpoint->TtExtension = &Tt;
        Device.HubDeviceHandle = Cases[i].HasHub ? &Hub : NULL;
        if (Cases[i].IsAlps)
        {
            Device.DeviceDescriptor.idVendor = 0x044E;
            Device.DeviceDescriptor.idProduct = 0x3010;
        }
        HOST_CHECK(USBPORT_StartTtClear(&Fdo) == STATUS_SUCCESS);
        Interface.Packet.AbortTransfer = AbortOrComplete;
        CompleteOnAbort = Cases[i].IsFinished;

        Add(0);
        if (Cases[i].IsSent)
            Work(Endpoint);
        Mark(0, TRANSFER_FLAG_ABORTED);
        Add(0);
        Work(Endpoint);
        NextFrame();
        HOST_CHECK(Endpoint->LockCounter == -1 && HostQueuedWorkItems() == WorkItems);
        Calls[0] = 0;
        Work(Endpoint);
        CHECK_CALLS(Cases[i].IsSent ? "poll abort0 activate sof " : "poll activate sof ", Cases[i].Name);
        CheckCanceled(0, Cases[i].IsFinished ? PENDING_STATUS : USBD_STATUS_CANCELED, Cases[i].Name);
        HOST_CHECK_MSG((Endpoint->LockCounter == 0) == Cases[i].IsCleared && HostQueuedWorkItems() == WorkItems + Cases[i].IsCleared &&
                       Hub.DeviceHandleLock == Cases[i].IsCleared, "%s: lock %d, %u work items", Cases[i].Name, (int)Endpoint->LockCounter,
                       (unsigned)(HostQueuedWorkItems() - WorkItems));

        /* The next transfer waits for the translator */
        NextFrame();
        Calls[0] = 0;
        Work(Endpoint);
        CHECK_CALLS(Cases[i].IsCleared ? "" : "poll submit1 ", Cases[i].Name);

        /* It goes on afterwards, and the translator is not cleared again */
        if (Cases[i].IsCleared && Endpoint->LockCounter == 0)
        {
            USBPORT_ReleaseEndpointLock(Endpoint);
            Work(Endpoint);
            CHECK_CALLS("poll submit1 ", Cases[i].Name);
            HOST_CHECK_MSG(Endpoint->LockCounter == -1, "%s: the endpoint waits for the translator again", Cases[i].Name);
        }
        CompleteOnAbort = FALSE;
    }
}

static ULONG RootHubVisits;

VOID NTAPI USBPORT_RootHubEndpointWorker(PUSBPORT_ENDPOINT RootHubEndpoint)
{
    HOST_CHECK(RootHubEndpoint == Endpoint && !IsHeld(&Endpoint->EndpointSpinLock));
    RootHubVisits++;
}

static VOID TestRootHub(VOID)
{
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    Device.IsRootHub = TRUE;
    InitPipe(&Pipe, USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 1, 255);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    TransferCount = 0;
    Work(Endpoint);
    HOST_CHECK(!RootHubVisits);
    Add(0);
    Work(Endpoint);
    HOST_CHECK(RootHubVisits == 1 && Endpoint->LockCounter == -1);
    CHECK_CALLS("", "a root hub");
    InitializeListHead(&Endpoint->TransferList);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    Work(Endpoint);
    HOST_CHECK(StateOf(Endpoint) == USBPORT_ENDPOINT_CLOSED);
}

int main(void)
{
    TestSend();
    TestRefused();
    TestBusy();
    TestAbort();
    TestAbortIso(1000, "an isochronous transfer");
    TestAbortIso(0xFFFFFFFC, "an isochronous transfer when the frame number wraps");
    TestAbortSplit();
    TestStreams();
    TestGivenUp();
    TestNukedBeforeCall();
    TestClose(0, "closing");
    TestClose(USB3_FLAGS, "closing on USB 3");
    TestLocked();
    TestTranslator();
    TestAbortBehindTranslator();
    TestRootHub();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
