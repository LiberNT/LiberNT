/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The buffer of a USB transfer as the controller sees it: map registers, elements, and the data that comes back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport_fixture.h"

#define MAX_LENGTH 253952
#define MAX_PAGES (MAX_LENGTH / PAGE_SIZE + 2)
#define REGISTERS ((PVOID)0x4200)
#define FILL 0x5A
#define NO_MAPPING ((ULONG)-1)

typedef struct _REQUEST
{
    URB Urb;
    MDL Mdl;
    PFN_NUMBER Pages[MAX_PAGES];
    KEVENT Event;
    PUSBPORT_TRANSFER Transfer;
    ULONG Ended;
} REQUEST;

/* How the adapter answers */
enum { AtOnce, Later, Never };
/* What it maps the pages to */
enum { SamePage, Contiguous, Scattered, Patterns };

static PUSBPORT_DEVICE_EXTENSION Extension = &Controller.Extension;
static USBPORT_DEVICE_HANDLE Device;
static USBPORT_PIPE_HANDLE Pipe;
static PUSBPORT_ENDPOINT Endpoint;
static USBPORT_IRP_TABLE ActiveTable, PendingTable;
static REQUEST Requests[8];
static UCHAR Memory[MAX_PAGES * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));

static ULONG Answer, Pattern, Chunk, Mapped, ZeroAt, LongAt, MapCount, Registers, Taken, Depth, MaxDepth, Submitted, Flushed;
static PDRIVER_CONTROL WaitingRoutine;
static PVOID WaitingContext, FlushVa;
static BOOLEAN StaleFlush;
static VOID (*FlushHook)(VOID);
static PUSBPORT_SCATTER_GATHER_LIST Lists[16];
static PUSBPORT_TRANSFER_PARAMETERS Parameters[16];

VOID NTAPI USBPORT_DetachDumpEndpoint(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_ENDPOINT DumpEndpoint)
{
}

PMDL NTAPI IoAllocateMdl(PVOID VirtualAddress, ULONG Length, BOOLEAN SecondaryBuffer, BOOLEAN ChargeQuota, PIRP Irp)
{
    PMDL Mdl = calloc(1, sizeof(*Mdl));

    Mdl->StartVa = PAGE_ALIGN(VirtualAddress);
    Mdl->ByteOffset = BYTE_OFFSET(VirtualAddress);
    Mdl->ByteCount = Length;
    return Mdl;
}

VOID NTAPI MmBuildMdlForNonPagedPool(PMDL Mdl)
{
    Mdl->MappedSystemVa = MmGetMdlVirtualAddress(Mdl);
    Mdl->MdlFlags |= MDL_SOURCE_IS_NONPAGED_POOL;
}

VOID NTAPI IoFreeMdl(PMDL Mdl)
{
    free(Mdl);
}

static VOID NTAPI Poll(PVOID MiniPortExtension, PVOID MiniPortEndpoint)
{
    CHECK_LOCKED("PollEndpoint");
}

static REQUEST *RequestOf(PUSBPORT_TRANSFER Transfer)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
    {
        if (Requests[i].Transfer == Transfer)
            return &Requests[i];
    }
    HostFail("%p is no transfer", Transfer);
}

static NTSTATUS NTAPI AllocateChannel(PDMA_ADAPTER DmaAdapter, PDEVICE_OBJECT DeviceObject, ULONG Count, PDRIVER_CONTROL Routine, PVOID Context)
{
    HOST_CHECK(DmaAdapter == &Adapter && DeviceObject == &Fdo && KeGetCurrentIrql() == DISPATCH_LEVEL && !HeldCount);
    HOST_CHECK_MSG(!WaitingRoutine, "a second channel is asked for while the first one is not there");
    Record("ask%u:%u ", (unsigned)(RequestOf(Context) - Requests), (unsigned)Count);
    Registers = Count;
    if (Answer == Never)
        return STATUS_INSUFFICIENT_RESOURCES;
    WaitingRoutine = Routine;
    WaitingContext = Context;
    if (Answer == Later)
        return STATUS_SUCCESS;
    if (++Depth > MaxDepth)
        MaxDepth = Depth;
    Taken += Count;
    Mapped = 0;
    /* The adapter object is free for the next request when the routine has returned */
    HOST_CHECK(Routine(DeviceObject, NULL, REGISTERS, Context) == DeallocateObjectKeepRegisters);
    WaitingRoutine = NULL;
    Depth--;
    return STATUS_SUCCESS;
}

