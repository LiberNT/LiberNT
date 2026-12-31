/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A USB request that the controller is through with: its buffer, its status, its memory, and the order of the ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define LENGTH 6000
#define PAGES 3
#define FILL 0x5A

typedef struct _REQUEST
{
    IRP Irp;
    IO_STACK_LOCATION Stack[2];
    URB Urb;
    MDL Mdl;
    PFN_NUMBER Pages[PAGES];
    KEVENT Event;
    BOOLEAN IsBounced, IsEnded;
} REQUEST;

enum { WithIrp = 1, WithEvent = 2, OwnMdl = 4, HighMemory = 8, IsRead = 16 };

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_ENDPOINT Endpoint;
static USBPORT_IRP_TABLE ActiveTable, PendingTable;
static REQUEST *Requests[48];
static UCHAR Memory[PAGES * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static PUCHAR const Buffer = Memory + 100;
static PUSBPORT_TRANSFER_PARAMETERS Sent[48];
static PUSBPORT_SCATTER_GATHER_LIST SentList;
static ULONG SentCount, BaseBlocks, FlushLength, FlushWrite, FreedRegisters, FreedMdls;
static PMDL FlushMdl, OwnedMdl;
static PVOID FlushVa;
static VOID (*EndHook)(ULONG Number);

/* Everything that belongs to the client is freed when the request ends, so what the test wants to see is kept here */
static struct
{
    ULONG Count, Length, UsbdFlags, FreedMdls, Buffers;
    USBD_STATUS Status;
    NTSTATUS IrpStatus;
    PVOID Buffer, Mdl;
    UCHAR Data[LENGTH + 1];
} End;

static VOID Ended(REQUEST *Request)
{
    ULONG Number;

    for (Number = 0; Requests[Number] != Request; Number++)
        ;
    HOST_CHECK_MSG(!HeldCount && !Request->IsEnded, "request %u ended with a lock held, or twice", Number);
    Request->IsEnded = TRUE;
    End.Count++;
    End.Length = Request->Urb.UrbControlTransfer.TransferBufferLength;
    End.UsbdFlags = Request->Urb.UrbHeader.UsbdFlags;
    End.Status = Request->Urb.UrbHeader.Status;
    End.Buffer = Request->Urb.UrbControlTransfer.TransferBuffer;
    End.Mdl = Request->Urb.UrbControlTransfer.TransferBufferMDL;
    End.FreedMdls = FreedMdls;
    End.Buffers = Buffers;
    memcpy(End.Data, Buffer, sizeof(End.Data));
    HOST_CHECK(!Request->Urb.UrbControlTransfer.hca.Reserved8[0]);
    Record("end%u ", Number);
    HOST_CHECK(!mprotect(Request, PAGE_SIZE * 2, PROT_NONE));
    if (EndHook)
        EndHook(Number);
}

VOID NTAPI IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    HOST_CHECK(!Irp->CancelRoutine && !Irp->IoStatus.Information && !PriorityBoost && KeGetCurrentIrql() == DISPATCH_LEVEL);
    End.IrpStatus = Irp->IoStatus.Status;
    Ended(CONTAINING_RECORD(Irp, REQUEST, Irp));
}

static VOID SetEvent(PRKEVENT Event)
{
    Ended(CONTAINING_RECORD(Event, REQUEST, Event));
}

/* The bounce buffer's MDL and the one that the driver made for the client's buffer */
PMDL NTAPI IoAllocateMdl(PVOID VirtualAddress, ULONG Length, BOOLEAN SecondaryBuffer, BOOLEAN ChargeQuota, PIRP Irp)
{
    static MDL Mdl[2];

    memset(Mdl, 0, sizeof(Mdl));
    Mdl->StartVa = (PVOID)((ULONG_PTR)VirtualAddress & ~(ULONG_PTR)(PAGE_SIZE - 1));
    Mdl->ByteOffset = (ULONG_PTR)VirtualAddress & (PAGE_SIZE - 1);
    Mdl->ByteCount = Length;
    Mdl->MappedSystemVa = VirtualAddress;
    Mdl->MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    OwnedMdl = Mdl;
    return Mdl;
}

VOID NTAPI MmBuildMdlForNonPagedPool(PMDL Mdl)
{
}

VOID NTAPI IoFreeMdl(PMDL Mdl)
{
    FreedMdls += Mdl == OwnedMdl ? 1 : 0x100;
}

