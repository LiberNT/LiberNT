/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests for a DMA channel: order, map registers, waiting, growth and cancellation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dmastubs.h"

typedef struct
{
    DEVICE_OBJECT Device;
    IRP Irp;
    UCHAR Context[DMA_TRANSFER_CONTEXT_SIZE_V1];
    PVOID Base;
    ULONG Calls, Order;
    IO_ALLOCATION_ACTION Action;
    VOID (*InRoutine)(VOID);
} REQUEST;

static ULONG Orders;

static IO_ALLOCATION_ACTION NTAPI Granted(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    REQUEST *Request = Context;

    HOST_CHECK(KeGetCurrentIrql() == DISPATCH_LEVEL);
    HOST_CHECK_MSG(!LocksHeld, "the routine runs with %u locks held", LocksHeld);
    HOST_CHECK(DeviceObject == &Request->Device && Irp == &Request->Irp);
    Request->Base = MapRegisterBase;
    Request->Calls++;
    Request->Order = ++Orders;
    if (Request->InRoutine)
        Request->InRoutine();
    return Request->Action;
}

static REQUEST *NewRequest(IO_ALLOCATION_ACTION Action)
{
    REQUEST *Request = calloc(1, sizeof(*Request));

    Request->Device.CurrentIrp = &Request->Irp;
    Request->Action = Action;
    return Request;
}

static NTSTATUS Ask(PDMA_ADAPTER Adapter, REQUEST *Request, ULONG Registers)
{
    KIRQL Irql = KeGetCurrentIrql();
    NTSTATUS Status = Adapter->DmaOperations->AllocateAdapterChannel(Adapter, &Request->Device, Registers, Granted, Request);

    HOST_CHECK(KeGetCurrentIrql() == Irql);
    HOST_CHECK(!LocksHeld);
    return Status;
}

static NTSTATUS AskEx(PDMA_ADAPTER Adapter, REQUEST *Request, ULONG Registers, ULONG Flags, BOOLEAN Routine, PVOID *Base)
{
    NTSTATUS Status;

    HOST_CHECK(Adapter->DmaOperations->InitializeDmaTransferContext(Adapter, Request->Context) == STATUS_SUCCESS);
    Status = Adapter->DmaOperations->AllocateAdapterChannelEx(Adapter, &Request->Device, Request->Context, Registers, Flags,
                                                              Routine ? Granted : NULL, Request, Base);
    HOST_CHECK(!LocksHeld);
    return Status;
}

static VOID FreeChannel(PDMA_ADAPTER Adapter)
{
    Adapter->DmaOperations->FreeAdapterChannel(Adapter);
    HOST_CHECK(!LocksHeld);
}

static VOID FreeRegisters(PDMA_ADAPTER Adapter, REQUEST *Request, ULONG Registers)
{
    HOST_CHECK(Request->Calls == 1 && Request->Base);
    Adapter->DmaOperations->FreeMapRegisters(Adapter, Request->Base, Registers);
    HOST_CHECK(!LocksHeld);
}

/* The pool starts with 16 registers in one piece: without memory a request for all of them needs every one to be free */
static VOID CheckAllFree(PDMA_ADAPTER Adapter, ULONG Line)
{
    REQUEST *Request = NewRequest(DeallocateObject);
    LONG FailAfter = ContiguousFailAfter;

    ContiguousFailAfter = 0;
    HOST_CHECK(Ask(Adapter, Request, 16) == STATUS_SUCCESS);
    ContiguousFailAfter = FailAfter;
    HOST_CHECK_MSG(Request->Calls == 1, "line %u: the channel or its registers are not free", Line);
}

static VOID CheckActions(KIRQL Irql)
{
    PDMA_ADAPTER Adapter;
    REQUEST *Request;

    InitializeDma();
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    HostIrql = Irql;
    Request = NewRequest(DeallocateObject);
    HOST_CHECK(Ask(Adapter, Request, 3) == STATUS_SUCCESS && Request->Calls == 1 && Request->Base);
    CheckAllFree(Adapter, __LINE__);

    Request = NewRequest(DeallocateObjectKeepRegisters);
    HOST_CHECK(Ask(Adapter, Request, 3) == STATUS_SUCCESS && Request->Calls == 1 && Request->Base);
    HOST_CHECK(ChannelIsFree(Adapter));
    FreeRegisters(Adapter, Request, 3);
    CheckAllFree(Adapter, __LINE__);

    Request = NewRequest(KeepObject);
    HOST_CHECK(Ask(Adapter, Request, 3) == STATUS_SUCCESS && Request->Calls == 1 && Request->Base);
    HOST_CHECK(!ChannelIsFree(Adapter));
    FreeChannel(Adapter);
    CheckAllFree(Adapter, __LINE__);

    Request = NewRequest(DeallocateObject);
    HOST_CHECK(Ask(Adapter, Request, 0) == STATUS_SUCCESS && Request->Calls == 1 && !Request->Base);
}