/* The adapter has map registers now. The DPC that the port driver queues cannot run before the routine has returned */
static BOOLEAN RunChannel(VOID)
{
    PDRIVER_CONTROL Routine = WaitingRoutine;
    KIRQL OldIrql;

    if (!Routine)
        return FALSE;
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    Taken += Registers;
    Mapped = 0;
    HOST_CHECK(Routine(&Fdo, NULL, REGISTERS, WaitingContext) == DeallocateObjectKeepRegisters);
    WaitingRoutine = NULL;
    if (KeRemoveQueueDpc(&Extension->MapTransferDpc))
        USBPORT_MapTransferDpc(&Extension->MapTransferDpc, &Fdo, NULL, NULL);
    KeLowerIrql(OldIrql);
    return TRUE;
}

static ULONGLONG AddressOf(ULONG Offset, ULONG Position)
{
    ULONG Page = (Offset + Position) / PAGE_SIZE - Offset / PAGE_SIZE, Byte = (Offset + Position) % PAGE_SIZE;

    if (Pattern == SamePage)
        Page = 0;
    else if (Pattern == Scattered)
        Page = Page * 7 % 11;
    return 0x200000 + (ULONGLONG)Page * PAGE_SIZE + Byte;
}

static PHYSICAL_ADDRESS NTAPI MapPages(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, PULONG Length,
                                       BOOLEAN WriteToDevice)
{
    REQUEST *Request = RequestOf(WaitingContext);
    ULONG Offset = (ULONG)((PUCHAR)CurrentVa - Memory), Total = Request->Transfer->TransferParameters.TransferBufferLength;
    ULONG Position = (ULONG)((PUCHAR)CurrentVa - (PUCHAR)MmGetMdlVirtualAddress(&Request->Mdl)), Size;
    PHYSICAL_ADDRESS Address;

    HOST_CHECK(DmaAdapter == &Adapter && Mdl == &Request->Mdl && MapRegisterBase == REGISTERS && !HeldCount);
    HOST_CHECK(WriteToDevice == !(Request->Urb.UrbControlTransfer.TransferFlags & USBD_TRANSFER_DIRECTION_IN));
    HOST_CHECK_MSG(Position == Mapped && *Length == Total - Mapped, "0x%x bytes at 0x%x are mapped after 0x%x", (unsigned)*Length,
                   (unsigned)Position, (unsigned)Mapped);
    if (++MapCount > MAX_PAGES)
        HostFail("the buffer is never mapped");
    Address.QuadPart = AddressOf(Offset - Position, Position);
    Size = min(*Length, Chunk - Offset % Chunk);
    if (Pattern != Contiguous)
        Size = min(Size, PAGE_SIZE - Offset % PAGE_SIZE);
    if (MapCount == ZeroAt)
        Size = 0;
    if (MapCount == LongAt)
        Size = *Length + 1;
    *Length = Size;
    Mapped += Size;
    return Address;
}

static BOOLEAN NTAPI FlushBuffers(PDMA_ADAPTER DmaAdapter, PMDL Mdl, PVOID MapRegisterBase, PVOID CurrentVa, ULONG Length, BOOLEAN WriteToDevice)
{
    HOST_CHECK(MapRegisterBase == REGISTERS && CurrentVa == MmGetMdlVirtualAddress(Mdl));
    FlushVa = CurrentVa;
    Flushed = Length;
    Record("flush%s ", WriteToDevice ? "-write" : "");
    /* The map registers have what the controller has written, and nothing of what the driver has */
    if (StaleFlush)
        memset(Mdl->MappedSystemVa, 0x33, Length);
    if (FlushHook)
        FlushHook();
    return TRUE;
}

static VOID NTAPI FreeRegisters(PDMA_ADAPTER DmaAdapter, PVOID MapRegisterBase, ULONG Count)
{
    HOST_CHECK(MapRegisterBase == REGISTERS && KeGetCurrentIrql() == DISPATCH_LEVEL && Taken >= Count);
    Taken -= Count;
    Record("free%u ", (unsigned)Count);
}

static VOID SetEvent(PRKEVENT Event)
{
    REQUEST *Request = CONTAINING_RECORD(Event, REQUEST, Event);

    HOST_CHECK(!HeldCount && !Request->Ended);
    Request->Ended++;
    Record("end%u ", (unsigned)(Request - Requests));
}