VOID NTAPI KeBugCheckEx(ULONG Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4)
{
    HostFail("bug check 0x%x (%lx)", (unsigned)Code, (unsigned long)P1);
}

VOID NTAPI USBPORT_DetachDumpEndpoint(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_ENDPOINT DumpEndpoint)
{
}

static NTSTATUS NTAPI AllocateChannel(PDMA_ADAPTER DmaAdapter, PDEVICE_OBJECT DeviceObject, ULONG Registers, PDRIVER_CONTROL Routine,
                                      PVOID Context)
{
    Record("map%u ", Registers);
    Routine(DeviceObject, NULL, (PVOID)0x1234, Context);
    return STATUS_SUCCESS;
}

static PHYSICAL_ADDRESS NTAPI MapPages(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, PULONG Length,
                                       BOOLEAN WriteToDevice)
{
    PHYSICAL_ADDRESS Address;

    Address.QuadPart = 0x100000 + ((ULONG_PTR)CurrentVa & (PAGE_SIZE - 1));
    return Address;
}

static BOOLEAN NTAPI FlushBuffers(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, ULONG Length, BOOLEAN WriteToDevice)
{
    HOST_CHECK(DmaAdapter == &Adapter && MapRegisterBase == (PVOID)0x1234);
    FlushMdl = Mdl;
    FlushVa = CurrentVa;
    FlushLength = Length;
    FlushWrite = WriteToDevice;
    Record("flush ");
    return TRUE;
}

static VOID NTAPI FreeRegisters(PDMA_ADAPTER DmaAdapter, PVOID MapRegisterBase, ULONG Count)
{
    HOST_CHECK(DmaAdapter == &Adapter && MapRegisterBase == (PVOID)0x1234 && KeGetCurrentIrql() == DISPATCH_LEVEL);
    Record("free%u ", Count);
}

static VOID NTAPI FreeBounce(PDMA_ADAPTER DmaAdapter, ULONG Length, PHYSICAL_ADDRESS LogicalAddress, PVOID VirtualAddress, BOOLEAN Cached)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Buffers--;
    free(VirtualAddress);
    Record("unbounce ");
}

static MPSTATUS NTAPI Take(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PUSBPORT_TRANSFER_PARAMETERS Parameters, PVOID MiniPortTransfer,
                           PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    CHECK_LOCKED("SubmitTransfer");
    if (SentCount == RTL_NUMBER_OF(Sent))
        HostFail("too many transfers");
    Sent[SentCount++] = Parameters;
    SentList = SgList;
    return MP_STATUS_SUCCESS;
}

static VOID Start(UCHAR Type, UCHAR Address, ULONG MiniportFlags)
{
    StartController(MiniportFlags, TOTAL_USB11_BUS_BANDWIDTH);
    Interface.Packet.SubmitTransfer = Take;
    AdapterOperations.AllocateAdapterChannel = AllocateChannel;
    AdapterOperations.MapTransfer = MapPages;
    AdapterOperations.FlushAdapterBuffers = FlushBuffers;
    AdapterOperations.FreeMapRegisters = FreeRegisters;
    Extension->NumberMapRegs = PAGES;
    Extension->ActiveIrpTable = &ActiveTable;
    Extension->PendingIrpTable = &PendingTable;
    memset(&ActiveTable, 0, sizeof(ActiveTable));
    memset(&PendingTable, 0, sizeof(PendingTable));
    RootHub.CommonExtension.IsPDO = TRUE;
    RootHub.FdoDevice = &Fdo;
    Requirements.MaxTransferSize = 0x10000;
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&Pipe, Type, Address, 64, 1);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    Endpoint->EndpointProperties.MaxTransferSize = 0x10000;
    AdapterOperations.FreeCommonBuffer = FreeBounce;
    memset(Requests, 0, sizeof(Requests));
    memset(&End, 0, sizeof(End));
    memset(Memory, FILL, sizeof(Memory));
    SentCount = FreedMdls = FlushLength = 0;
    OwnedMdl = FlushMdl = NULL;
    FlushVa = NULL;
    EndHook = NULL;
    EventHook = SetEvent;
    BaseBlocks = PoolBlocks;
}

