/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     USB requests on their way to the controller: queued, started, cancelled, aborted, and taken back when it stops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"
#include "drivers/usb/usbport/streams.c"
#include <pseh/pseh2.h>

#define MAPPED_LENGTH 64
#define NO_IRP 1

typedef struct _REQUEST
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    URB Urb;
    PUSBPORT_TRANSFER Transfer;
    MDL Mdl;
} REQUEST;

static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static PUSBPORT_ENDPOINT Endpoint;
static USBPORT_IRP_TABLE ActiveTable, PendingTable;
static REQUEST Requests[8];
static NTSTATUS MapStatus;
static VOID (*CompletionHook)(ULONG Number);
static _Thread_local BOOLEAN IsSecond;
static volatile LONG FirstReady, SecondDone, Faulted;

static ULONG NumberOf(PIRP Irp)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Requests) && Irp != &Requests[i].Irp; i++)
        ;
    if (i == RTL_NUMBER_OF(Requests))
        HostFail("unknown request %p completed", (void *)Irp);
    return i;
}

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    ULONG Number = NumberOf(Irp);

    HOST_CHECK_MSG(!HeldCount, "request %u was completed with a spin lock held", (unsigned)Number);
    HOST_CHECK_MSG(!Irp->CancelRoutine, "request %u was completed with a cancel routine", (unsigned)Number);
    HOST_CHECK(!Irp->IoStatus.Information && !PriorityBoost);
    Record("done%u ", (unsigned)Number);
    if (CompletionHook)
        CompletionHook(Number);
}

VOID NTAPI USBPORT_DetachDumpEndpoint(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_ENDPOINT DumpEndpoint)
{
}

static NTSTATUS NTAPI AllocateChannel(PDMA_ADAPTER DmaAdapter, PDEVICE_OBJECT DeviceObject, ULONG Registers, PDRIVER_CONTROL Routine,
                                      PVOID Context)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Requests) && Requests[i].Transfer != Context; i++)
        ;
    Record("map%u ", (unsigned)i);
    return MapStatus;
}

static VOID Start(UCHAR Type, UCHAR Address)
{
    StartController(0, TOTAL_USB11_BUS_BANDWIDTH);
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&Pipe, Type, Address, 64, 1);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    memset(&ActiveTable, 0, sizeof(ActiveTable));
    memset(&PendingTable, 0, sizeof(PendingTable));
    memset(Requests, 0, sizeof(Requests));
    Extension->ActiveIrpTable = &ActiveTable;
    Extension->PendingIrpTable = &PendingTable;
    AdapterOperations.AllocateAdapterChannel = AllocateChannel;
    RootHub.CommonExtension.IsPDO = TRUE;
    RootHub.FdoDevice = &Fdo;
    MapStatus = STATUS_SUCCESS;
    CompletionHook = NULL;
    FirstReady = SecondDone = Faulted = 0;
}

static VOID StartBulk(VOID)
{
    Start(USB_ENDPOINT_TYPE_BULK, 0x81);
}

static VOID Prepare(ULONG Number, ULONG Length, ULONG Flags)
{
    REQUEST *Request = &Requests[Number];
    PUSBPORT_TRANSFER Transfer;

    Transfer = USBPORT_AllocPoolWithTagDbg(NonPagedPool, sizeof(*Transfer) + sizeof(USBPORT_MINIPORT_TRANSFER_HEADER) + MINIPORT_TRANSFER_SIZE,
                                           USB_PORT_TAG, __FILE__, __LINE__);
    memset(Transfer, 0, sizeof(*Transfer));
    memset(Request, 0, sizeof(*Request));
    Request->Transfer = Transfer;
    Transfer->PortTransferLength = sizeof(*Transfer);
    USBPORT_InitializeMiniportTransfer(Transfer);
    KeInitializeSpinLock(&Transfer->TransferSpinLock);
    InitializeListHead(&Transfer->SplitTransfersList);
    Transfer->TransferParameters.TransferCounter = Number;
    Transfer->Endpoint = Endpoint;
    Transfer->FdoDevice = &Fdo;
    Transfer->Urb = &Request->Urb;
    Transfer->Irp = Flags & NO_IRP ? NULL : &Request->Irp;
    Request->Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Request->Urb.UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    Request->Urb.UrbControlTransfer.TransferBufferLength = Length;
    Request->Urb.UrbControlTransfer.TransferBufferMDL = Length ? &Request->Mdl : NULL;
    Request->Urb.UrbControlTransfer.hca.Reserved8[0] = Transfer;
    Request->Irp.StackCount = 1;
    Request->Irp.CurrentLocation = 1;
    Request->Irp.Tail.Overlay.CurrentStackLocation = Request->Stack;
    Request->Irp.IoStatus.Information = 7;
    Request->Stack[0].DeviceObject = &RootHubPdo;
    Request->Stack[0].Parameters.Others.Argument1 = &Request->Urb;
}