static MPSTATUS NTAPI Take(PVOID MiniPortExtension, PVOID MiniPortEndpoint, PUSBPORT_TRANSFER_PARAMETERS TransferParameters,
                           PVOID MiniPortTransfer, PUSBPORT_SCATTER_GATHER_LIST SgList)
{
    CHECK_LOCKED("SubmitTransfer");
    if (Submitted == RTL_NUMBER_OF(Lists))
        HostFail("too many transfers");
    Parameters[Submitted] = TransferParameters;
    Lists[Submitted++] = SgList;
    Record("send ");
    return MP_STATUS_SUCCESS;
}

static VOID Stop(VOID)
{
    if (!Endpoint)
        return;
    USBPORT_FreeReusableTransfer(Endpoint);
    USBPORT_FreeKeptBuffers(&Fdo, TRUE);
    USBPORT_FreeCommonBuffer(&Fdo, Endpoint->HeaderBuffer);
    Endpoint = NULL;
    BlockCount = 0;
}

static VOID Start(ULONG Version, UCHAR Type, USHORT PacketSize, ULONG MaxTransferSize)
{
    Stop();
    StartController(0, TOTAL_USB20_BUS_BANDWIDTH);
    Interface.Packet.MiniPortVersion = Version;
    Interface.Packet.SubmitTransfer = Take;
    Interface.Packet.PollEndpoint = Poll;
    AdapterOperations.AllocateAdapterChannel = AllocateChannel;
    AdapterOperations.MapTransfer = MapPages;
    AdapterOperations.FlushAdapterBuffers = FlushBuffers;
    AdapterOperations.FreeMapRegisters = FreeRegisters;
    Extension->NumberMapRegs = MAX_PAGES;
    Extension->ActiveIrpTable = &ActiveTable;
    Extension->PendingIrpTable = &PendingTable;
    KeInitializeDpc(&Extension->MapTransferDpc, USBPORT_MapTransferDpc, &Fdo);
    Requirements.MaxTransferSize = MaxTransferSize;
    InitDevice(&Device, UsbFullSpeed, 1);
    InitPipe(&Pipe, Type, 0x81, PacketSize, 1);
    Endpoint = OpenEndpointOf(&Device, &Pipe);
    Endpoint->EndpointProperties.MaxTransferSize = MaxTransferSize;
    memset(Requests, 0, sizeof(Requests));
    memset(Memory, FILL, sizeof(Memory));
    memset(Lists, 0, sizeof(Lists));
    Answer = AtOnce;
    Pattern = SamePage;
    Chunk = PAGE_SIZE;
    ZeroAt = LongAt = 0;
    Mapped = MapCount = Registers = Taken = Depth = MaxDepth = Submitted = 0;
    Flushed = NO_MAPPING;
    WaitingRoutine = NULL;
    StaleFlush = FALSE;
    FlushHook = NULL;
    EventHook = SetEvent;
}

static VOID Queue(ULONG Number, ULONG Offset, ULONG Length, BOOLEAN Read, BOOLEAN High)
{
    REQUEST *Request = &Requests[Number];
    struct _URB_CONTROL_TRANSFER *Transfer = &Request->Urb.UrbControlTransfer;
    ULONG i;

    memset(Request, 0, sizeof(*Request));
    Request->Mdl.StartVa = Memory + (Offset & ~(PAGE_SIZE - 1));
    Request->Mdl.ByteOffset = BYTE_OFFSET(Offset);
    Request->Mdl.ByteCount = Length;
    Request->Mdl.MappedSystemVa = Memory + Offset;
    Request->Mdl.MdlFlags = MDL_MAPPED_TO_SYSTEM_VA;
    for (i = 0; i < MAX_PAGES; i++)
        Request->Pages[i] = (High ? 0x100000 : 0x100) + i;
    Request->Urb.UrbHeader.Function = URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER;
    Request->Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Transfer->PipeHandle = &Pipe;
    Transfer->TransferFlags = Read ? USBD_TRANSFER_DIRECTION_IN | USBD_SHORT_TRANSFER_OK : 0;
    Transfer->TransferBufferLength = Length;
    Transfer->TransferBuffer = Memory + Offset;
    Transfer->TransferBufferMDL = &Request->Mdl;
    if (USBPORT_AllocateTransfer(&Fdo, &Request->Urb, &Device, NULL, &Request->Event) != USBD_STATUS_SUCCESS)
        HostFail("no transfer");
    Request->Transfer = Transfer->hca.Reserved8[0];
    InterlockedIncrement(&Device.DeviceHandleLock);
    USBPORT_QueueTransferUrb(&Request->Urb);
}