static PUSBPORT_TRANSFER Send(ULONG Number, ULONG Function, ULONG Length, ULONG Flags)
{
    PUSBPORT_TRANSFER Transfer;
    REQUEST *Request;
    ULONG i;

    Request = mmap(NULL, PAGE_SIZE * 2, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    C_ASSERT(sizeof(*Request) <= PAGE_SIZE * 2);
    Requests[Number] = Request;
    Request->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    Request->Mdl.StartVa = Memory;
    Request->Mdl.ByteOffset = Buffer - Memory;
    Request->Mdl.ByteCount = Length;
    Request->Mdl.MappedSystemVa = Buffer;
    for (i = 0; i < PAGES; i++)
        Request->Pages[i] = Flags & HighMemory ? 0x100000 + i : 0x100 + i;
    Request->Urb.UrbHeader.Function = Function;
    Request->Urb.UrbHeader.Status = USBD_STATUS_PENDING;
    Request->Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Request->Urb.UrbHeader.UsbdFlags = 0x100 | (Flags & OwnMdl ? USBD_FLAG_ALLOCATED_MDL : 0);
    Request->Urb.UrbControlTransfer.PipeHandle = &Pipe;
    Request->Urb.UrbControlTransfer.TransferFlags = Flags & IsRead ? USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK : 0;
    Request->Urb.UrbControlTransfer.TransferBufferLength = Length;
    Request->Urb.UrbControlTransfer.TransferBuffer = Length ? Buffer : NULL;
    Request->Urb.UrbControlTransfer.TransferBufferMDL = Length ? &Request->Mdl : NULL;
    Request->Irp.StackCount = 1;
    Request->Irp.CurrentLocation = 1;
    Request->Irp.Tail.Overlay.CurrentStackLocation = Request->Stack;
    Request->Irp.IoStatus.Information = 7;
    Request->Stack[0].DeviceObject = &RootHubPdo;
    Request->Stack[0].Parameters.Others.Argument1 = &Request->Urb;
    if (USBPORT_AllocateTransfer(&Fdo, &Request->Urb, &Device, Flags & WithIrp ? &Request->Irp : NULL,
                                 Flags & WithEvent ? &Request->Event : NULL) != USBD_STATUS_SUCCESS)
        HostFail("no transfer");
    Transfer = Request->Urb.UrbControlTransfer.hca.Reserved8[0];
    HOST_CHECK(!Transfer->BounceBuffer == !(Flags & HighMemory && Length));
    InterlockedIncrement(&Device.DeviceHandleLock);
    USBPORT_QueueTransferUrb(&Request->Urb);
    return Transfer;
}

/* The controller moves Length bytes of a read and is through with the transfer */
static VOID Complete(ULONG Number, USBD_STATUS Status, ULONG Length)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
    USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, Sent[Number], Status, Length);
    KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
}

static const struct { USBD_STATUS Usbd; NTSTATUS Nt; } Codes[] =
{
    {USBD_STATUS_SUCCESS, STATUS_SUCCESS},
    {USBD_STATUS_STALL_PID, STATUS_UNSUCCESSFUL},
    {USBD_STATUS_DEV_NOT_RESPONDING, STATUS_UNSUCCESSFUL},
    {USBD_STATUS_DATA_UNDERRUN, STATUS_UNSUCCESSFUL},
    {USBD_STATUS_ERROR_SHORT_TRANSFER, STATUS_UNSUCCESSFUL},
    {USBD_STATUS_XACT_ERROR, STATUS_UNSUCCESSFUL},
    {USBD_STATUS_TIMEOUT, STATUS_UNSUCCESSFUL},
    {USBD_STATUS_INTERNAL_HC_ERROR, STATUS_UNSUCCESSFUL},
    {USBD_STATUS_INSUFFICIENT_RESOURCES, STATUS_INSUFFICIENT_RESOURCES},
    {USBD_STATUS_DEVICE_GONE, STATUS_DEVICE_NOT_CONNECTED},
    {USBD_STATUS_CANCELED, STATUS_CANCELLED},
    {USBD_STATUS_NOT_SUPPORTED, STATUS_NOT_SUPPORTED},
    {USBD_STATUS_INVALID_URB_FUNCTION, STATUS_INVALID_PARAMETER},
    {USBD_STATUS_INVALID_PARAMETER, STATUS_INVALID_PARAMETER},
    {USBD_STATUS_INVALID_PIPE_HANDLE, STATUS_INVALID_PARAMETER},
    {USBD_STATUS_BAD_START_FRAME, STATUS_INVALID_PARAMETER},
    {USBD_STATUS_PORT_OPERATION_PENDING, STATUS_SUCCESS},
};