static ULONG SubmitDepth;

static VOID Submit(ULONG Number)
{
    LONG Before = InterlockedIncrement(&Device.DeviceHandleLock);

    SubmitDepth++;
    USBPORT_QueueTransferUrb(&Requests[Number].Urb);
    if (!--SubmitDepth && !ReleaseHook)
        HOST_CHECK_MSG(Device.DeviceHandleLock >= Before - 1 && !Endpoint->FlushPendingLock && !Endpoint->TimeoutPin,
                       "queueing request %u left the holds at %d, %d and %d", (unsigned)Number, (int)Device.DeviceHandleLock,
                       (int)Endpoint->FlushPendingLock, (int)Endpoint->TimeoutPin);
}

static VOID Queue(ULONG Number, ULONG Length, ULONG Flags)
{
    Prepare(Number, Length, Flags);
    Submit(Number);
}

/* The controller is through with a transfer */
static VOID Finish(ULONG Number, USBD_STATUS Status)
{
    PUSBPORT_ENDPOINT Owner = Requests[Number].Transfer->Endpoint;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Owner->EndpointSpinLock, &OldIrql);
    USBPORT_QueueDoneTransfer(Requests[Number].Transfer, Status, TRUE);
    KeReleaseSpinLock(&Owner->EndpointSpinLock, OldIrql);
    KeRemoveQueueDpc(&Extension->TransferFlushDpc);
    USBPORT_FlushDoneTransfers(&Fdo);
}

static VOID CheckEnded(ULONG Number, USBD_STATUS UrbStatus, NTSTATUS IrpStatus, const char *Name)
{
    HOST_CHECK_MSG(Requests[Number].Urb.UrbHeader.Status == UrbStatus && Requests[Number].Irp.IoStatus.Status == IrpStatus,
                   "%s: request %u ended with 0x%x and 0x%x", Name, (unsigned)Number, (unsigned)Requests[Number].Urb.UrbHeader.Status,
                   (unsigned)Requests[Number].Irp.IoStatus.Status);
}

static VOID CheckLists(ULONG Pending, ULONG Mapping, ULONG Active, const char *Name)
{
    ULONG i, PendingIrps = 0, ActiveIrps = 0;
    PLIST_ENTRY Entry;

    HOST_CHECK_MSG(CountList(&Endpoint->PendingTransferList) == Pending && CountList(&Endpoint->MappingTransferList) == Mapping &&
                   CountList(&Endpoint->TransferList) == Active && IsListEmpty(&Endpoint->CancelList),
                   "%s: %u pending, %u mapping, %u active", Name, (unsigned)CountList(&Endpoint->PendingTransferList),
                   (unsigned)CountList(&Endpoint->MappingTransferList), (unsigned)CountList(&Endpoint->TransferList));
    for (i = 0; i < RTL_NUMBER_OF(ActiveTable.irp); i++)
    {
        PendingIrps += PendingTable.irp[i] != NULL;
        ActiveIrps += ActiveTable.irp[i] != NULL;
    }
    for (Entry = Endpoint->PendingTransferList.Flink; Entry != &Endpoint->PendingTransferList; Entry = Entry->Flink)
        PendingIrps += !CONTAINING_RECORD(Entry, USBPORT_TRANSFER, TransferLink)->Irp;
    HOST_CHECK_MSG(PendingIrps == Pending && ActiveIrps == Mapping + Active, "%s: %u pending and %u active requests in the tables", Name,
                   (unsigned)PendingIrps, (unsigned)ActiveIrps);
}

/* A frame ends the change of the state that a visit began */
static VOID Settle(VOID)
{
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        USBPORT_WorkerThreadHandler(&Fdo);
        NextFrame();
    }
    USBPORT_WorkerThreadHandler(&Fdo);
}

static BOOLEAN Contains(const char *Call)
{
    return strstr(Calls, Call) != NULL;
}