/* The controller is through with a transfer or a part of one */
static VOID Complete(ULONG Index, USBD_STATUS Status, ULONG Length)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Extension->MiniportSpinLock, &OldIrql);
    USBPORT_MiniportCompleteTransfer(Controller.Miniport, Endpoint + 1, Parameters[Index], Status, Length);
    KeReleaseSpinLock(&Extension->MiniportSpinLock, OldIrql);
}

static VOID Flush(VOID)
{
    KeRemoveQueueDpc(&Extension->TransferFlushDpc);
    USBPORT_FlushDoneTransfers(&Fdo);
}

/* The controller gets one transfer after the other */
static VOID FinishAll(ULONG First, ULONG Length)
{
    ULONG i;

    for (i = First; i < Submitted; i++)
    {
        Complete(i, USBD_STATUS_SUCCESS, Length);
        Flush();
        USBPORT_WorkerThreadHandler(&Fdo);
    }
}

static VOID CheckIdle(ULONG Active, const char *Name)
{
    HOST_CHECK_MSG(!Device.DeviceHandleLock && !Extension->MapTransferBusy && !Extension->MapTransferCallbackState &&
                   IsListEmpty(&Extension->MapTransferList) && IsListEmpty(&Endpoint->MappingTransferList) && Taken == Active,
                   "%s: %d holds of the device, busy %d, state %d, %u map registers", Name, (int)Device.DeviceHandleLock,
                   (int)Extension->MapTransferBusy, (int)Extension->MapTransferCallbackState, (unsigned)Taken);
}

/* Every length, place and mapping, with the elements in a list that ends where it should */
static VOID TestElements(VOID)
{
    static const ULONG Lengths[] = {1, 4095, 4096, 4097, 8192, MAX_LENGTH}, Offsets[] = {0, 337, 4095};
    static const ULONG Chunks[] = {PAGE_SIZE, 16384, 0x100000};
    PUSBPORT_SCATTER_GATHER_ELEMENT Element;
    ULONG l, o, c, High, Mode, Read, i, Sum, Pages;
    PUSBPORT_TRANSFER Transfer;
    ULONGLONG Expected;
    char Name[128], Expect[64];

    for (l = 0; l < RTL_NUMBER_OF(Lengths); l++)
    for (o = 0; o < RTL_NUMBER_OF(Offsets); o++)
    for (c = 0; c < RTL_NUMBER_OF(Chunks); c++)
    for (High = 0; High < 2; High++)
    for (Mode = AtOnce; Mode <= Later; Mode++)
    for (Read = 0; Read < 2; Read++)
    {
        ULONG Kind = (l + o + c + High) % Patterns;

        if (Offsets[o] + Lengths[l] > sizeof(Memory))
            continue;
        sprintf(Name, "%u bytes at %u in chunks of %u, high %u, mode %u, pattern %u, read %u", (unsigned)Lengths[l], (unsigned)Offsets[o],
                (unsigned)Chunks[c], (unsigned)High, (unsigned)Mode, (unsigned)Kind, (unsigned)Read);
        Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 0x100000);
        Answer = Mode;
        Pattern = Kind;
        Chunk = Chunks[c];
        Pages = ADDRESS_AND_SIZE_TO_SPAN_PAGES((ULONG_PTR)Offsets[o], Lengths[l]);
        Queue(0, Offsets[o], Lengths[l], Read, High);
        Transfer = Requests[0].Transfer;
        HOST_CHECK(!Transfer->BounceBuffer == !High);
        if (Mode == Later)
        {
            HOST_CHECK_MSG(!Submitted && !(Transfer->Flags & TRANSFER_FLAG_DMA_MAPPED), "%s: sent before it is mapped", Name);
            HOST_CHECK(RunChannel());
        }
        sprintf(Expect, "ask0:%u send ", High ? 0 : (unsigned)Pages);
        CHECK_CALLS(Expect, Name);
        HOST_CHECK_MSG(Submitted == 1 && Lists[0] == &Transfer->SgList && Transfer->MapRegisterBase == REGISTERS, "%s: sent %u times", Name,
                       (unsigned)Submitted);
        HOST_CHECK(Transfer->Flags & TRANSFER_FLAG_DMA_MAPPED && (High || Mapped == Lengths[l]) && (!High || !MapCount));
        HOST_CHECK(Lists[0]->MappedSystemVa == (High ? (PVOID)Transfer->BounceBuffer->VirtualAddress : Memory + Offsets[o]));
        for (i = 0, Sum = 0; i < Lists[0]->SgElementCount; i++)
        {
            Element = &Lists[0]->SgElement[i];
            Expected = High ? Transfer->BounceBuffer->PhysicalAddress + Sum : AddressOf(Offsets[o], Sum);
            if (Element->SgOffset != Sum || !Element->SgTransferLength || (ULONGLONG)Element->SgPhysicalAddress.QuadPart != Expected ||
                BYTE_OFFSET(Expected) + Element->SgTransferLength > PAGE_SIZE)
            {
                HOST_CHECK_MSG(FALSE, "%s: element %u is 0x%llx, %u bytes for offset 0x%x", Name, (unsigned)i,
                               (unsigned long long)Element->SgPhysicalAddress.QuadPart, (unsigned)Element->SgTransferLength,
                               (unsigned)Element->SgOffset);
                break;
            }
            Sum += Element->SgTransferLength;
        }
        HOST_CHECK_MSG(Sum == Lengths[l] && i <= Pages, "%s: %u elements with %u bytes", Name, (unsigned)i, (unsigned)Sum);
        HOST_CHECK(USBPORT_GetMiniportTransferHeader(Transfer->MiniportTransfer)->Transfer == Transfer);

        Calls[0] = 0;
        Complete(0, USBD_STATUS_SUCCESS, Lengths[l]);
        Flush();
        sprintf(Expect, "flush%s free%u end0 ", Read ? "" : "-write", High ? 0 : (unsigned)Pages);
        CHECK_CALLS(Expect, Name);
        HOST_CHECK(Flushed == Lengths[l] && Requests[0].Urb.UrbControlTransfer.TransferBufferLength == Lengths[l]);
        HOST_CHECK(High || FlushVa == Memory + Offsets[o]);
        CheckIdle(0, Name);
    }
}