static VOID TestStatus(VOID)
{
    ULONG i;
    URB Urb;

    for (i = 0; i < RTL_NUMBER_OF(Codes); i++)
    {
        Urb.UrbHeader.Status = 1;
        HOST_CHECK_MSG(USBPORT_USBDStatusToNtStatus(&Urb, Codes[i].Usbd) == Codes[i].Nt && Urb.UrbHeader.Status == Codes[i].Usbd, "0x%x",
                       (unsigned)Codes[i].Usbd);
        HOST_CHECK(USBPORT_USBDStatusToNtStatus(NULL, Codes[i].Usbd) == Codes[i].Nt);
    }
}

/* Every kind of request, buffer, amount of data and result */
static VOID TestEnds(VOID)
{
    static const ULONG Moved[] = {0, 1, 5000, LENGTH};
    static const UCHAR Types[] = {USB_ENDPOINT_TYPE_CONTROL, USB_ENDPOINT_TYPE_BULK, USB_ENDPOINT_TYPE_INTERRUPT};
    ULONG i, j, k, Flags, HasBuffer, Length, Touched, n, Mdls;
    BOOLEAN Kept, Read, Bounced;
    PUSBPORT_TRANSFER Transfer;
    char Name[128], Expected[128];

    for (i = 0; i < RTL_NUMBER_OF(Types); i++)
    for (Flags = 0; Flags < 32; Flags++)
    for (HasBuffer = 0; HasBuffer < 2; HasBuffer++)
    for (j = 0; j < (HasBuffer ? RTL_NUMBER_OF(Moved) : 1); j++)
    for (k = 0; k < RTL_NUMBER_OF(Codes); k++)
    {
        if (!(Flags & (WithIrp | WithEvent)) || (Flags & WithIrp && Flags & WithEvent) || (!HasBuffer && Flags & (OwnMdl | HighMemory)))
            continue;
        Read = (Flags & IsRead) != 0;
        Bounced = (Flags & HighMemory) != 0;
        sprintf(Name, "type %u, flags %x, buffer %u, %u bytes, status 0x%x", Types[i], Flags, HasBuffer, Moved[j], (unsigned)Codes[k].Usbd);
        Start(Types[i], Types[i] == USB_ENDPOINT_TYPE_CONTROL ? 0 : Read ? 0x81 : 1, 0);
        Calls[0] = 0;
        Transfer = Send(0, Types[i] == USB_ENDPOINT_TYPE_CONTROL ? URB_FUNCTION_CONTROL_TRANSFER : URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER,
                        HasBuffer ? LENGTH : 0, Flags);
        HOST_CHECK(SentCount == 1);
        if (Bounced && Read)
            memset((PVOID)Transfer->BounceBuffer->VirtualAddress, 0x33, LENGTH);
        Complete(0, Codes[k].Usbd, Moved[j]);
        HOST_CHECK_MSG(!End.Count, "%s: ended before it was flushed", Name);
        Calls[0] = 0;
        USBPORT_FlushDoneTransfers(&Fdo);

        Length = Moved[j];
        /* What the client may see of a read that reports nothing */
        Touched = Read && !Length && HasBuffer ? LENGTH : Length;
        if (NT_SUCCESS(Codes[k].Nt) && Types[i] == USB_ENDPOINT_TYPE_CONTROL)
            Length = Touched;
        HOST_CHECK_MSG(End.Count == 1 && End.Status == Codes[k].Usbd && End.Length == Length, "%s: ended %u times with 0x%x and %u bytes", Name,
                       End.Count, (unsigned)End.Status, End.Length);
        if (Flags & WithIrp)
            HOST_CHECK_MSG(End.IrpStatus == Codes[k].Nt, "%s: the IRP has 0x%x", Name, (unsigned)End.IrpStatus);
        HOST_CHECK_MSG(End.UsbdFlags == 0x100, "%s: UsbdFlags 0x%x", Name, End.UsbdFlags);
        /* A common buffer cannot be freed at DISPATCH_LEVEL */
        sprintf(Expected, "%send0 ", HasBuffer ? (Bounced ? "flush free0 " : "flush free2 ") : "");
        CHECK_CALLS(Expected, Name);
        if (HasBuffer)
        {
            HOST_CHECK_MSG(FlushLength == Touched && FlushWrite == !Read, "%s: %u bytes are flushed, direction %u", Name, FlushLength, FlushWrite);
            HOST_CHECK(Bounced ? FlushMdl == OwnedMdl : FlushMdl == &Requests[0]->Mdl);
            HOST_CHECK(Bounced || FlushVa == Buffer);
            HOST_CHECK_MSG(End.Buffer == Buffer && End.Mdl == (Flags & OwnMdl ? NULL : &Requests[0]->Mdl),
                           "%s: the client does not get its buffer back, or an MDL that is freed", Name);
        }
        Mdls = (Bounced ? 1 : 0) + (Flags & OwnMdl ? 0x100 : 0);
        HOST_CHECK_MSG(FreedMdls == Mdls && End.FreedMdls == Mdls, "%s: MDLs freed %x, at the end %x", Name, FreedMdls, End.FreedMdls);
        for (n = 0; n <= LENGTH && End.Data[n] == (Bounced && Read && n < Touched ? 0x33 : FILL); n++)
            ;
        HOST_CHECK_MSG(n == LENGTH + 1, "%s: byte %u of the buffer is 0x%x", Name, n, End.Data[n]);

        /* The endpoint keeps the memory of a read that is repeated all the time */
        Kept = Types[i] == USB_ENDPOINT_TYPE_INTERRUPT && Read && NT_SUCCESS(Codes[k].Nt);
        HOST_CHECK_MSG(Endpoint->ReusableTransfer == (Kept ? Transfer : NULL) && PoolBlocks == BaseBlocks + Kept,
                       "%s: the transfer is%s kept, %d blocks", Name, Endpoint->ReusableTransfer ? "" : " not", (int)(PoolBlocks - BaseBlocks));
        if (Endpoint->ReusableTransfer)
        {
            USBPORT_AbortEndpoint(&Fdo, Endpoint, NULL);
            HOST_CHECK(!Endpoint->ReusableTransfer && PoolBlocks == BaseBlocks);
        }
        HOST_CHECK(!Endpoint->TimeoutPin && !Device.DeviceHandleLock);
        Calls[0] = 0;
        USBPORT_FreeKeptBuffers(&Fdo, TRUE);
        CHECK_CALLS(Bounced ? "unbounce " : "", Name);
        munmap(Requests[0], PAGE_SIZE * 2);
        BlockCount = 0;
    }
}

