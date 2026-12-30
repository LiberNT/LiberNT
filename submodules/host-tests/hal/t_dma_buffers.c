/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Common buffers: where they lie, who may ask for them, and that all of them are given back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dmastubs.h"

static PHYSICAL_ADDRESS At(ULONGLONG Address)
{
    PHYSICAL_ADDRESS Physical;

    Physical.QuadPart = Address;
    return Physical;
}

static BOOLEAN AllBytesAre(PUCHAR Buffer, SIZE_T Length, UCHAR Value)
{
    SIZE_T i;

    for (i = 0; i < Length && Buffer[i] == Value; i++);
    return i == Length;
}

static VOID CheckLast(PCSTR Name, SIZE_T Bytes, ULONGLONG Lowest, ULONGLONG Highest, ULONGLONG Boundary, BOOLEAN Cached)
{
    HOST_CHECK_MSG(LastContiguous.Bytes == Bytes, "%s: %#zx bytes", Name, (size_t)LastContiguous.Bytes);
    HOST_CHECK_MSG(LastContiguous.Lowest == Lowest && LastContiguous.Highest == Highest, "%s: from %#llx to %#llx", Name,
                   LastContiguous.Lowest, LastContiguous.Highest);
    HOST_CHECK_MSG(LastContiguous.Boundary == Boundary, "%s: boundary %#llx", Name, LastContiguous.Boundary);
    HOST_CHECK_MSG(((LastContiguous.Protect & PAGE_NOCACHE) == 0) == Cached, "%s: protection %#x", Name, LastContiguous.Protect);
}

static VOID TestSimple(VOID)
{
    static const struct
    {
        PCSTR Name;
        ULONG Bits;
        ULONGLONG Highest, Boundary;
    } Tests[] =
    {
        {"64 bits", 64, MAXULONGLONG, 4 * GB},
        {"32 bits", 32, 4 * GB - 1, 4 * GB},
        {"24 bits", 24, 16 * MB - 1, 4 * GB},
        {"system", 0, 16 * MB - 1, 0x10000},
    };
    PHYSICAL_ADDRESS Address, Limit = At(GB - 1), Beyond = At(64 * GB);
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter;
    ULONG i, Buffers;
    PVOID Buffer;

    InitializeDma();
    Buffers = ContiguousBlocks();
    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        Adapter = GetAdapter(Tests[i].Bits ? MasterDescription(Tests[i].Bits, FALSE, PAGE_SIZE) : SystemDescription(2, PAGE_SIZE), NULL);
        Operations = Adapter->DmaOperations;

        Buffer = Operations->AllocateCommonBuffer(Adapter, 0x1234, &Address, TRUE);
        HOST_CHECK(Buffer && Address.QuadPart == MmGetPhysicalAddress(Buffer).QuadPart);
        CheckLast(Tests[i].Name, 0x1234, 0, Tests[i].Highest, Tests[i].Boundary, TRUE);
        HOST_CHECK(HalFlushCommonBuffer((PADAPTER_OBJECT)Adapter, 0x1234, Address, Buffer));
        Operations->FreeCommonBuffer(Adapter, 0x1234, Address, Buffer, TRUE);

        /* The buffer is always cached: the processors see what a device writes */
        Buffer = Operations->AllocateCommonBuffer(Adapter, PAGE_SIZE, &Address, FALSE);
        CheckLast(Tests[i].Name, PAGE_SIZE, 0, Tests[i].Highest, Tests[i].Boundary, TRUE);
        Operations->FreeCommonBuffer(Adapter, PAGE_SIZE, Address, Buffer, FALSE);

        Buffer = Operations->AllocateCommonBufferEx(Adapter, NULL, PAGE_SIZE, &Address, TRUE, MM_ANY_NODE_OK);
        CheckLast("no limit", PAGE_SIZE, 0, Tests[i].Highest, Tests[i].Boundary, TRUE);
        Operations->FreeCommonBuffer(Adapter, PAGE_SIZE, Address, Buffer, TRUE);
        Buffer = Operations->AllocateCommonBufferEx(Adapter, &Limit, PAGE_SIZE, &Address, TRUE, 0);
        HOST_CHECK(Buffer && Address.QuadPart == MmGetPhysicalAddress(Buffer).QuadPart);
        CheckLast("limit", PAGE_SIZE, 0, min(Tests[i].Highest, GB - 1), Tests[i].Boundary, TRUE);
        Operations->FreeCommonBuffer(Adapter, PAGE_SIZE, Address, Buffer, TRUE);
        Buffer = Operations->AllocateCommonBufferEx(Adapter, &Beyond, PAGE_SIZE, &Address, TRUE, 0);
        CheckLast("high limit", PAGE_SIZE, 0, min(Tests[i].Highest, 64 * GB), Tests[i].Boundary, TRUE);
        Operations->FreeCommonBuffer(Adapter, PAGE_SIZE, Address, Buffer, TRUE);

        ContiguousFailAfter = 0;
        HOST_CHECK(!Operations->AllocateCommonBuffer(Adapter, PAGE_SIZE, &Address, TRUE));
        HOST_CHECK(!Operations->AllocateCommonBufferEx(Adapter, NULL, PAGE_SIZE, &Address, TRUE, 0));
        ContiguousFailAfter = -1;
        HOST_CHECK(ContiguousBlocks() == Buffers);
    }
}