static VOID TestParameters(VOID)
{
    static const UCHAR Setup[8] = { 0x80, 6, 0, 1, 0, 0, 18, 0 };
    PUSBPORT_TRANSFER Transfer;

    Start(USB_ENDPOINT_TYPE_CONTROL, 0);
    Extension->PendingTransfersStopped = TRUE;
    Endpoint->Flags |= ENDPOINT_FLAG_QUEUENE_EMPTY;
    Prepare(0, 18, 0);
    Transfer = Requests[0].Transfer;
    memcpy(Requests[0].Urb.UrbControlTransfer.SetupPacket, Setup, sizeof(Setup));
    Requests[0].Urb.UrbControlTransfer.TransferFlags = USBD_DEFAULT_PIPE_TRANSFER | USBD_TRANSFER_DIRECTION_IN;
    Transfer->TimeOut = 50;
    HostSetInterruptTime(1000);
    Submit(0);
    CheckLists(1, 0, 0, "a control request");
    HOST_CHECK(Requests[0].Urb.UrbHeader.Function == URB_FUNCTION_CONTROL_TRANSFER && Requests[0].Urb.UrbHeader.Status == USBD_STATUS_PENDING);
    HOST_CHECK(Transfer->Direction == USBPORT_DMA_DIRECTION_FROM_DEVICE && Transfer->TransferBufferMDL == &Requests[0].Mdl);
    HOST_CHECK(Transfer->TransferParameters.TransferBufferLength == 18 && !Requests[0].Urb.UrbControlTransfer.TransferBufferLength);
    HOST_CHECK(Transfer->TransferParameters.TransferFlags == (USBD_DEFAULT_PIPE_TRANSFER | USBD_TRANSFER_DIRECTION_IN));
    HOST_CHECK(!memcmp(&Transfer->TransferParameters.SetupPacket, Setup, sizeof(Setup)));
    HOST_CHECK_MSG(Transfer->Time.QuadPart == 1000 + 50 * 10000, "the deadline is %lld", (long long)Transfer->Time.QuadPart);
    HOST_CHECK(!(Endpoint->Flags & ENDPOINT_FLAG_QUEUENE_EMPTY) && !Device.DeviceHandleLock);
    HOST_CHECK(Requests[0].Irp.IoStatus.Status == STATUS_PENDING && (Requests[0].Stack[0].Control & SL_PENDING_RETURNED));

    StartBulk();
    Extension->PendingTransfersStopped = TRUE;
    Prepare(0, 18, 0);
    Requests[0].Transfer->Time.QuadPart = 77;
    Requests[0].Transfer->TimeOut = 50;
    memcpy(Requests[0].Urb.UrbControlTransfer.SetupPacket, Setup, sizeof(Setup));
    Submit(0);
    Transfer = Requests[0].Transfer;
    HOST_CHECK(Requests[0].Urb.UrbHeader.Function == URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER);
    HOST_CHECK(Transfer->Direction == USBPORT_DMA_DIRECTION_TO_DEVICE && Transfer->Time.QuadPart == 77);
    HOST_CHECK(!Transfer->TransferParameters.SetupPacket.bRequest);
}

static VOID TestStart(VOID)
{
    StartBulk();
    Queue(0, 0, 0);
    CHECK_CALLS("poll submit0 poll ", "the first request");
    CheckLists(0, 0, 1, "the first request");
    HOST_CHECK(Requests[0].Irp.CancelRoutine != NULL);

    /* One that was not sent yet is enough */
    Queue(1, 0, 0);
    Queue(2, 0, NO_IRP);
    Queue(3, 0, 0);
    HOST_CHECK(!Contains("submit") && !Contains("done"));
    CheckLists(2, 0, 2, "requests behind one that was not sent");
    Calls[0] = 0;

    Finish(0, USBD_STATUS_SUCCESS);
    CheckEnded(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, "a finished request");
    Settle();
    HOST_CHECK_MSG(Contains("done0") && Contains("submit1") && !Contains("submit2"), "after the first one: \"%s\"", Calls);
    Calls[0] = 0;
    Finish(1, USBD_STATUS_SUCCESS);
    Settle();
    HOST_CHECK_MSG(Contains("done1") && Contains("submit2") && !Contains("submit3"), "after the second one: \"%s\"", Calls);
    Calls[0] = 0;
    Finish(2, USBD_STATUS_SUCCESS);
    Settle();
    HOST_CHECK_MSG(!Contains("done") && Contains("submit3") && Requests[2].Urb.UrbHeader.Status == USBD_STATUS_SUCCESS,
                   "after the third one: \"%s\"", Calls);
    Finish(3, USBD_STATUS_SUCCESS);
    CheckLists(0, 0, 0, "all requests ended");
    HOST_CHECK(!Device.DeviceHandleLock);
}

