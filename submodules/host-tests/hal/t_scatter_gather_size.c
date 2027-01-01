/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A buffer of the reported size holds the whole scatter/gather list, and building it needs no more memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dmastubs.h"

#define PAGES 12
#define GUARD 0x5a

typedef struct
{
    MDL Mdl;
    PFN_NUMBER Pages[PAGES];
} CHUNK;

static CHUNK First, Second;
static PADAPTER_OBJECT Adapter;
static PDMA_OPERATIONS Operations;
static DEVICE_OBJECT Device;
static PSCATTER_GATHER_LIST List;
static ULONG Calls;
static UCHAR Buffer[4096];

static IO_ALLOCATION_ACTION NTAPI HoldChannel(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID MapRegisterBase, PVOID Context)
{
    return KeepObject;
}

static VOID NTAPI ListReady(PDEVICE_OBJECT DeviceObject, PIRP Irp, PSCATTER_GATHER_LIST ScatterGather, PVOID Context)
{
    HOST_CHECK(DeviceObject == &Device && Context == &Calls);
    List = ScatterGather;
    Calls++;
}

static VOID Describe(CHUNK *Chunk, ULONG_PTR Page, ULONG Offset, ULONG Bytes, CHUNK *Next)
{
    ULONG i;

    RtlZeroMemory(Chunk, sizeof(*Chunk));
    Chunk->Mdl.Size = sizeof(*Chunk);
    Chunk->Mdl.StartVa = (PVOID)Page;
    Chunk->Mdl.ByteOffset = Offset;
    Chunk->Mdl.ByteCount = Bytes;
    Chunk->Mdl.Next = Next ? &Next->Mdl : NULL;
    for (i = 0; i < PAGES; i++)
        Chunk->Pages[i] = (Page >> PAGE_SHIFT) + 3 * i;
}

static VOID CheckList(PCSTR Name, ULONG Size, ULONG Elements, ULONG Length)
{
    ULONG Total = 0, i;

    HOST_CHECK_MSG(Calls == 1, "%s: the driver was called %u times", Name, Calls);
    if (!List)
        return;
    HOST_CHECK_MSG(List->NumberOfElements == Elements, "%s: %u elements, not %u", Name, List->NumberOfElements, Elements);
    HOST_CHECK_MSG((PUCHAR)List >= Buffer && (PUCHAR)&List->Elements[List->NumberOfElements] <= Buffer + Size,
                   "%s: the list is not in the buffer of the caller", Name);
    for (i = 0; i < List->NumberOfElements; i++)
        Total += List->Elements[i].Length;
    HOST_CHECK_MSG(Total == Length, "%s: the list describes %u bytes, not %u", Name, Total, Length);
    for (i = Size; i < sizeof(Buffer) && Buffer[i] == GUARD; i++);
    HOST_CHECK_MSG(i == sizeof(Buffer), "%s: byte %u after a buffer of %u was written", Name, i, Size);
    HalPutScatterGatherList(Adapter, List, TRUE);
    HOST_CHECK(ChannelIsFree((PDMA_ADAPTER)Adapter));
}

static VOID Prepare(VOID)
{
    memset(Buffer, GUARD, sizeof(Buffer));
    List = NULL;
    Calls = 0;
}

static VOID TestCalculatedSize(ULONG Offset, ULONG Length)
{
    ULONG Allocated = HostPoolAllocations, Size = 0, Registers = 0, Elements;
    PUCHAR Va = (PUCHAR)MmGetMdlVirtualAddress(&First.Mdl) + Offset;
    CHAR Name[64];
    NTSTATUS Status;

    snprintf(Name, sizeof(Name), "offset %#x, %#x bytes", Offset, Length);
    Status = HalCalculateScatterGatherListSize(Adapter, &First.Mdl, Va, Length, &Size, &Registers);
    HOST_CHECK(Status == STATUS_SUCCESS && Size < sizeof(Buffer));
    Elements = Registers;
    HOST_CHECK(HalCalculateScatterGatherListSize(Adapter, NULL, Va, Length, &Size, NULL) == STATUS_SUCCESS);
    HOST_CHECK(HalCalculateScatterGatherListSize(Adapter, &First.Mdl, Va, Length, &Size, NULL) == STATUS_SUCCESS);

    Prepare();
    Status = HalBuildScatterGatherList(Adapter, &Device, &First.Mdl, Va, Length, ListReady, &Calls, TRUE, Buffer, Size - 1);
    HOST_CHECK_MSG(Status == STATUS_BUFFER_TOO_SMALL && !Calls, "%s: a short buffer gave %#x", Name, (unsigned)Status);

    Prepare();
    Status = HalBuildScatterGatherList(Adapter, &Device, &First.Mdl, Va, Length, ListReady, &Calls, TRUE, Buffer, Size);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: %#x", Name, (unsigned)Status);
    CheckList(Name, Size, Elements, Length);
    HOST_CHECK_MSG(HostPoolAllocations == Allocated, "%s: %u allocations with a buffer of the caller", Name,
                   HostPoolAllocations - Allocated);
}