/* A client that asks for the next report when it gets one: two transfers are enough for ever */
static VOID Again(ULONG Number)
{
    if (Number < 20)
        Send(Number + 1, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 8, WithIrp | IsRead);
}

static VOID TestPolling(VOID)
{
    ULONG i;

    Start(USB_ENDPOINT_TYPE_INTERRUPT, 0x81, 0);
    EndHook = Again;
    Send(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 8, WithIrp | IsRead);
    for (i = 0; i <= 20; i++)
    {
        HOST_CHECK_MSG(SentCount == i + 1 && End.Count == i, "poll %u: %u sent, %u ended", i, SentCount, End.Count);
        Complete(i, USBD_STATUS_SUCCESS, 4);
        USBPORT_FlushDoneTransfers(&Fdo);
        HOST_CHECK(End.Length == 4 && End.Status == USBD_STATUS_SUCCESS);
        HOST_CHECK_MSG(PoolBlocks <= BaseBlocks + 2, "poll %u: %u transfers", i, PoolBlocks - BaseBlocks);
    }
    HOST_CHECK(End.Count == 21 && Endpoint->ReusableTransfer);
    /* An endpoint that is being stopped does not keep it */
    for (i = 0; i < 3; i++)
    {
        static const ULONG Flags[] = {ENDPOINT_FLAG_NUKE, ENDPOINT_FLAG_ABORTING, ENDPOINT_FLAG_CLOSED};

        USBPORT_FreeReusableTransfer(Endpoint);
        EndHook = NULL;
        SentCount = 0;
        Endpoint->Flags &= ~(ENDPOINT_FLAG_NUKE | ENDPOINT_FLAG_ABORTING | ENDPOINT_FLAG_CLOSED);
        Send(22, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 8, WithIrp | IsRead);
        HOST_CHECK(SentCount == 1);
        Endpoint->Flags |= Flags[i];
        Complete(0, USBD_STATUS_SUCCESS, 4);
        USBPORT_FlushDoneTransfers(&Fdo);
        HOST_CHECK_MSG(!Endpoint->ReusableTransfer && PoolBlocks == BaseBlocks, "an endpoint with flag 0x%x keeps a transfer", Flags[i]);
    }
}