static VOID TestActions(VOID)
{
    CheckActions(DISPATCH_LEVEL);
}

static VOID TestActionsAtPassiveLevel(VOID)
{
    CheckActions(PASSIVE_LEVEL);
}

static VOID TestWithoutRegisters(VOID)
{
    PDMA_ADAPTER Adapter;
    REQUEST *Request;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(64, TRUE, 15 * PAGE_SIZE), NULL);
    Request = NewRequest(DeallocateObjectKeepRegisters);
    HOST_CHECK(Ask(Adapter, Request, 16) == STATUS_SUCCESS && Request->Calls == 1 && !Request->Base);
    Request = NewRequest(KeepObject);
    HOST_CHECK(Ask(Adapter, Request, 16) == STATUS_SUCCESS && Request->Calls == 1 && !Request->Base);
    Adapter->DmaOperations->FreeMapRegisters(Adapter, NULL, 16);
    FreeChannel(Adapter);
    HOST_CHECK(ChannelIsFree(Adapter));
}

static VOID TestTooManyRegisters(VOID)
{
    PDMA_ADAPTER Adapter;
    REQUEST *First, *Request;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 3 * PAGE_SIZE), NULL);
    Request = NewRequest(DeallocateObject);
    HOST_CHECK(Ask(Adapter, Request, 5) == STATUS_INSUFFICIENT_RESOURCES && !Request->Calls);
    HOST_CHECK(ChannelIsFree(Adapter));

    First = NewRequest(KeepObject);
    HOST_CHECK(Ask(Adapter, First, 4) == STATUS_SUCCESS && First->Calls == 1);
    HOST_CHECK(Ask(Adapter, Request, 5) == STATUS_INSUFFICIENT_RESOURCES);
    FreeChannel(Adapter);
    HOST_CHECK_MSG(!Request->Calls, "a request beyond the limit is granted");
    HOST_CHECK(ChannelIsFree(Adapter));
}

static VOID TestChannelOrder(VOID)
{
    REQUEST *Requests[6];
    PDMA_ADAPTER Adapter;
    ULONG i;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
    {
        Requests[i] = NewRequest(i == 0 || i == 3 ? KeepObject : (i == 2 ? DeallocateObjectKeepRegisters : DeallocateObject));
        HOST_CHECK(Ask(Adapter, Requests[i], i == 4 ? 0 : 2) == STATUS_SUCCESS);
        HOST_CHECK(Requests[i]->Calls == (i == 0));
    }

    FreeChannel(Adapter);
    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
        HOST_CHECK(Requests[i]->Calls == (i < 4) && (i >= 4 || Requests[i]->Order == i + 1));
    FreeChannel(Adapter);
    HOST_CHECK(Requests[4]->Order == 5 && !Requests[4]->Base && Requests[5]->Order == 6 && Requests[5]->Base);
    HOST_CHECK(ChannelIsFree(Adapter));
    FreeRegisters(Adapter, Requests[2], 2);
    CheckAllFree(Adapter, __LINE__);
}

static VOID TestLongQueue(VOID)
{
    REQUEST *Last = NULL, *First = NewRequest(KeepObject);
    PDMA_ADAPTER Adapter;
    ULONG i;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    HOST_CHECK(Ask(Adapter, First, 2) == STATUS_SUCCESS);
    for (i = 0; i < 20000; i++)
    {
        Last = NewRequest(DeallocateObject);
        if (Ask(Adapter, Last, 2) != STATUS_SUCCESS || Last->Calls)
            HostFail("request %u", i);
    }
    FreeChannel(Adapter);
    HOST_CHECK(Last->Calls == 1 && Last->Order == 20001);
    CheckAllFree(Adapter, __LINE__);
}

static PDMA_ADAPTER NestedAdapter;
static REQUEST *NestedRequest;