static VOID TestHeld(VOID)
{
    StartBulk();
    Extension->Flags |= USBPORT_FLAG_HC_SUSPEND;
    Queue(0, 0, 0);
    CHECK_CALLS("", "a suspended controller");
    CheckLists(1, 0, 0, "a suspended controller");
    Extension->Flags &= ~USBPORT_FLAG_HC_SUSPEND;
    Extension->PendingTransfersStopped = TRUE;
    USBPORT_FlushAllEndpoints(&Fdo);
    CHECK_CALLS("poll ", "a controller that is being stopped");
    CheckLists(1, 0, 0, "a controller that is being stopped");
    Extension->PendingTransfersStopped = FALSE;
    USBPORT_FlushAllEndpoints(&Fdo);
    CHECK_CALLS("poll submit0 poll ", "a controller that runs again");
    CheckLists(0, 0, 1, "a controller that runs again");
    USBPORT_FlushAllEndpoints(&Fdo);
    CHECK_CALLS("", "endpoints without a pending request");

    StartBulk();
    Endpoint->Flags |= ENDPOINT_FLAG_NUKE;
    Queue(0, 0, 0);
    CheckEnded(0, USBD_STATUS_DEVICE_GONE, USBPORT_USBDStatusToNtStatus(NULL, USBD_STATUS_DEVICE_GONE), "an endpoint of a lost controller");
    CheckLists(0, 0, 0, "an endpoint of a lost controller");
}

static VOID TestMapping(VOID)
{
    StartBulk();
    HOST_CHECK(Endpoint->Flags & ENDPOINT_FLAG_DMA_TYPE);
    Queue(0, MAPPED_LENGTH, 0);
    Queue(1, MAPPED_LENGTH, 0);
    HOST_CHECK_MSG(Contains("map0") && !Contains("map1") && !Contains("submit"), "mapping two requests: \"%s\"", Calls);
    CheckLists(0, 2, 0, "requests that are mapped");
    HOST_CHECK_MSG(Device.DeviceHandleLock == 2, "two requests that are mapped hold the device %d times", (int)Device.DeviceHandleLock);
    HOST_CHECK(!(Requests[0].Transfer->Flags & TRANSFER_FLAG_MAP_QUEUED) && (Requests[1].Transfer->Flags & TRANSFER_FLAG_MAP_QUEUED));
    Calls[0] = 0;

    /* The second one waits for its turn, the first one ends when it is mapped */
    HOST_CHECK(IoCancelIrp(&Requests[1].Irp));
    HOST_CHECK(Contains("done1") && Device.DeviceHandleLock == 1 && IsListEmpty(&Extension->MapTransferList));
    CheckEnded(1, USBD_STATUS_CANCELED, STATUS_CANCELLED, "a request that waits for its mapping");
    CheckLists(0, 1, 0, "a request that waits for its mapping");
    Calls[0] = 0;
    HOST_CHECK(IoCancelIrp(&Requests[0].Irp));
    HOST_CHECK(!Contains("done") && (Requests[0].Transfer->Flags & TRANSFER_FLAG_CANCELED));
    CheckLists(0, 1, 0, "a request that is mapped right now");

    StartBulk();
    MapStatus = STATUS_INSUFFICIENT_RESOURCES;
    Queue(0, MAPPED_LENGTH, 0);
    USBPORT_FlushDoneTransfers(&Fdo);
    CheckEnded(0, USBD_STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES, "a request that cannot be mapped");
    CheckLists(0, 0, 0, "a request that cannot be mapped");
    HOST_CHECK(!Device.DeviceHandleLock);
}