static ULONG Depth, MaxDepth;

/* The driver above can make the port driver flush again while its request ends */
static VOID FlushAgain(ULONG Number)
{
    if (++Depth > MaxDepth)
        MaxDepth = Depth;
    USBPORT_FlushDoneTransfers(&Fdo);
    Depth--;
}

/* Many transfers end in the order in which the controller was through with them, 16 at a time */
static VOID TestOrder(VOID)
{
    ULONG i, Round;
    char Expected[512] = "", Name[64];
    size_t Length;

    Start(USB_ENDPOINT_TYPE_BULK, 1, USB_MINIPORT_FLAGS_USB3);
    for (i = 0; i < 40; i++)
        Send(i, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, WithIrp);
    HOST_CHECK_MSG(SentCount == 40, "%u sent", SentCount);
    for (i = 0; i < 40; i++)
        Complete(i ^ 1, USBD_STATUS_SUCCESS, 0);
    /* A miniport that reports a transfer twice */
    Complete(3, USBD_STATUS_STALL_PID, 0);
    EndHook = FlushAgain;
    for (Round = 0; Round < 3; Round++)
    {
        KeRemoveQueueDpc(&Extension->TransferFlushDpc);
        Calls[0] = Expected[0] = 0;
        USBPORT_FlushDoneTransfers(&Fdo);
        for (i = Round * 16, Length = 0; i < min(40, Round * 16 + 16); i++)
            Length += sprintf(Expected + Length, "end%u ", i ^ 1);
        sprintf(Name, "round %u", Round);
        /* The visits of the endpoint are in between */
        for (i = 0; ; i++)
        {
            char *Poll = strstr(Calls, "poll ");

            if (!Poll)
                break;
            memmove(Poll, Poll + 5, strlen(Poll + 5) + 1);
        }
        CHECK_CALLS(Expected, Name);
        HOST_CHECK_MSG(KeRemoveQueueDpc(&Extension->TransferFlushDpc) == (Round < 2), "%s: the rest is not asked for, or asked for in vain", Name);
    }
    HOST_CHECK(End.Count == 40 && MaxDepth == 1 && PoolBlocks == BaseBlocks && !Extension->DoneTransferFlushActive);
    HOST_CHECK(End.Status == USBD_STATUS_SUCCESS);
}

/* The next request is sent as soon as the one before has ended */
static VOID TestNext(VOID)
{
    Start(USB_ENDPOINT_TYPE_BULK, 1, 0);
    Send(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 100, WithIrp);
    Send(1, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 100, WithIrp);
    HOST_CHECK(SentCount == 1);
    Complete(0, USBD_STATUS_SUCCESS, 100);
    KeRemoveQueueDpc(&Extension->WorkerRequestDpc);
    USBPORT_FlushDoneTransfers(&Fdo);
    HOST_CHECK(IsListEmpty(&Endpoint->PendingTransferList) && KeRemoveQueueDpc(&Extension->WorkerRequestDpc));
    /* Nobody has visited the endpoint yet */
    HOST_CHECK_MSG(SentCount == 2 && End.Count == 1, "%u sent, %u ended", SentCount, End.Count);
    Complete(1, USBD_STATUS_SUCCESS, 100);
    USBPORT_FlushDoneTransfers(&Fdo);
    HOST_CHECK(End.Count == 2 && PoolBlocks == BaseBlocks);
}