/* No packet continues on another page for UHCI, however short it is */
static VOID TestPackets(VOID)
{
    static const USHORT PacketSizes[] = {8, 16, 64};
    ULONG p, Offset, Length, i;

    for (p = 0; p < RTL_NUMBER_OF(PacketSizes); p++)
    for (Offset = PAGE_SIZE - 9; Offset <= PAGE_SIZE; Offset++)
    for (Length = 2; Length < 200; Length += 3)
    {
        Start(USB_MINIPORT_VERSION_UHCI, USB_ENDPOINT_TYPE_INTERRUPT, PacketSizes[p], 0x100000);
        Pattern = Scattered;
        Queue(0, Offset, Length, TRUE, FALSE);
        HOST_CHECK(Submitted == 1);
        for (i = 0; i + 1 < Lists[0]->SgElementCount; i++)
        {
            HOST_CHECK_MSG(!((Lists[0]->SgElement[i].SgOffset + Lists[0]->SgElement[i].SgTransferLength) % PacketSizes[p]),
                           "%u bytes at 0x%x: element %u ends inside a packet of %u", (unsigned)Length, (unsigned)Offset, (unsigned)i,
                           PacketSizes[p]);
        }
        Complete(0, USBD_STATUS_SUCCESS, Length);
        Flush();
        HOST_CHECK(Requests[0].Ended);
    }
}