static VOID TestTransferInfo(ULONG Version, ULONG Offset, ULONG Length, ULONG Elements)
{
    DMA_TRANSFER_INFO Info = {.Version = Version, .V2.LogicalPageCount = 0x55};
    UCHAR Context[DMA_TRANSFER_CONTEXT_SIZE_V1];
    CHAR Name[80];
    NTSTATUS Status;

    Operations->InitializeDmaTransferContext((PDMA_ADAPTER)Adapter, Context);
    snprintf(Name, sizeof(Name), "transfer info %u, offset %#x, %#x bytes", Version, Offset, Length);
    Status = Operations->GetDmaTransferInfo((PDMA_ADAPTER)Adapter, &First.Mdl, Offset, Length, TRUE, &Info);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: %#x", Name, (unsigned)Status);
    HOST_CHECK_MSG(Info.V1.MapRegisterCount == Elements && Info.V1.ScatterGatherElementCount == Elements, "%s: %u registers, %u elements",
                   Name, Info.V1.MapRegisterCount, Info.V1.ScatterGatherElementCount);
    HOST_CHECK(Info.V2.LogicalPageCount == (Version == DMA_TRANSFER_INFO_VERSION2 ? Elements : 0x55));
    HOST_CHECK(Info.V1.ScatterGatherListSize < sizeof(Buffer));

    Prepare();
    Status = Operations->BuildScatterGatherListEx((PDMA_ADAPTER)Adapter, &Device, Context, &First.Mdl, Offset, Length, 0, ListReady, &Calls, TRUE, Buffer,
                                          Info.V1.ScatterGatherListSize, NULL, NULL, NULL);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: a buffer of the reported %u bytes gave %#x", Name, Info.V1.ScatterGatherListSize,
                   (unsigned)Status);
    CheckList(Name, Info.V1.ScatterGatherListSize, Elements, Length);
}

static VOID TestQueued(VOID)
{
    static DEVICE_OBJECT Holder;
    ULONG Allocated = HostPoolAllocations, Freed = HostPoolFrees;
    NTSTATUS Status;

    Prepare();
    HOST_CHECK(IoAllocateAdapterChannel(Adapter, &Holder, 0, HoldChannel, NULL) == STATUS_SUCCESS);
    Status = HalGetScatterGatherList(Adapter, &Device, &First.Mdl, MmGetMdlVirtualAddress(&First.Mdl), 2 * PAGE_SIZE, ListReady,
                                     &Calls, TRUE);
    HOST_CHECK(Status == STATUS_SUCCESS && !Calls);

    HostPoolFailAfter = 0;
    IoFreeAdapterChannel(Adapter);
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Calls == 1, "a queued request without memory left called the driver %u times", Calls);
    if (List)
        HalPutScatterGatherList(Adapter, List, TRUE);
    HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed);
}

int main(void)
{
    DMA_TRANSFER_INFO Info = {0};
    ULONG Version, i;

    InitializeDma();
    Adapter = (PADAPTER_OBJECT)GetAdapter(MasterDescription(64, TRUE, PAGES * PAGE_SIZE), NULL);
    Operations = ((PDMA_ADAPTER)Adapter)->DmaOperations;
    HostIrql = DISPATCH_LEVEL;

    Describe(&First, 0x10000000, 0, PAGES * PAGE_SIZE, NULL);
    for (i = 1; i <= PAGES; i++)
    {
        TestCalculatedSize(0, i * PAGE_SIZE);
        TestCalculatedSize(8, i * PAGE_SIZE - 8);
        for (Version = 0; Version <= DMA_TRANSFER_INFO_VERSION2; Version++)
            TestTransferInfo(Version, 0, i * PAGE_SIZE, i);
    }

    Describe(&Second, 0x20000000, 0xffe, 3 * PAGE_SIZE, NULL);
    Describe(&First, 0x10000000, 0x10, 0x20, &Second);
    TestCalculatedSize(0, 0x24);
    TestCalculatedSize(0x1f, PAGE_SIZE + 4);
    TestTransferInfo(DMA_TRANSFER_INFO_VERSION1, 0x1f, 4, 3);
    TestTransferInfo(DMA_TRANSFER_INFO_VERSION1, 0x20, 3, 2);
    TestTransferInfo(DMA_TRANSFER_INFO_VERSION1, 0x23, 3, 1);

    Describe(&First, 0x10000000, 0, PAGES * PAGE_SIZE, NULL);
    HOST_CHECK(Operations->GetDmaTransferInfo((PDMA_ADAPTER)Adapter, &First.Mdl, PAGES * PAGE_SIZE, 1, TRUE, &Info) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Operations->GetDmaTransferInfo((PDMA_ADAPTER)Adapter, NULL, 0, 1, TRUE, &Info) == STATUS_INVALID_PARAMETER);
    Info.Version = DMA_TRANSFER_INFO_VERSION2 + 1;
    HOST_CHECK(Operations->GetDmaTransferInfo((PDMA_ADAPTER)Adapter, &First.Mdl, 0, 1, TRUE, &Info) == STATUS_NOT_SUPPORTED);
    TestQueued();

    HostIrql = PASSIVE_LEVEL;
    return HOST_CHECK_DONE();
}