static VOID AskAgain(VOID)
{
    HOST_CHECK(Ask(NestedAdapter, NestedRequest, 2) == STATUS_SUCCESS);
    HOST_CHECK(!NestedRequest->Calls);
}

static VOID TestRequestFromRoutine(VOID)
{
    REQUEST *Request = NewRequest(DeallocateObject);

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    NestedAdapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    NestedRequest = NewRequest(DeallocateObject);
    Request->InRoutine = AskAgain;
    HOST_CHECK(Ask(NestedAdapter, Request, 2) == STATUS_SUCCESS);
    HOST_CHECK(Request->Order == 1 && NestedRequest->Order == 2);
    CheckAllFree(NestedAdapter, __LINE__);
}

static VOID FreeFromRoutine(VOID)
{
    FreeChannel(NestedAdapter);
}

static VOID TestFreeFromRoutine(VOID)
{
    REQUEST *Request = NewRequest(KeepObject);

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    NestedAdapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    Request->InRoutine = FreeFromRoutine;
    HOST_CHECK(Ask(NestedAdapter, Request, 2) == STATUS_SUCCESS && Request->Calls == 1);
    CheckAllFree(NestedAdapter, __LINE__);
}

/* Three adapters wait for registers of one pool: they are served in the order they came, the first one first */
static VOID TestRegisterOrder(VOID)
{
    REQUEST *Holder = NewRequest(DeallocateObjectKeepRegisters), *Second = NewRequest(DeallocateObjectKeepRegisters);
    REQUEST *Big = NewRequest(KeepObject), *Small = NewRequest(DeallocateObject), *Late = NewRequest(DeallocateObject);
    PDMA_ADAPTER Adapters[4];
    ULONG i;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    for (i = 0; i < 4; i++)
        Adapters[i] = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);

    ContiguousFailAfter = 0;
    HOST_CHECK(Ask(Adapters[0], Holder, 10) == STATUS_SUCCESS && Holder->Calls == 1);
    HOST_CHECK(Ask(Adapters[0], Second, 4) == STATUS_SUCCESS && Second->Calls == 1);
    HOST_CHECK(Ask(Adapters[1], Big, 8) == STATUS_SUCCESS && !Big->Calls);
    HOST_CHECK(Ask(Adapters[2], Small, 1) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Small->Calls, "a small request overtakes one that waits");
    HOST_CHECK(Ask(Adapters[3], Late, 2) == STATUS_SUCCESS && !Late->Calls);
    HOST_CHECK(!ChannelIsFree(Adapters[1]) && !ChannelIsFree(Adapters[2]));

    FreeRegisters(Adapters[0], Second, 4);
    HOST_CHECK(!Big->Calls && !Small->Calls && !Late->Calls);
    FreeRegisters(Adapters[0], Holder, 10);
    HOST_CHECK(Big->Calls == 1 && Small->Calls == 1 && Late->Calls == 1);
    HOST_CHECK(Big->Order < Small->Order && Small->Order < Late->Order);
    HOST_CHECK(ChannelIsFree(Adapters[2]) && ChannelIsFree(Adapters[3]));
    FreeChannel(Adapters[1]);
    CheckAllFree(Adapters[0], __LINE__);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HostIrql = DISPATCH_LEVEL;
    CheckAllFree(Adapters[1], __LINE__);
}

static VOID TestWorker(VOID)
{
    REQUEST *Holder = NewRequest(DeallocateObjectKeepRegisters), *Waiting[3];
    PDMA_ADAPTER Adapters[4];
    ULONG i;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    for (i = 0; i < 4; i++)
        Adapters[i] = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    ContiguousFailAfter = 0;
    HOST_CHECK(Ask(Adapters[3], Holder, 16) == STATUS_SUCCESS && Holder->Calls == 1);
    for (i = 0; i < 3; i++)
    {
        Waiting[i] = NewRequest(DeallocateObjectKeepRegisters);
        HOST_CHECK(Ask(Adapters[i], Waiting[i], 16) == STATUS_SUCCESS && !Waiting[i]->Calls);
    }

    HOST_CHECK(HostQueuedWorkItems() != 0);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(HostIrql == PASSIVE_LEVEL && !Waiting[0]->Calls);

    HostIrql = DISPATCH_LEVEL;
    ContiguousFailAfter = -1;
    FreeRegisters(Adapters[3], Holder, 16);
    HOST_CHECK(Waiting[0]->Calls == 1 && !Waiting[1]->Calls);
    Holder = NewRequest(DeallocateObjectKeepRegisters);
    HOST_CHECK(Ask(Adapters[3], Holder, 1) == STATUS_SUCCESS && !Holder->Calls);
    HOST_CHECK_MSG(HostQueuedWorkItems() != 0, "nobody looks for memory for a request that waits");
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Waiting[1]->Calls == 1 && Waiting[2]->Calls == 1 && Holder->Calls == 1);
    HOST_CHECK(Waiting[1]->Order < Waiting[2]->Order && Waiting[2]->Order < Holder->Order);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL && HostQueuedWorkItems() == 0);

    HostIrql = DISPATCH_LEVEL;
    for (i = 0; i < 3; i++)
        FreeRegisters(Adapters[i], Waiting[i], 16);
    FreeRegisters(Adapters[3], Holder, 1);
    CheckAllFree(Adapters[0], __LINE__);
}