/* The adapter knows one request of a device object, and gives its answers when it likes */
static VOID TestOneAtATime(VOID)
{
    ULONG i, Round;

    for (Round = 0; Round < 2; Round++)
    {
        Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 0x100000);
        Answer = Later;
        for (i = 0; i < 5; i++)
            Queue(i, 0, 100, TRUE, FALSE);
        CHECK_CALLS("ask0:1 ", "five requests");
        HOST_CHECK(Extension->MapTransferBusy && CountList(&Extension->MapTransferList) == 4 && Device.DeviceHandleLock == 5);

        /* The answer to the first one brings the next one, that can be answered at once */
        Answer = Round ? AtOnce : Later;
        for (i = 1; RunChannel(); i++)
        {
            HOST_CHECK_MSG(CountList(&Endpoint->TransferList) == (Round ? 5 : i), "%u transfers are mapped after %u answers",
                           (unsigned)CountList(&Endpoint->TransferList), (unsigned)i);
        }
        HOST_CHECK_MSG(i == (Round ? 2 : 6), "%u answers", (unsigned)i - 1);
        CheckIdle(5, Round ? "answers at once" : "late answers");

        /* The gate is open again for a request that comes after them */
        Answer = AtOnce;
        Queue(5, 0, 100, TRUE, FALSE);
        FinishAll(0, 100);
        for (i = 0; i < 6; i++)
            HOST_CHECK(Requests[i].Ended == 1 && Requests[i].Urb.UrbHeader.Status == USBD_STATUS_SUCCESS);
        HOST_CHECK_MSG(MaxDepth == 1, "requests are mapped inside of each other");
        CheckIdle(0, "all");
    }
}

/* A cancel that comes while the buffer is mapped finds the transfer on no list */
static VOID TestCancelled(VOID)
{
    PLIST_ENTRY Link;
    ULONG i;

    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 512);
    Answer = Later;
    Pattern = Contiguous;
    Queue(0, 0, 1500, TRUE, FALSE);
    InterlockedOr((PLONG)&Requests[0].Transfer->Flags, TRANSFER_FLAG_CANCELED);
    HOST_CHECK(RunChannel());
    for (Link = Endpoint->TransferList.Flink; Link != &Endpoint->TransferList; Link = Link->Flink)
        HOST_CHECK_MSG(FALSE, "a part of a cancelled request is queued");
    for (i = 0; i < 4; i++)
    {
        USBPORT_WorkerThreadHandler(&Fdo);
        NextFrame();
        Flush();
    }
    HOST_CHECK_MSG(!Submitted, "a cancelled request is sent");
    HOST_CHECK(Requests[0].Ended == 1 && Requests[0].Urb.UrbHeader.Status == USBD_STATUS_CANCELED);
    CheckIdle(0, "cancelled");

    /* The cancel routine of the client's request ends a mapped one itself, at PASSIVE_LEVEL */
    Answer = AtOnce;
    Queue(1, 0, 100, TRUE, FALSE);
    RemoveEntryList(&Requests[1].Transfer->TransferLink);
    InsertTailList(&Endpoint->CancelList, &Requests[1].Transfer->TransferLink);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    USBPORT_FlushCancelList(Endpoint);
    HOST_CHECK(Requests[1].Ended == 1 && Requests[1].Urb.UrbHeader.Status == USBD_STATUS_CANCELED);
    CheckIdle(0, "cancelled by its client");
}

static void *CloseThePipe(void *Argument)
{
    ULONG i;

    Flush();
    HOST_CHECK(Requests[0].Ended == 1 && Requests[0].Urb.UrbHeader.Status == USBD_STATUS_CANCELED);
    SetStateOf(Endpoint, USBPORT_ENDPOINT_REMOVE);
    for (i = 0; i < 5; i++)
    {
        USBPORT_WorkerThreadHandler(&Fdo);
        NextFrame();
    }
    return NULL;
}

static VOID CloseOnRelease(PKSPIN_LOCK Lock)
{
    pthread_t Thread;

    if (Lock != &Endpoint->EndpointSpinLock)
        return;
    ReleaseHook = NULL;
    if (pthread_create(&Thread, NULL, CloseThePipe, NULL) || pthread_join(Thread, NULL))
        HostFail("no thread");
}

/* The request ends and its pipe is closed on another processor, while the adapter still calls the driver */
static VOID TestClosedPipe(VOID)
{
    ULONG i;

    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 512);
    Answer = Later;
    Queue(0, 0, 1500, TRUE, FALSE);
    InterlockedOr((PLONG)&Requests[0].Transfer->Flags, TRANSFER_FLAG_CANCELED);
    ReleaseHook = CloseOnRelease;
    HOST_CHECK(RunChannel());
    HOST_CHECK(!ReleaseHook);
    for (i = 0; i < 3; i++)
        USBPORT_WorkerThreadHandler(&Fdo);
    USBPORT_FreeKeptBuffers(&Fdo, TRUE);
    HOST_CHECK_MSG(IsListEmpty(&Extension->EndpointList) && !PoolBlocks && !Device.DeviceHandleLock, "%d blocks are left", (int)PoolBlocks);
    Endpoint = NULL;
    BlockCount = 0;
}