static VOID TestCancel(VOID)
{
    USBPORT_TRANSFER Parts[2];
    ULONG i;

    StartBulk();
    Prepare(0, 0, 0);
    Requests[0].Irp.Cancel = TRUE;
    Submit(0);
    HOST_CHECK(Contains("done0") && !Contains("submit"));
    CheckEnded(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, "a request that came cancelled");
    CheckLists(0, 0, 0, "a request that came cancelled");

    StartBulk();
    Extension->PendingTransfersStopped = TRUE;
    Queue(0, 0, 0);
    Queue(1, 0, 0);
    Calls[0] = 0;
    HOST_CHECK(IoCancelIrp(&Requests[0].Irp));
    CHECK_CALLS("done0 ", "a pending request");
    CheckEnded(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, "a pending request");
    CheckLists(1, 0, 0, "a pending request");

    StartBulk();
    Queue(0, 0, 0);
    Queue(1, 0, 0);
    Calls[0] = 0;
    HOST_CHECK(IoCancelIrp(&Requests[1].Irp));
    CHECK_CALLS("done1 ", "a started request that was not sent");
    CheckEnded(1, USBD_STATUS_CANCELED, STATUS_CANCELLED, "a started request that was not sent");
    HOST_CHECK(IoCancelIrp(&Requests[0].Irp));
    HOST_CHECK_MSG(!Contains("done0"), "a sent request was completed while the controller has it");
    CheckLists(0, 0, 1, "a request that was sent");
    HOST_CHECK(!Endpoint->TimeoutPin);
    Settle();
    HOST_CHECK_MSG(Contains("pause ") && Contains("abort0 done0 "), "a sent request: \"%s\"", Calls);
    CheckEnded(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, "a request that was sent");
    CheckLists(0, 0, 0, "a request that was sent");

    /* The controller was faster */
    StartBulk();
    Queue(0, 0, 0);
    Requests[0].Transfer->Flags |= TRANSFER_FLAG_COMPLETED;
    Calls[0] = 0;
    HOST_CHECK(IoCancelIrp(&Requests[0].Irp));
    CHECK_CALLS("", "a completed request");
    CheckLists(0, 0, 1, "a completed request");

    /* The parts are cancelled with their request */
    StartBulk();
    Queue(0, 0, 0);
    memset(Parts, 0, sizeof(Parts));
    for (i = 0; i < RTL_NUMBER_OF(Parts); i++)
        InsertTailList(&Requests[0].Transfer->SplitTransfersList, &Parts[i].SplitLink);
    Requests[0].Transfer->Flags = TRANSFER_FLAG_PARENT;
    Calls[0] = 0;
    HOST_CHECK(IoCancelIrp(&Requests[0].Irp));
    HOST_CHECK(Parts[0].Flags == TRANSFER_FLAG_CANCELED && Parts[1].Flags == TRANSFER_FLAG_CANCELED && !Contains("done"));
    CheckLists(0, 0, 1, "a request in parts");
}

/* The cancel routine of the first request is on its way, its caller was interrupted by the one who starts the pending ones */
static VOID TestCancelBegun(ULONG Flags, const char *Name)
{
    PDRIVER_CANCEL Routine;
    KIRQL OldIrql;

    StartBulk();
    Extension->PendingTransfersStopped = TRUE;
    Queue(0, 0, 0);
    Queue(1, 0, Flags);
    Extension->PendingTransfersStopped = FALSE;
    Calls[0] = 0;

    Routine = IoSetCancelRoutine(&Requests[0].Irp, NULL);
    Requests[0].Irp.Cancel = TRUE;
    USBPORT_FlushPendingTransfers(Endpoint);
    IoAcquireCancelSpinLock(&OldIrql);
    Requests[0].Irp.CancelIrql = OldIrql;
    Routine(&RootHubPdo, &Requests[0].Irp);
    CheckEnded(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, Name);
    HOST_CHECK_MSG(Contains("done0") && Contains("submit1"), "%s: the next request is not started, \"%s\"", Name, Calls);
    HOST_CHECK(IsListEmpty(&Endpoint->PendingTransferList) && !Endpoint->FlushPendingLock);
}

/* The controller ends the request between the two locks of the cancel routine, and its memory goes back to the client */
static VOID EndBeforeCancel(PKSPIN_LOCK Lock)
{
    if (Lock != &Extension->FlushTransferSpinLock)
        return;
    AcquireHook = NULL;
    Finish(0, USBD_STATUS_SUCCESS);
    CheckEnded(0, USBD_STATUS_SUCCESS, STATUS_SUCCESS, "a request that ends while its cancel begins");
    memset(&Requests[0], 0xA5, sizeof(Requests[0]));
}

static VOID CancelTaken(PKSPIN_LOCK Lock)
{
    if (Lock != &Extension->FlushPendingTransferSpinLock || Endpoint->FlushPendingLock != 2)
        return;
    ReleaseHook = NULL;
    HOST_CHECK(!IoCancelIrp(&Requests[0].Irp));
}

static VOID TestCancelMeetsOther(VOID)
{
    StartBulk();
    Queue(0, 0, 0);
    Calls[0] = 0;
    AcquireHook = EndBeforeCancel;
    HOST_CHECK(IoCancelIrp(&Requests[0].Irp));
    HOST_CHECK_MSG(!AcquireHook && !strcmp(Calls, "done0 "), "a request that ends while its cancel begins: \"%s\"", Calls);
    CheckLists(0, 0, 0, "a request that ends while its cancel begins");

    StartBulk();
    Prepare(0, 0, 0);
    ReleaseHook = CancelTaken;
    Submit(0);
    HOST_CHECK_MSG(!ReleaseHook && Contains("done0 ") && !Contains("submit"), "a cancel while the request is started: \"%s\"", Calls);
    CheckEnded(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, "a cancel while the request is started");
    CheckLists(0, 0, 0, "a cancel while the request is started");
}

static VOID SendNext(ULONG Number)
{
    CompletionHook = NULL;
    Queue(1, 0, 0);
}