/* The next request of a channel finds no registers when the channel is given back */
static VOID TestWaitAfterFree(VOID)
{
    REQUEST *Holder = NewRequest(DeallocateObjectKeepRegisters), *First = NewRequest(KeepObject);
    REQUEST *Next = NewRequest(DeallocateObject), *Last = NewRequest(DeallocateObject);
    PDMA_ADAPTER Adapter, Other;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    Other = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    HOST_CHECK(Ask(Adapter, First, 0) == STATUS_SUCCESS && First->Calls == 1);
    HOST_CHECK(Ask(Adapter, Next, 8) == STATUS_SUCCESS && Ask(Adapter, Last, 0) == STATUS_SUCCESS);
    ContiguousFailAfter = 0;
    HOST_CHECK(Ask(Other, Holder, 10) == STATUS_SUCCESS && Holder->Calls == 1);
    FreeChannel(Adapter);
    HOST_CHECK(!Next->Calls && !Last->Calls);
    ContiguousFailAfter = -1;
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK_MSG(Next->Calls == 1 && Last->Calls == 1, "the request waits although there is memory");
    HOST_CHECK(Next->Base && !Last->Base && Next->Order < Last->Order);
    HostIrql = DISPATCH_LEVEL;
    FreeRegisters(Other, Holder, 10);
    CheckAllFree(Adapter, __LINE__);
}

/* Another processor takes the new registers before the one that added them gets the lock again */
static PDMA_ADAPTER ThiefAdapter;
static ULONG Thefts;

static VOID Steal(VOID)
{
    REQUEST *Request = NewRequest(DeallocateObjectKeepRegisters);

    if (!Thefts)
        return;
    Thefts--;
    HOST_CHECK(Ask(ThiefAdapter, Request, 16) == STATUS_SUCCESS);
    OnLockReleased = Steal;
}

static VOID TestTheft(VOID)
{
    REQUEST *Request = NewRequest(DeallocateObjectKeepRegisters);
    PDMA_ADAPTER Adapter;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    ThiefAdapter = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    Thefts = 6;
    OnLockReleased = Steal;
    HOST_CHECK(Ask(Adapter, Request, 16) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Request->Calls == 1, "the request waits after %u thefts", 6 - Thefts);
    HOST_CHECK_MSG(!Thefts, "%u thefts did not happen", Thefts);
    OnLockReleased = NULL;
    FreeRegisters(Adapter, Request, 16);
}

/* Registers that a routine gives back are free only once, even when another processor takes them at once */
static VOID TestFreedOnce(VOID)
{
    REQUEST *Holder = NewRequest(DeallocateObjectKeepRegisters), *Waiting = NewRequest(DeallocateObject);
    REQUEST *Probe = NewRequest(DeallocateObjectKeepRegisters);
    PDMA_ADAPTER Adapter;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    ThiefAdapter = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    ContiguousFailAfter = 0;
    HOST_CHECK(Ask(Adapter, Holder, 16) == STATUS_SUCCESS && Holder->Calls == 1);
    HOST_CHECK(Ask(Adapter, Waiting, 16) == STATUS_SUCCESS && !Waiting->Calls);
    Thefts = 1;
    OnLockReleased = Steal;
    FreeRegisters(Adapter, Holder, 16);
    OnLockReleased = NULL;
    HOST_CHECK(Waiting->Calls == 1);
    HOST_CHECK(Ask(Adapter, Probe, 16) == STATUS_SUCCESS);
    HOST_CHECK_MSG(!Probe->Calls, "registers in use are granted a second time");
}