/* What the adapter does not give */
static VOID TestFailures(VOID)
{
    static const struct { const char *Name; ULONG Answer, ZeroAt, LongAt; USBD_STATUS Status; } Cases[] =
    {
        {"no channel", Never, 0, 0, USBD_STATUS_INSUFFICIENT_RESOURCES},
        {"nothing is mapped", AtOnce, 1, 0, USBD_STATUS_INTERNAL_HC_ERROR},
        {"nothing is mapped, later", Later, 1, 0, USBD_STATUS_INTERNAL_HC_ERROR},
        {"nothing is mapped the second time", AtOnce, 2, 0, USBD_STATUS_INTERNAL_HC_ERROR},
        {"more is mapped than there is", AtOnce, 0, 1, USBD_STATUS_INTERNAL_HC_ERROR},
        {"more is mapped than is left", Later, 0, 2, USBD_STATUS_INTERNAL_HC_ERROR},
    };
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 0x100000);
        Answer = Cases[i].Answer;
        ZeroAt = Cases[i].ZeroAt;
        LongAt = Cases[i].LongAt;
        Pattern = Contiguous;
        Queue(0, 100, 3 * PAGE_SIZE, TRUE, FALSE);
        if (Answer == Later)
            RunChannel();
        USBPORT_WorkerThreadHandler(&Fdo);
        Flush();
        HOST_CHECK_MSG(Requests[0].Ended == 1 && Requests[0].Urb.UrbHeader.Status == Cases[i].Status && !Submitted, "%s: status 0x%x, sent %u",
                       Cases[i].Name, (unsigned)Requests[0].Urb.UrbHeader.Status, (unsigned)Submitted);
        HOST_CHECK_MSG(!strstr(Calls, "free") == (Cases[i].Answer == Never), "%s: %s", Cases[i].Name, Calls);
        CheckIdle(0, Cases[i].Name);
        HOST_CHECK(PoolBlocks == 1);

        /* The next one goes */
        ZeroAt = LongAt = MapCount = 0;
        Answer = AtOnce;
        Queue(1, 0, 100, TRUE, FALSE);
        HOST_CHECK(Submitted == 1);
        Complete(0, USBD_STATUS_SUCCESS, 100);
        Flush();
        HOST_CHECK(Requests[1].Ended == 1);
    }

    /* Several that all fail */
    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 0x100000);
    Answer = Later;
    for (i = 0; i < 4; i++)
        Queue(i, 0, 100, TRUE, FALSE);
    Answer = Never;
    RunChannel();
    Flush();
    for (i = 0; i < 4; i++)
    {
        HOST_CHECK_MSG(Requests[i].Ended == (i != 0) && (!i || Requests[i].Urb.UrbHeader.Status == USBD_STATUS_INSUFFICIENT_RESOURCES),
                       "request %u of several without a channel", (unsigned)i);
    }
    HOST_CHECK(Submitted == 1);
    FinishAll(0, 100);
    CheckIdle(0, "several without a channel");
}

/* A request that is aborted while it waits for its map registers is not sent when they come */
static VOID TestAborted(VOID)
{
    ULONG i;

    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 0x100000);
    Answer = Later;
    Pattern = Contiguous;
    Queue(0, 0, 2 * PAGE_SIZE, TRUE, FALSE);
    Queue(1, 0, 100, TRUE, FALSE);
    USBPORT_AbortEndpoint(&Fdo, Endpoint, NULL);
    HOST_CHECK(!Requests[0].Ended);
    HOST_CHECK(RunChannel() && RunChannel());
    for (i = 0; i < 4; i++)
    {
        USBPORT_WorkerThreadHandler(&Fdo);
        NextFrame();
        Flush();
    }
    for (i = 0; i < 2; i++)
        HOST_CHECK_MSG(Requests[i].Ended == 1 && Requests[i].Urb.UrbHeader.Status == USBD_STATUS_CANCELED, "aborted request %u: %u, 0x%x",
                       (unsigned)i, (unsigned)Requests[i].Ended, (unsigned)Requests[i].Urb.UrbHeader.Status);
    HOST_CHECK_MSG(!Submitted, "an aborted request is sent");
    CheckIdle(0, "aborted");
    HOST_CHECK(PoolBlocks == 1);
}