/* A client sends the next request while the last one is still being ended by the one who holds the list */
static VOID TestQueueWhileFlushing(VOID)
{
    StartBulk();
    Prepare(0, 0, 0);
    Endpoint->Flags |= ENDPOINT_FLAG_NUKE;
    CompletionHook = SendNext;
    Submit(0);
    HOST_CHECK_MSG(Contains("done0") && Contains("done1"), "a request that was sent from a completion: \"%s\"", Calls);
    CheckLists(0, 0, 0, "a request that was sent from a completion");
    HOST_CHECK(!Endpoint->FlushPendingLock);
}

static VOID TestCancelList(VOID)
{
    static const struct
    {
        const char *Name;
        ULONG EndpointFlags;
        ULONG Flags;
        USBD_STATUS Status;
    } Cases[] =
    {
        { "cancelled", 0, TRANSFER_FLAG_CANCELED, USBD_STATUS_CANCELED },
        { "aborted", 0, TRANSFER_FLAG_ABORTED, USBD_STATUS_CANCELED },
        { "late", 0, TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_TIMED_OUT, USBD_STATUS_TIMEOUT },
        { "device gone", 0, TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_DEVICE_GONE | TRANSFER_FLAG_TIMED_OUT, USBD_STATUS_DEVICE_GONE },
        { "controller lost", ENDPOINT_FLAG_NUKE, TRANSFER_FLAG_TIMED_OUT, USBD_STATUS_DEVICE_GONE },
    };
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        StartBulk();
        Queue(0, 0, 0);
        Queue(1, 0, 0);
        Calls[0] = 0;
        for (j = 0; j < 2; j++)
        {
            RemoveEntryList(&Requests[j].Transfer->TransferLink);
            InsertTailList(&Endpoint->CancelList, &Requests[j].Transfer->TransferLink);
            Requests[j].Transfer->Flags |= Cases[i].Flags;
        }
        Endpoint->Flags |= Cases[i].EndpointFlags;
        USBPORT_FlushCancelList(Endpoint);
        CHECK_CALLS("done0 done1 ", Cases[i].Name);
        CheckEnded(0, Cases[i].Status, USBPORT_USBDStatusToNtStatus(NULL, Cases[i].Status), Cases[i].Name);
        CheckEnded(1, Cases[i].Status, USBPORT_USBDStatusToNtStatus(NULL, Cases[i].Status), Cases[i].Name);
        CheckLists(0, 0, 0, Cases[i].Name);
    }
}