static VOID TestReservedBuffer(VOID)
{
    REQUEST *Request = NewRequest(DeallocateObjectKeepRegisters), *Next = NewRequest(DeallocateObjectKeepRegisters);
    PDMA_ADAPTER Adapter;
    PHYSICAL_ADDRESS Address;
    PVOID Buffer;

    LoaderBuffer = 0x40000;
    HalpReserveMapBuffers(NULL);
    ContiguousFailAfter = 0;
    InitializeDma();
    HOST_CHECK(IoMappings == 1);
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    HOST_CHECK(Adapter && !GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL));
    HOST_CHECK(Ask(Adapter, Request, 16) == STATUS_SUCCESS && Request->Calls == 1);
    HOST_CHECK(Ask(Adapter, Next, 1) == STATUS_SUCCESS && !Next->Calls);
    HOST_CHECK(IoMappings == 1);

    ContiguousFailAfter = -1;
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(Next->Calls == 1 && IoMappings == 1);
    Buffer = Adapter->DmaOperations->AllocateCommonBuffer(Adapter, PAGE_SIZE, &Address, TRUE);
    HOST_CHECK(Buffer != NULL && Address.QuadPart > 0x50000);
}

static VOID TestReservedBufferNotMapped(VOID)
{
    REQUEST *Requests[2];
    PDMA_ADAPTER Adapter;
    ULONG i;

    LoaderBuffer = 0x40000;
    HalpReserveMapBuffers(NULL);
    IoMappingFails = TRUE;
    InitializeDma();
    HOST_CHECK(!IoMappings && ContiguousBlocks() == 2);
    IoMappingFails = FALSE;
    ContiguousFailAfter = 0;
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    for (i = 0; i < 2; i++)
    {
        Requests[i] = NewRequest(DeallocateObjectKeepRegisters);
        HOST_CHECK(Ask(Adapter, Requests[i], 16) == STATUS_SUCCESS && Requests[i]->Calls == 1);
    }
    HOST_CHECK(IoMappings == 1);
}

static VOID TestNoReservedBuffer(VOID)
{
    HalpReserveMapBuffers(NULL);
    InitializeDma();
    HOST_CHECK(!IoMappings && ContiguousBlocks() == 2);
    HOST_CHECK(GetAdapter(MasterDescription(24, FALSE, PAGE_SIZE), NULL) != NULL);
}

/* The low pool has 64 places, one of them is lost between two buffers */
static VOID TestLowPoolIsLimited(VOID)
{
    REQUEST *Requests[6];
    PDMA_ADAPTER Adapter;
    ULONG Counts[] = {16, 16, 16, 13}, i, Buffers;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    for (i = 0; i < RTL_NUMBER_OF(Counts); i++)
    {
        Requests[i] = NewRequest(DeallocateObjectKeepRegisters);
        HOST_CHECK(Ask(Adapter, Requests[i], Counts[i]) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Requests[i]->Calls == 1, "request %u for %u registers waits", i, Counts[i]);
    }

    Buffers = ContiguousBlocks();
    HOST_CHECK(Buffers == 5);
    Requests[4] = NewRequest(DeallocateObjectKeepRegisters);
    HOST_CHECK(Ask(Adapter, Requests[4], 14) == STATUS_SUCCESS && !Requests[4]->Calls);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(!Requests[4]->Calls);
    HOST_CHECK_MSG(ContiguousBlocks() == Buffers, "%u buffers are lost", ContiguousBlocks() - Buffers);
    HostIrql = DISPATCH_LEVEL;
    FreeRegisters(Adapter, Requests[1], 16);
    HOST_CHECK(Requests[4]->Calls == 1);
}