/* While a crash dump is written nothing is queued any more */
static VOID TestDump(VOID)
{
    static USBPORT_DUMP_CONTEXT Context;
    PUSBPORT_TRANSFER Transfer;
    ULONG i;

    Start(USB_ENDPOINT_TYPE_BULK, 0x81, 0);
    Transfer = Send(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 100, WithIrp | IsRead);
    memcpy(Buffer, "\1\2\3\4\5\6\7\10\11", 9);
    USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, NULL, USBD_STATUS_SUCCESS, 1);

    /* The transfer of the dump itself, with and without a context */
    Transfer->Flags |= TRANSFER_FLAG_DUMP;
    Complete(0, USBD_STATUS_STALL_PID, 12);
    HOST_CHECK(IsListEmpty(&Extension->DoneTransferList) && !(Transfer->Flags & TRANSFER_FLAG_COMPLETED));
    Transfer->DumpContext = &Context;
    Complete(0, USBD_STATUS_STALL_PID, 12);
    HOST_CHECK(Context.Completed == 1 && Context.TransferStatus == USBD_STATUS_STALL_PID && Context.CompletedLength == 12);
    HOST_CHECK(IsListEmpty(&Extension->DoneTransferList));
    Transfer->Flags &= ~TRANSFER_FLAG_DUMP;

    /* The report of a keyboard that was asked for before */
    for (i = 0; i < 5; i++)
    {
        static const struct { ULONG Length; USBD_STATUS Status; BOOLEAN IsOther; ULONG Stashed; } Reports[] =
        {
            {5, USBD_STATUS_SUCCESS, FALSE, 5}, {8, USBD_STATUS_SUCCESS, FALSE, 8}, {20, USBD_STATUS_SUCCESS, FALSE, 8},
            {5, USBD_STATUS_STALL_PID, FALSE, 77}, {5, USBD_STATUS_SUCCESS, TRUE, 77},
        };

        memset(&Context, 0, sizeof(Context));
        Context.DumpMode = TRUE;
        Context.StashLength = 77;
        Context.BulkInEndpoint = Reports[i].IsOther ? NULL : Endpoint;
        Extension->Aux.KeyboardContext = &Context;
        Complete(0, Reports[i].Status, Reports[i].Length);
        HOST_CHECK_MSG(Context.StashLength == Reports[i].Stashed, "report %u: %u bytes are kept", i, Context.StashLength);
        if (Reports[i].Stashed != 77)
            HOST_CHECK(!memcmp(Context.Stash, Buffer, Reports[i].Stashed) &&
                       (Reports[i].Stashed == 8 || !Context.Stash[Reports[i].Stashed]));
        HOST_CHECK(IsListEmpty(&Extension->DoneTransferList) && !Transfer->CompletedTransferLen);
    }
    Extension->Aux.KeyboardContext = NULL;
    Extension->Aux.DumpContext = &Context;
    Complete(0, USBD_STATUS_SUCCESS, 3);
    HOST_CHECK(IsListEmpty(&Extension->DoneTransferList) && !Transfer->CompletedTransferLen);

    /* Outside of a dump the contexts change nothing */
    Context.DumpMode = FALSE;
    Extension->Aux.KeyboardContext = &Context;
    Complete(0, USBD_STATUS_SUCCESS, 3);
    USBPORT_FlushDoneTransfers(&Fdo);
    HOST_CHECK(End.Count == 1 && End.Length == 3 && End.Status == USBD_STATUS_SUCCESS);
}

/* A request without data is cancelled at the port, or by the time limit of a control request */
static VOID TestTimedOut(VOID)
{
    PUSBPORT_TRANSFER Transfer;
    ULONG i;

    for (i = 0; i < 2; i++)
    {
        Start(USB_ENDPOINT_TYPE_BULK, 1, 0);
        Transfer = Send(0, URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER, 0, WithIrp);
        if (i)
            Transfer->Flags |= TRANSFER_FLAG_TIMED_OUT;
        Complete(0, USBD_STATUS_CANCELED, 0);
        USBPORT_FlushDoneTransfers(&Fdo);
        HOST_CHECK_MSG(End.Count == 1 && End.Status == (i ? USBD_STATUS_TIMEOUT : USBD_STATUS_CANCELED), "case %u: status 0x%x", i,
                       (unsigned)End.Status);
        HOST_CHECK(End.IrpStatus == (i ? STATUS_UNSUCCESSFUL : STATUS_CANCELLED));
    }
}

static VOID RunCase(const char *Name, VOID (*Case)(VOID))
{
    ULONG Checks = HostChecks, Failures = HostCheckFailures;

    Case();
    printf("%s: %u checks, %u failures\n", Name, HostChecks - Checks, HostCheckFailures - Failures);
}

int main(void)
{
    RunCase("status", TestStatus);
    RunCase("ends", TestEnds);
    RunCase("polling", TestPolling);
    RunCase("order", TestOrder);
    RunCase("next", TestNext);
    RunCase("dump", TestDump);
    RunCase("timed out", TestTimedOut);
    CheckLockOrder();
    return HOST_CHECK_DONE();
}