static VOID Abort(ULONG Number)
{
    REQUEST *Request = &Requests[Number];

    memset(Request, 0, sizeof(*Request));
    Request->Irp.StackCount = 1;
    Request->Irp.CurrentLocation = 1;
    Request->Irp.Tail.Overlay.CurrentStackLocation = Request->Stack;
    Request->Irp.IoStatus.Information = 7;
    Request->Stack[0].Parameters.Others.Argument1 = &Request->Urb;
    Request->Urb.UrbHeader.UsbdDeviceHandle = &Device;
    InterlockedIncrement(&Device.DeviceHandleLock);
    USBPORT_AbortEndpoint(&Fdo, Endpoint, &Request->Irp);
    HOST_CHECK(!Endpoint->TimeoutPin && KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static VOID TestAbort(VOID)
{
    StartBulk();
    Abort(5);
    CHECK_CALLS("sof poll done5 ", "abort without a request");
    CheckEnded(5, USBD_STATUS_SUCCESS, STATUS_SUCCESS, "abort without a request");
    HOST_CHECK(!Device.DeviceHandleLock && IsListEmpty(&Endpoint->AbortList));

    /* Sent, started and pending */
    StartBulk();
    Queue(0, 0, 0);
    Queue(1, 0, 0);
    Queue(2, 0, 0);
    Calls[0] = 0;
    Abort(5);
    HOST_CHECK_MSG(!Contains("done5") && !Contains("done0") && Device.DeviceHandleLock == 1, "abort of a sent request: \"%s\"", Calls);
    Settle();
    HOST_CHECK_MSG(Contains("abort0 ") && Contains("done0 ") && Contains("done1 ") && Contains("done2 ") && Contains("done5 ") &&
                   !Contains("submit") && strstr(Calls, "done5 ") > strstr(Calls, "done0 ") && strstr(Calls, "done5 ") > strstr(Calls, "done1 "),
                   "abort of three requests: \"%s\"", Calls);
    CheckEnded(0, USBD_STATUS_CANCELED, STATUS_CANCELLED, "abort of a sent request");
    CheckEnded(1, USBD_STATUS_CANCELED, STATUS_CANCELLED, "abort of a started request");
    CheckEnded(2, USBD_STATUS_CANCELED, STATUS_CANCELLED, "abort of a pending request");
    CheckLists(0, 0, 0, "abort");
    HOST_CHECK(!Device.DeviceHandleLock);

    /* A pending one that cannot be started holds the abort up */
    StartBulk();
    Extension->Flags |= USBPORT_FLAG_HC_SUSPEND;
    Queue(0, 0, 0);
    Abort(5);
    Settle();
    HOST_CHECK_MSG(!Contains("done"), "abort of a pending request while the controller is suspended: \"%s\"", Calls);
    Calls[0] = 0;
    Extension->Flags &= ~USBPORT_FLAG_HC_SUSPEND;
    USBPORT_FlushAllEndpoints(&Fdo);
    HOST_CHECK_MSG(Contains("done0 done5 ") && !Contains("submit"), "abort after the controller was resumed: \"%s\"", Calls);

    /* A finished one does not hold the abort up */
    StartBulk();
    Queue(0, 0, 0);
    Requests[0].Transfer->Flags |= TRANSFER_FLAG_COMPLETED;
    Calls[0] = 0;
    Abort(5);
    Abort(6);
    HOST_CHECK_MSG(Contains("done5 ") && Contains("done6 ") && !(Requests[0].Transfer->Flags & TRANSFER_FLAG_ABORTED),
                   "abort behind a finished request: \"%s\"", Calls);

    /* One that is being mapped does */
    StartBulk();
    Queue(0, MAPPED_LENGTH, 0);
    Calls[0] = 0;
    Endpoint->Flags |= ENDPOINT_FLAG_ABORTING;
    Abort(5);
    Settle();
    HOST_CHECK_MSG(!Contains("done"), "abort of a request that is being mapped: \"%s\"", Calls);
    HOST_CHECK((Requests[0].Transfer->Flags & (TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_DEVICE_GONE)) ==
               (TRANSFER_FLAG_ABORTED | TRANSFER_FLAG_DEVICE_GONE));
    Calls[0] = 0;
    RemoveEntryList(&Requests[0].Transfer->MappingLink);
    InsertTailList(&Endpoint->CancelList, &Requests[0].Transfer->TransferLink);
    USBPORT_FlushCancelList(Endpoint);
    CHECK_CALLS("done0 done5 ", "abort of a request that was mapped");
    CheckEnded(0, USBD_STATUS_DEVICE_GONE, USBPORT_USBDStatusToNtStatus(NULL, USBD_STATUS_DEVICE_GONE), "abort of a request that was mapped");
}

static VOID WorkInWait(VOID)
{
    USBPORT_WorkerThreadHandler(&Fdo);
    NextFrame();
}

static VOID FinishMappingInWait(VOID)
{
    WorkInWait();
    if (Waits != 3)
        return;
    RemoveEntryList(&Requests[0].Transfer->MappingLink);
    InsertTailList(&Endpoint->CancelList, &Requests[0].Transfer->TransferLink);
    USBPORT_FlushCancelList(Endpoint);
}

static VOID EndForeignStart(VOID)
{
    Endpoint->FlushPendingLock = 0;
}

static VOID TestFlushController(VOID)
{
    StartBulk();
    USBPORT_FlushController(&Fdo);
    HOST_CHECK(!Waits && Endpoint->LockCounter == -1);

    StartBulk();
    Queue(0, 0, 0);
    Queue(1, 0, 0);
    Queue(2, 0, 0);
    Extension->PendingTransfersStopped = TRUE;
    WaitHook = WorkInWait;
    USBPORT_FlushController(&Fdo);
    HOST_CHECK_MSG(Waits && Contains("done0 ") && Contains("done1 ") && !Contains("done2 "), "%u waits, \"%s\"", (unsigned)Waits, Calls);
    CheckLists(1, 0, 0, "a stopped controller");
    HOST_CHECK(Endpoint->LockCounter == -1);

    StartBulk();
    Queue(0, MAPPED_LENGTH, 0);
    Extension->PendingTransfersStopped = TRUE;
    Waits = 0;
    WaitHook = FinishMappingInWait;
    USBPORT_FlushController(&Fdo);
    HOST_CHECK_MSG(Waits == 3 && Contains("done0 "), "%u waits for a request that is being mapped", (unsigned)Waits);
    CheckLists(0, 0, 0, "a request that was being mapped");

    /* Somebody else is starting a request that is on no list */
    StartBulk();
    Extension->PendingTransfersStopped = TRUE;
    Endpoint->FlushPendingLock = 2;
    HOST_CHECK(IsListEmpty(&Endpoint->TransferList));
    Waits = 0;
    WaitHook = EndForeignStart;
    USBPORT_FlushController(&Fdo);
    HOST_CHECK_MSG(Waits == 1, "%u waits for a request that somebody else starts", (unsigned)Waits);
}

static VOID Set(volatile LONG *Flag)
{
    __atomic_store_n(Flag, 1, __ATOMIC_SEQ_CST);
}

static BOOLEAN IsSet(volatile LONG *Flag)
{
    return __atomic_load_n(Flag, __ATOMIC_SEQ_CST) != 0;
}

/*
 * The second processor ends the request, the client learns that and closes the pipe, and the worker thread deletes the
 * endpoint
 */
static void *CloseAndDelete(void *IsFinished)
{
    IsSecond = TRUE;
    while (!IsSet(&FirstReady))
        sched_yield();
    if (IsFinished)
        Finish(0, USBD_STATUS_SUCCESS);
    USBPORT_InvalidateEndpointHandler(&Fdo, Endpoint, INVALIDATE_ENDPOINT_ONLY);
    USBPORT_WorkerThreadHandler(&Fdo);
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(Contains("done0 "), "the request has not ended before the pipe is closed");
    USBPORT_ClosePipe(&Device, &Fdo, &Pipe);
    NextFrame();
    USBPORT_WorkerThreadHandler(&Fdo);
    USBPORT_WorkerThreadHandler(&Fdo);
    Set(&SecondDone);
    return NULL;
}

static ULONG StopAt;
static PKSPIN_LOCK StopLock;
static const char *StopAfter;

static VOID LetSecondDelete(PKSPIN_LOCK Lock)
{
    if (IsSecond || Lock != StopLock || (StopAfter && !Contains(StopAfter)) || StopAt-- != 0)
        return;
    Set(&FirstReady);
    while (!IsSet(&SecondDone))
        sched_yield();
}

static VOID CancelFirst(VOID)
{
    IoCancelIrp(&Requests[0].Irp);
}

static VOID SubmitFirst(VOID)
{
    Submit(0);
}

static VOID RunAgainstClose(VOID (*Action)(VOID), BOOLEAN IsFinished, PKSPIN_LOCK Lock, const char *After, ULONG Stop, const char *Name)
{
    pthread_t Second;

    StopLock = Lock;
    StopAfter = After;
    StopAt = Stop;
    ReleaseHook = LetSecondDelete;
    pthread_create(&Second, NULL, CloseAndDelete, IsFinished ? &Second : NULL);
    _SEH2_TRY
    {
        Action();
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Set(&Faulted);
    }
    _SEH2_END;
    HOST_CHECK_MSG(IsSet(&FirstReady), "%s: the second processor had no chance", Name);
    Set(&FirstReady);
    pthread_join(Second, NULL);
    ReleaseHook = NULL;
    HOST_CHECK_MSG(!IsSet(&Faulted), "%s: the endpoint is used after it was deleted", Name);
    if (IsSet(&Faulted))
    {
        /* The locks of the call that faulted stay held */
        HeldCount = 0;
        KeLowerIrql(PASSIVE_LEVEL);
        return;
    }
    USBPORT_WorkerThreadHandler(&Fdo);
    USBPORT_WorkerThreadHandler(&Fdo);
    HOST_CHECK_MSG(IsListEmpty(&Extension->EndpointList) && !PoolBlocks && !Device.DeviceHandleLock,
                   "%s: the endpoint was never deleted, %u blocks", Name, (unsigned)PoolBlocks);
}

static VOID TestClose(VOID)
{
    StartBulk();
    Queue(0, 0, 0);
    RunAgainstClose(CancelFirst, FALSE, &Extension->FlushTransferSpinLock, NULL, 0, "cancel of a request that was sent");

    StartBulk();
    Prepare(0, 0, 0);
    SubmitStatus = MP_STATUS_BUSY;
    Submit(0);
    Calls[0] = 0;
    RunAgainstClose(CancelFirst, FALSE, &Extension->FlushTransferSpinLock, "done0 ", 0, "cancel of a request that was not sent");

    StartBulk();
    Prepare(0, 0, 0);
    RunAgainstClose(SubmitFirst, TRUE, &Extension->FlushPendingTransferSpinLock, "submit0 ", 0, "a request that ends while it is queued");
}

int main(void)
{
    TestParameters();
    TestStart();
    TestHeld();
    TestMapping();
    TestCancel();
    TestCancelBegun(0, "a cancel that has begun, before another request");
    TestCancelBegun(NO_IRP, "a cancel that has begun, before a transfer without a request");
    TestCancelMeetsOther();
    TestQueueWhileFlushing();
    TestCancelList();
    TestAbort();
    TestFlushController();
    TestClose();
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