/* 14 entries are left, but a new buffer needs one more for the gap in front of it: the buffer goes back */
static VOID TestLowPoolGap(VOID)
{
    REQUEST *Requests[4];
    PDMA_ADAPTER Adapter;
    ULONG i, Buffers;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    for (i = 0; i < 3; i++)
    {
        Requests[i] = NewRequest(DeallocateObjectKeepRegisters);
        HOST_CHECK(Ask(Adapter, Requests[i], 16) == STATUS_SUCCESS && Requests[i]->Calls == 1);
    }
    Buffers = ContiguousBlocks();
    Requests[3] = NewRequest(DeallocateObjectKeepRegisters);
    HOST_CHECK(Ask(Adapter, Requests[3], 14) == STATUS_SUCCESS && !Requests[3]->Calls);
    HOST_CHECK_MSG(ContiguousBlocks() == Buffers, "%u buffers are lost", ContiguousBlocks() - Buffers);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(!Requests[3]->Calls && ContiguousBlocks() == Buffers);
    HostIrql = DISPATCH_LEVEL;
    FreeRegisters(Adapter, Requests[1], 16);
    HOST_CHECK(Requests[3]->Calls == 1 && Requests[3]->Base == Requests[1]->Base);
}

static VOID TestReservedBufferDoesNotFit(VOID)
{
    PDMA_ADAPTER Adapter;
    REQUEST *Request;
    ULONG i;

    LoaderBuffer = 0x40000;
    HalpReserveMapBuffers(NULL);
    IoMappingFails = TRUE;
    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    for (i = 0; i < 3; i++)
    {
        Request = NewRequest(DeallocateObjectKeepRegisters);
        HOST_CHECK(Ask(Adapter, Request, 16) == STATUS_SUCCESS && Request->Calls == 1);
    }
    IoMappingFails = FALSE;
    Request = NewRequest(DeallocateObjectKeepRegisters);
    HOST_CHECK(Ask(Adapter, Request, 14) == STATUS_SUCCESS && !Request->Calls);
    HOST_CHECK_MSG(!IoMappings, "a buffer that found no place stays mapped");
}

static VOID TestHighPoolGrows(VOID)
{
    static REQUEST *Requests[1024];
    PDMA_ADAPTER Adapter;
    ULONG Round, i, Buffers = 0;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(32, FALSE, PAGE_SIZE), NULL);
    for (Round = 0; Round < 3; Round++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
        {
            Requests[i] = NewRequest(DeallocateObjectKeepRegisters);
            if (Ask(Adapter, Requests[i], 2) != STATUS_SUCCESS || Requests[i]->Calls != 1)
                HostFail("request %u waits", i);
        }
        for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
            Adapter->DmaOperations->FreeMapRegisters(Adapter, Requests[i]->Base, 2);
        HOST_CHECK(!Round || ContiguousBlocks() == Buffers);
        Buffers = ContiguousBlocks();
    }
    HOST_CHECK(HostQueuedWorkItems() == 0);
}

/* Little memory is better than none: a buffer for the request alone */
static VOID TestSmallGrowth(VOID)
{
    REQUEST *First = NewRequest(DeallocateObjectKeepRegisters), *Second = NewRequest(DeallocateObjectKeepRegisters);
    PDMA_ADAPTER Adapter;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(32, FALSE, 15 * PAGE_SIZE), NULL);
    ContiguousLargest = 4 * PAGE_SIZE;
    HOST_CHECK(Ask(Adapter, First, 16) == STATUS_SUCCESS && First->Calls == 1);
    HOST_CHECK(Ask(Adapter, Second, 4) == STATUS_SUCCESS && Second->Calls == 1);
    HOST_CHECK(LastContiguous.Bytes == 4 * PAGE_SIZE);
}