static VOID TestBounds(VOID)
{
    PHYSICAL_ADDRESS Address, Low = At(GB), High = At(2 * GB - 1);
    MEMORY_CACHING_TYPE Type;
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter;
    PVOID Buffer;
    ULONG Buffers;

    InitializeDma();
    Buffers = ContiguousBlocks();
    Adapter = GetAdapter(MasterDescription(32, TRUE, PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;

    Buffer = Operations->AllocateCommonBufferWithBounds(Adapter, NULL, NULL, PAGE_SIZE + 1, 0, NULL, 0, &Address);
    HOST_CHECK(Buffer && AllBytesAre(Buffer, PAGE_SIZE + 1, 0) && Address.QuadPart == MmGetPhysicalAddress(Buffer).QuadPart);
    CheckLast("no bounds", PAGE_SIZE + 1, 0, 4 * GB - 1, 4 * GB, TRUE);
    Operations->FreeCommonBuffer(Adapter, PAGE_SIZE + 1, Address, Buffer, TRUE);

    Type = MmNonCached;
    Buffer = Operations->AllocateCommonBufferWithBounds(Adapter, &Low, &High, PAGE_SIZE, 0, &Type, 0, &Address);
    HOST_CHECK(Buffer && Address.QuadPart >= GB && Address.QuadPart < 2 * GB);
    CheckLast("bounds", PAGE_SIZE, GB, 2 * GB - 1, 4 * GB, FALSE);
    Operations->FreeCommonBuffer(Adapter, PAGE_SIZE, Address, Buffer, TRUE);

    ContiguousCalls = 0;
    for (Type = MmWriteCombined; Type <= MmUSWCCached; Type++)
        HOST_CHECK(!Operations->AllocateCommonBufferWithBounds(Adapter, NULL, NULL, PAGE_SIZE, 0, &Type, 0, &Address));
    HOST_CHECK(!ContiguousCalls);

    Type = MmWriteCombined;
    HOST_CHECK(Operations->AllocateDomainCommonBuffer(Adapter, NULL, NULL, PAGE_SIZE, 0, &Type, 0, &Address, &Buffer) ==
               STATUS_INVALID_PARAMETER);
    Type = MmCached;
    Buffer = NULL;
    HOST_CHECK(Operations->AllocateDomainCommonBuffer(Adapter, NULL, &High, PAGE_SIZE, 0, &Type, 0, &Address, &Buffer) == STATUS_SUCCESS);
    HOST_CHECK(Buffer && AllBytesAre(Buffer, PAGE_SIZE, 0));
    CheckLast("domain", PAGE_SIZE, 0, 2 * GB - 1, 4 * GB, TRUE);
    Operations->FreeCommonBuffer(Adapter, PAGE_SIZE, Address, Buffer, TRUE);
    ContiguousFailAfter = 0;
    HOST_CHECK(Operations->AllocateDomainCommonBuffer(Adapter, NULL, NULL, PAGE_SIZE, 0, NULL, 0, &Address, &Buffer) ==
               STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Operations->AllocateCommonBufferWithBounds(Adapter, NULL, NULL, PAGE_SIZE, 0, NULL, 0, &Address));
    HOST_CHECK(ContiguousBlocks() == Buffers);
}

static VOID CheckVector(PDMA_ADAPTER Adapter, PDMA_COMMON_BUFFER_VECTOR Vector, ULONG Elements, SIZE_T Size)
{
    PDMA_OPERATIONS Operations = Adapter->DmaOperations;
    PHYSICAL_ADDRESS Address;
    PUCHAR Buffer;
    ULONG i;

    for (i = 0; i < Elements; i++)
    {
        Buffer = NULL;
        Operations->GetCommonBufferFromVectorByIndex(Adapter, Vector, i, (PVOID *)&Buffer, &Address);
        HOST_CHECK(Buffer && AllBytesAre(Buffer, Size, 0));
        HOST_CHECK_MSG(!BYTE_OFFSET(Buffer) && !BYTE_OFFSET(Address.QuadPart), "element %u is at %#llx", i, Address.QuadPart);
        HOST_CHECK(PhysicalByte(Address.QuadPart) == Buffer && PhysicalByte(Address.QuadPart + Size - 1) == Buffer + Size - 1);
        memset(Buffer, 0xEE, Size);
    }
}

static VOID TestVectors(VOID)
{
    static const ULONG Sizes[] = {1, 0x800, PAGE_SIZE, PAGE_SIZE + 1, 3 * PAGE_SIZE};
    PDMA_COMMON_BUFFER_VECTOR Vector;
    PHYSICAL_ADDRESS High = {.LowPart = 0xFFFFFFFF, .HighPart = -1};
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter;
    ULONG i, Pieces, Buffers, Allocated, Freed;

    InitializeDma();
    Buffers = ContiguousBlocks();
    Allocated = HostPoolAllocations;
    Freed = HostPoolFrees;
    Adapter = GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;
    for (Pieces = 0; Pieces < 2; Pieces++)
    {
        for (i = 0; i < RTL_NUMBER_OF(Sizes); i++)
        {
            ContiguousLargest = Pieces ? ROUND_TO_PAGES(Sizes[i]) : MAXULONG_PTR;
            HOST_CHECK(Operations->AllocateCommonBufferVector(Adapter, At(0), High, MmCached, 0, 0, 5, Sizes[i], &Vector) ==
                       STATUS_SUCCESS);
            HOST_CHECK(ContiguousBlocks() - Buffers == (Pieces ? 5 : 1));
            CheckVector(Adapter, Vector, 5, Sizes[i]);
            Operations->FreeCommonBufferFromVector(Adapter, Vector, 1);
            Operations->FreeCommonBufferFromVector(Adapter, Vector, 4);
            HostIrql = DISPATCH_LEVEL;
            Operations->FreeCommonBufferVector(Adapter, Vector);
            HostIrql = PASSIVE_LEVEL;
            HOST_CHECK_MSG(ContiguousBlocks() == Buffers, "%u buffers are lost", ContiguousBlocks() - Buffers);
        }
    }
    HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed);
}

static VOID TestVectorFailures(VOID)
{
    PDMA_COMMON_BUFFER_VECTOR Vector = (PDMA_COMMON_BUFFER_VECTOR)1;
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter;
    ULONG Buffers, Allocated, Freed;

    InitializeDma();
    Buffers = ContiguousBlocks();
    Allocated = HostPoolAllocations;
    Freed = HostPoolFrees;
    Adapter = GetAdapter(MasterDescription(32, TRUE, PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;

#define VECTOR(Low, High, Flags, Count, Size) \
    Operations->AllocateCommonBufferVector(Adapter, At(Low), At(High), MmNonCached, 0, Flags, Count, Size, &Vector)
    HOST_CHECK(VECTOR(0, MAXULONGLONG, 1, 4, PAGE_SIZE) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!Vector);
    HOST_CHECK(VECTOR(0, MAXULONGLONG, 0, 0, PAGE_SIZE) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(VECTOR(0, MAXULONGLONG, 0, 4, 0) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(VECTOR(0, MAXULONGLONG, 0, 4, 0x100000000ULL) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(VECTOR(GB, GB, 0, 4, PAGE_SIZE) == STATUS_INVALID_PARAMETER_2);
    HOST_CHECK(VECTOR(5 * GB, MAXULONGLONG, 0, 4, PAGE_SIZE) == STATUS_INVALID_PARAMETER_2);

    HostPoolFailAfter = 0;
    HOST_CHECK(VECTOR(0, MAXULONGLONG, 0, 4, PAGE_SIZE) == STATUS_INSUFFICIENT_RESOURCES);
    HostPoolFailAfter = -1;
    ContiguousLargest = PAGE_SIZE;
    ContiguousFailAfter = 3;
    HOST_CHECK(VECTOR(0, MAXULONGLONG, 0, 4, PAGE_SIZE) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(!Vector && ContiguousBlocks() == Buffers);
    HOST_CHECK(HostPoolAllocations - Allocated == HostPoolFrees - Freed);
    ContiguousFailAfter = -1;
    HOST_CHECK(VECTOR(GB, 2 * GB, 0, 4, PAGE_SIZE) == STATUS_SUCCESS);
    CheckLast("vector", PAGE_SIZE, GB, 2 * GB, 4 * GB, FALSE);
}

static VOID TestVectorMisuse(VOID)
{
    PDMA_COMMON_BUFFER_VECTOR Vector;
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter;
    PHYSICAL_ADDRESS Address;
    ULONG Pieces;
    PVOID Buffer;

    InitializeDma();
    Adapter = GetAdapter(MasterDescription(32, TRUE, PAGE_SIZE), NULL);
    Operations = Adapter->DmaOperations;
    for (Pieces = 0; Pieces < 2; Pieces++)
    {
        ContiguousLargest = Pieces ? PAGE_SIZE : MAXULONG_PTR;
        HOST_CHECK(Operations->AllocateCommonBufferVector(Adapter, At(0), At(GB), MmCached, 0, 0, 3, 1, &Vector) == STATUS_SUCCESS);

#define CHECK_BUGCHECK(Reason, First, Second) \
        HOST_CHECK_MSG(BugCheck[0] == DMA_COMMON_BUFFER_VECTOR_ERROR && BugCheck[1] == Reason && BugCheck[2] == First && \
                       BugCheck[3] == Second, "bug check %#lx (%lu, %lu, %lu)", (long)BugCheck[0], (long)BugCheck[1], \
                       (long)BugCheck[2], (long)BugCheck[3])
        EXPECT_BUGCHECK(Operations->GetCommonBufferFromVectorByIndex(Adapter, Vector, 3, &Buffer, &Address));
        CHECK_BUGCHECK(3, 3, 3);
        EXPECT_BUGCHECK(Operations->FreeCommonBufferFromVector(Adapter, Vector, 4));
        CHECK_BUGCHECK(3, 3, 4);
        Operations->FreeCommonBufferFromVector(Adapter, Vector, 2);
        EXPECT_BUGCHECK(Operations->FreeCommonBufferFromVector(Adapter, Vector, 2));
        CHECK_BUGCHECK(4, 2, 0);
        EXPECT_BUGCHECK(Operations->GetCommonBufferFromVectorByIndex(Adapter, Vector, 2, &Buffer, &Address));
        CHECK_BUGCHECK(4, 2, 0);
        HostIrql = DISPATCH_LEVEL + 1;
        EXPECT_BUGCHECK(Operations->FreeCommonBufferVector(Adapter, Vector));
        CHECK_BUGCHECK(1, DISPATCH_LEVEL + 1, 0);
        HostIrql = PASSIVE_LEVEL;
    }
}

static VOID TestDomains(VOID)
{
    PDMA_ADAPTER Adapter;

    InitializeDma();
    Adapter = GetAdapter(MasterDescription(64, TRUE, PAGE_SIZE), NULL);
    HOST_CHECK(Adapter->DmaOperations->JoinDmaDomain(Adapter, NULL) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(Adapter->DmaOperations->LeaveDmaDomain(Adapter) == STATUS_NOT_SUPPORTED);
    HOST_CHECK(!Adapter->DmaOperations->GetDmaDomain(Adapter));
    HOST_CHECK(Adapter->DmaOperations->FlushDmaBuffer(Adapter, NULL, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Adapter->DmaOperations->BuildMdlFromScatterGatherList(Adapter, NULL, NULL, NULL) == STATUS_NOT_IMPLEMENTED);
}

int main(void)
{
    RUN_CASE(TestSimple);
    RUN_CASE(TestBounds);
    RUN_CASE(TestVectors);
    RUN_CASE(TestVectorFailures);
    RUN_CASE(TestVectorMisuse);
    RUN_CASE(TestDomains);
    return HOST_CHECK_DONE();
}