static ULONG Notified;

static VOID Notify(ULONG Index, ULONG Offset, UCHAR Value, ULONG Length)
{
    PUCHAR Buffer = (PUCHAR)Lists[Index]->MappedSystemVa + Offset;

    memset(Buffer, Value, Length);
    Notified = USBPORT_NotifyDoubleBuffer(Controller.Miniport, Parameters[Index], Buffer, Length);
}

/* The miniport puts data into the buffer of a read. The map registers do not have it, so it has to survive their flush */
static VOID TestDoubleBuffers(VOID)
{
    ULONG High, i;

    for (High = 0; High < 2; High++)
    {
        Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 0x100000);
        Pattern = Contiguous;
        StaleFlush = TRUE;
        Queue(0, 300, 1000, TRUE, High);
        Notify(0, 0, 0x44, 10);
        Notify(0, 500, 0x55, 30);
        Notify(0, 990, 0x66, 10);
        /* A later one lies over an earlier one */
        Notify(0, 510, 0x77, 5);
        Complete(0, USBD_STATUS_SUCCESS, 1000);
        Flush();
        for (i = 0; i < 1000; i++)
        {
            UCHAR Expected = i < 10 ? 0x44 : i >= 990 ? 0x66 : i >= 510 && i < 515 ? 0x77 : i >= 500 && i < 530 ? 0x55 : 0x33;

            if (Memory[300 + i] != Expected)
            {
                HOST_CHECK_MSG(FALSE, "high %u: byte %u of the buffer is 0x%x, not 0x%x", (unsigned)High, (unsigned)i, Memory[300 + i], Expected);
                break;
            }
        }
        HOST_CHECK(Memory[299] == FILL && Memory[1300] == FILL && Requests[0].Ended == 1);
        HOST_CHECK_MSG(PoolBlocks == 1, "%d blocks are left", (int)PoolBlocks - 1);
        USBPORT_FreeKeptBuffers(&Fdo, TRUE);
    }

    /* The parts of a long read have one buffer */
    Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 512);
    Pattern = Contiguous;
    StaleFlush = TRUE;
    Queue(0, 0, 1300, TRUE, FALSE);
    for (i = 0; i < 3; i++)
    {
        HOST_CHECK(Submitted == i + 1 && !Requests[0].Ended);
        if (Submitted != i + 1)
            return;
        Notify(i, 7, 0x40 + i, 3);
        Complete(i, USBD_STATUS_SUCCESS, i == 2 ? 276 : 512);
        Flush();
        USBPORT_WorkerThreadHandler(&Fdo);
    }
    for (i = 0; i < 3; i++)
        HOST_CHECK_MSG(Memory[i * 512 + 6] == 0x33 && Memory[i * 512 + 7] == 0x40 + i && Memory[i * 512 + 9] == 0x40 + i &&
                       Memory[i * 512 + 10] == 0x33, "part %u: the byte is 0x%x", (unsigned)i, Memory[i * 512 + 7]);
    HOST_CHECK(Requests[0].Ended == 1 && PoolBlocks == 1);

    /* Nothing to keep: a write, no bytes, more than there are, no memory */
    for (i = 0; i < 4; i++)
    {
        Start(USB_MINIPORT_VERSION_EHCI, USB_ENDPOINT_TYPE_BULK, 64, 0x100000);
        Queue(0, 0, 100, i != 0, FALSE);
        if (i == 3)
            HostPoolFailAfter = 0;
        Notified = 1;
        Notify(0, 0, 0x44, i == 1 ? 0 : i == 2 ? 101 : 10);
        HOST_CHECK_MSG(!Notified && PoolBlocks == 2, "case %u: %u bytes are kept, %d blocks", (unsigned)i, (unsigned)Notified,
                       (int)PoolBlocks);
        HostPoolFailAfter = -1;
        Complete(0, USBD_STATUS_SUCCESS, 100);
        Flush();
        HOST_CHECK(PoolBlocks == 1 && Requests[0].Ended == 1);
    }
}

int main(void)
{
    TestElements();
    TestPackets();
    TestOneAtATime();
    TestFailures();
    TestCancelled();
    TestAborted();
    TestClosedPipe();
    TestDoubleBuffers();
    CheckLockOrder();
    Stop();
    return HOST_CHECK_DONE();
}