static VOID TestTransferContext(VOID)
{
    UCHAR Context[DMA_TRANSFER_CONTEXT_SIZE_V1 + 1];
    REQUEST *Request = NewRequest(DeallocateObject);
    PDMA_ADAPTER Adapter;
    PDMA_OPERATIONS Operations;
    PVOID Base = (PVOID)1;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;

    memset(Context, 0xEE, sizeof(Context));
    HOST_CHECK(Operations->InitializeDmaTransferContext(Adapter, Context) == STATUS_SUCCESS);
    HOST_CHECK(Context[0] == DMA_TRANSFER_CONTEXT_VERSION1 && Context[DMA_TRANSFER_CONTEXT_SIZE_V1] == 0xEE);
    HOST_CHECK(Operations->InitializeDmaTransferContext(Adapter, NULL) == STATUS_INVALID_PARAMETER);

#define ASK(Context, Flags, Routine, Base) \
    Operations->AllocateAdapterChannelEx(Adapter, &Request->Device, Context, 1, Flags, Routine, Request, Base)
    HOST_CHECK(ASK(NULL, 0, Granted, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(ASK(Context, 0, NULL, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(ASK(Context, 0, NULL, &Base) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(ASK(Context, 0, Granted, &Base) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(ASK(Context, DMA_SYNCHRONOUS_CALLBACK, NULL, NULL) == STATUS_INVALID_PARAMETER);
    Context[0] = 2;
    HOST_CHECK(ASK(Context, 0, Granted, NULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!Request->Calls);
    HOST_CHECK(ChannelIsFree(Adapter));
}

static VOID TestSynchronous(VOID)
{
    REQUEST *Request = NewRequest(DeallocateObjectKeepRegisters), *Holder = NewRequest(KeepObject);
    PDMA_ADAPTER Adapter, Other;
    PVOID Base = NULL;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    Other = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);

    HOST_CHECK(AskEx(Adapter, Request, 4, DMA_SYNCHRONOUS_CALLBACK, TRUE, &Base) == STATUS_SUCCESS);
    HOST_CHECK(Request->Calls == 1 && Base == Request->Base);
    FreeRegisters(Adapter, Request, 4);

    HOST_CHECK(AskEx(Adapter, Request, 17, DMA_SYNCHRONOUS_CALLBACK, TRUE, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Ask(Adapter, Holder, 4) == STATUS_SUCCESS);
    HOST_CHECK(AskEx(Adapter, Request, 1, DMA_SYNCHRONOUS_CALLBACK, TRUE, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Request->Calls == 1);

    ContiguousFailAfter = 0;
    Request = NewRequest(DeallocateObject);
    HOST_CHECK(AskEx(Other, Request, 16, DMA_SYNCHRONOUS_CALLBACK, TRUE, NULL) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Request->Calls && ChannelIsFree(Other));
    FreeChannel(Adapter);
    HOST_CHECK_MSG(!Request->Calls, "a refused request is granted later");
    CheckAllFree(Other, __LINE__);
}

static VOID TestSynchronousWithoutRoutine(VOID)
{
    REQUEST *Request = NewRequest(DeallocateObject), *Next = NewRequest(DeallocateObject);
    IO_ALLOCATION_ACTION Actions[] = {DeallocateObject, DeallocateObjectKeepRegisters};
    PDMA_ADAPTER Adapter;
    PVOID Base;
    ULONG i;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    for (i = 0; i < RTL_NUMBER_OF(Actions); i++)
    {
        Base = NULL;
        HOST_CHECK(AskEx(Adapter, Request, 4, DMA_SYNCHRONOUS_CALLBACK, FALSE, &Base) == STATUS_SUCCESS && Base);
        HOST_CHECK(!Request->Calls && !ChannelIsFree(Adapter));
        HOST_CHECK(Ask(Adapter, Next, 1) == STATUS_SUCCESS && Next->Calls == i);
        Adapter->DmaOperations->FreeAdapterObject(Adapter, KeepObject);
        HOST_CHECK(Next->Calls == i);
        Adapter->DmaOperations->FreeAdapterObject(Adapter, Actions[i]);
        HOST_CHECK(Next->Calls == i + 1 && ChannelIsFree(Adapter));
        if (Actions[i] == DeallocateObjectKeepRegisters && Base)
            Adapter->DmaOperations->FreeMapRegisters(Adapter, Base, 4);
        CheckAllFree(Adapter, __LINE__);
    }
    HOST_CHECK(LiveObjects() == 1);
}

static VOID TestCancel(VOID)
{
    REQUEST *Holder = NewRequest(KeepObject), *First = NewRequest(DeallocateObject), *Second = NewRequest(DeallocateObject);
    REQUEST *Third = NewRequest(DeallocateObject), *Never = NewRequest(DeallocateObject);
    PDMA_ADAPTER Adapter;
    PDMA_OPERATIONS Operations;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    Adapter = GetAdapter(MasterDescription(64, TRUE, 15 * PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;
    HOST_CHECK(AskEx(Adapter, Holder, 0, 0, TRUE, NULL) == STATUS_SUCCESS && Holder->Calls == 1);
    HOST_CHECK(AskEx(Adapter, First, 1, 0, TRUE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(AskEx(Adapter, Second, 1, 0, TRUE, NULL) == STATUS_SUCCESS);
    HOST_CHECK(AskEx(Adapter, Third, 1, 0, TRUE, NULL) == STATUS_SUCCESS);
    Operations->InitializeDmaTransferContext(Adapter, Never->Context);

    HOST_CHECK(!Operations->CancelAdapterChannel(Adapter, &Never->Device, Never->Context));
    HOST_CHECK(!Operations->CancelAdapterChannel(Adapter, &Never->Device, NULL));
    HOST_CHECK(!Operations->CancelAdapterChannel(Adapter, &Holder->Device, Holder->Context));
    HOST_CHECK(Operations->CancelAdapterChannel(Adapter, &Second->Device, Second->Context));
    HOST_CHECK(!Operations->CancelAdapterChannel(Adapter, &Second->Device, Second->Context));
    FreeChannel(Adapter);
    HOST_CHECK(First->Calls == 1 && !Second->Calls && Third->Calls == 1);
    HOST_CHECK(!Operations->CancelAdapterChannel(Adapter, &Third->Device, Third->Context));
    HOST_CHECK(AskEx(Adapter, Second, 1, 0, TRUE, NULL) == STATUS_SUCCESS && Second->Calls == 1);
}

static VOID TestCancelWaitForRegisters(VOID)
{
    REQUEST *Holder = NewRequest(DeallocateObjectKeepRegisters), *Waiting = NewRequest(DeallocateObject);
    REQUEST *Behind = NewRequest(DeallocateObject), *Other = NewRequest(DeallocateObject);
    PDMA_ADAPTER Adapters[3];
    ULONG i;

    InitializeDma();
    HostIrql = DISPATCH_LEVEL;
    for (i = 0; i < 3; i++)
        Adapters[i] = GetAdapter(MasterDescription(24, FALSE, 15 * PAGE_SIZE), NULL);
    ContiguousFailAfter = 0;
    HOST_CHECK(Ask(Adapters[0], Holder, 10) == STATUS_SUCCESS && Holder->Calls == 1);
    HOST_CHECK(AskEx(Adapters[1], Waiting, 16, 0, TRUE, NULL) == STATUS_SUCCESS && !Waiting->Calls);
    HOST_CHECK(Ask(Adapters[1], Behind, 0) == STATUS_SUCCESS && !Behind->Calls);
    HOST_CHECK(Ask(Adapters[2], Other, 2) == STATUS_SUCCESS && !Other->Calls);

    HOST_CHECK(!Adapters[1]->DmaOperations->CancelAdapterChannel(Adapters[1], &Holder->Device, Holder->Context));
    HOST_CHECK_MSG(Adapters[1]->DmaOperations->CancelAdapterChannel(Adapters[1], &Waiting->Device, Waiting->Context),
                   "a request that waits for registers cannot be cancelled");
    HOST_CHECK(Behind->Calls == 1);
    FreeRegisters(Adapters[0], Holder, 10);
    HOST_CHECK_MSG(!Waiting->Calls, "a cancelled request is granted");
    HOST_CHECK(Other->Calls == 1);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    HOST_CHECK(!Waiting->Calls);
    HostIrql = DISPATCH_LEVEL;
    CheckAllFree(Adapters[1], __LINE__);
}

int main(void)
{
    RUN_CASE(TestActions);
    RUN_CASE(TestActionsAtPassiveLevel);
    RUN_CASE(TestWithoutRegisters);
    RUN_CASE(TestTooManyRegisters);
    RUN_CASE(TestChannelOrder);
    RUN_CASE(TestLongQueue);
    RUN_CASE(TestRequestFromRoutine);
    RUN_CASE(TestFreeFromRoutine);
    RUN_CASE(TestRegisterOrder);
    RUN_CASE(TestWorker);
    RUN_CASE(TestWaitAfterFree);
    RUN_CASE(TestTheft);
    RUN_CASE(TestFreedOnce);
    RUN_CASE(TestReservedBuffer);
    RUN_CASE(TestReservedBufferNotMapped);
    RUN_CASE(TestNoReservedBuffer);
    RUN_CASE(TestLowPoolIsLimited);
    RUN_CASE(TestLowPoolGap);
    RUN_CASE(TestReservedBufferDoesNotFit);
    RUN_CASE(TestHighPoolGrows);
    RUN_CASE(TestSmallGrowth);
    RUN_CASE(TestTransferContext);
    RUN_CASE(TestSynchronous);
    RUN_CASE(TestSynchronousWithoutRoutine);
    RUN_CASE(TestCancel);
    RUN_CASE(TestCancelWaitForRegisters);
    return HOST_CHECK_DONE();
}
