/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An adapter starts when no free memory run holds the SRB extensions of all its requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/port/storport/dma.c"
#include "drivers/storage/port/storport/pdo.c"
#include <hostrt.h>
#include <string.h>

#define EXTENSION_BYTES (4 * PAGE_SIZE + 100)
#define EXTENSION_STRIDE (5 * PAGE_SIZE)
#define REQUESTS 1000
#define MAX_BUFFERS 4096

/* The memory the HAL can hand out: LargestRun bytes in one piece, FreeBytes in all */
static SIZE_T LargestRun, FreeBytes;
static ULONG LiveBuffers, BadFrees;
static ULONGLONG NextLogical;

static struct
{
    PVOID VirtualAddress;
    ULONGLONG Logical;
    ULONG Length;
} Buffers[MAX_BUFFERS];

static PVOID NTAPI TestAllocateCommonBuffer(PDMA_ADAPTER Adapter, ULONG Length, PPHYSICAL_ADDRESS LogicalAddress,
                                            BOOLEAN CacheEnabled)
{
    ULONG Index;

    if (Length > LargestRun || Length > FreeBytes)
        return NULL;
    for (Index = 0; Index < MAX_BUFFERS && Buffers[Index].VirtualAddress; Index++)
        ;
    if (Index == MAX_BUFFERS)
        HostFail("too many common buffers");
    Buffers[Index].VirtualAddress = aligned_alloc(PAGE_SIZE, ROUND_TO_PAGES(Length));
    Buffers[Index].Logical = NextLogical;
    Buffers[Index].Length = Length;
    LogicalAddress->QuadPart = NextLogical;
    /* No two buffers are adjacent for the device */
    NextLogical += ROUND_TO_PAGES(Length) + PAGE_SIZE;
    FreeBytes -= Length;
    LiveBuffers++;
    return Buffers[Index].VirtualAddress;
}

static VOID NTAPI TestFreeCommonBuffer(PDMA_ADAPTER Adapter, ULONG Length, PHYSICAL_ADDRESS LogicalAddress,
                                       PVOID VirtualAddress, BOOLEAN CacheEnabled)
{
    ULONG Index;

    for (Index = 0; Index < MAX_BUFFERS; Index++)
    {
        if (VirtualAddress && Buffers[Index].VirtualAddress == VirtualAddress)
            break;
    }
    if (Index == MAX_BUFFERS || Buffers[Index].Length != Length ||
        Buffers[Index].Logical != (ULONGLONG)LogicalAddress.QuadPart)
    {
        BadFrees++;
        return;
    }
    free(VirtualAddress);
    RtlZeroMemory(&Buffers[Index], sizeof(Buffers[Index]));
    FreeBytes += Length;
    LiveBuffers--;
}

static VOID NTAPI TestPutDmaAdapter(PDMA_ADAPTER Adapter)
{
}

static DMA_OPERATIONS Operations = { .Size = sizeof(DMA_OPERATIONS), .PutDmaAdapter = TestPutDmaAdapter,
    .AllocateCommonBuffer = TestAllocateCommonBuffer, .FreeCommonBuffer = TestFreeCommonBuffer };
static DMA_ADAPTER Adapter = { .Version = 1, .Size = sizeof(DMA_ADAPTER), .DmaOperations = &Operations };

static PFDO_DEVICE_EXTENSION CreateAdapter(SIZE_T Run, SIZE_T Free)
{
    PFDO_DEVICE_EXTENSION Fdo = aligned_alloc(64, (sizeof(*Fdo) + 63) & ~(SIZE_T)63);

    RtlZeroMemory(Fdo, sizeof(*Fdo));
    Fdo->ExtensionType = FdoExtension;
    Fdo->DmaAdapter = Fdo->CommonBufferAdapter = &Adapter;
    InitializeListHead(&Fdo->DmaBuffers);
    KeInitializeSpinLock(&Fdo->DmaBufferLock);
    Fdo->Miniport.PortConfig.SrbExtensionSize = EXTENSION_BYTES;
    Fdo->Miniport.PortConfig.MaxNumberOfIO = REQUESTS;
    LargestRun = Run;
    FreeBytes = Free;
    NextLogical = 0x100000;
    return Fdo;
}

static int CompareAddresses(const void *Left, const void *Right)
{
    ULONG_PTR A = *(const ULONG_PTR *)Left, B = *(const ULONG_PTR *)Right;

    return A < B ? -1 : A > B;
}

/* Every request the port lets through has an extension of its own that is one run for the device */
static VOID CheckExtensions(PFDO_DEVICE_EXTENSION Fdo, ULONG Expected, PCSTR Name)
{
    static ULONG_PTR Addresses[REQUESTS + 1];
    ULONG Count = 0, Overlaps = 0, Unaligned = 0, Split = 0, Index, Length;
    PHYSICAL_ADDRESS First, Last;
    PSLIST_ENTRY Entry;

    while (Count <= REQUESTS && (Entry = InterlockedPopEntrySList(&Fdo->FreeSrbExtensions)) != NULL)
        Addresses[Count++] = (ULONG_PTR)Entry;
    for (Index = 0; Index < Count; Index++)
    {
        PUCHAR Extension = (PUCHAR)Addresses[Index];

        Unaligned += BYTE_OFFSET(Extension) != 0;
        if (!PortGetDmaAddress(Fdo, Extension, &First, &Length) || Length < EXTENSION_BYTES ||
            !PortGetDmaAddress(Fdo, Extension + EXTENSION_BYTES - 1, &Last, &Length) ||
            Last.QuadPart - First.QuadPart != EXTENSION_BYTES - 1)
            Split++;
        else
            memset(Extension, 0xA5, EXTENSION_BYTES);
    }
    qsort(Addresses, Count, sizeof(Addresses[0]), CompareAddresses);
    for (Index = 1; Index < Count; Index++)
        Overlaps += Addresses[Index] - Addresses[Index - 1] < EXTENSION_BYTES;

    HOST_CHECK_MSG(Count == Expected, "%s: %u extensions, expected %u", Name, Count, Expected);
    HOST_CHECK_MSG(Fdo->RequestLimit == Count, "%s: limit %u, %u extensions", Name, Fdo->RequestLimit, Count);
    HOST_CHECK_MSG(Unaligned == 0, "%s: %u extensions are not page aligned", Name, Unaligned);
    HOST_CHECK_MSG(Split == 0, "%s: %u extensions are not one run", Name, Split);
    HOST_CHECK_MSG(Overlaps == 0, "%s: %u extensions overlap", Name, Overlaps);
}

static VOID ReleaseAdapter(PFDO_DEVICE_EXTENSION Fdo, PCSTR Name)
{
    PortReleaseDma(Fdo);
    HOST_CHECK_MSG(LiveBuffers == 0, "%s: %u buffers leaked", Name, LiveBuffers);
    HOST_CHECK_MSG(BadFrees == 0, "%s: %u buffers freed with other values", Name, BadFrees);
    free(Fdo);
}

static VOID CheckStart(SIZE_T Run, SIZE_T Free, ULONG Expected, PCSTR Name)
{
    PFDO_DEVICE_EXTENSION Fdo = CreateAdapter(Run, Free);
    NTSTATUS Status = PortFdoInitializeRequestPools(Fdo);

    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: status 0x%lx", Name, (unsigned long)Status);
    HOST_CHECK_MSG(Fdo->RequestPoolsReady, "%s: the pools are not ready", Name);
    CheckExtensions(Fdo, Expected, Name);
    ReleaseAdapter(Fdo, Name);
}

static VOID CheckNoMemoryThenRetry(VOID)
{
    PFDO_DEVICE_EXTENSION Fdo = CreateAdapter(EXTENSION_STRIDE - PAGE_SIZE, (SIZE_T)REQUESTS * EXTENSION_STRIDE);
    NTSTATUS Status = PortFdoInitializeRequestPools(Fdo);

    HOST_CHECK_MSG(Status == STATUS_INSUFFICIENT_RESOURCES, "no run: status 0x%lx", (unsigned long)Status);
    HOST_CHECK(!Fdo->RequestPoolsReady);
    HOST_CHECK(LiveBuffers == 0);
    HOST_CHECK(IsListEmpty(&Fdo->DmaBuffers));

    LargestRun = EXTENSION_STRIDE;
    Status = PortFdoInitializeRequestPools(Fdo);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "retry: status 0x%lx", (unsigned long)Status);
    CheckExtensions(Fdo, REQUESTS, "retry");
    ReleaseAdapter(Fdo, "retry");
}

int main(void)
{
    const SIZE_T All = (SIZE_T)REQUESTS * EXTENSION_STRIDE;

    CheckStart(All, All, REQUESTS, "one run");
    CheckStart(All - 1, All, REQUESTS, "one byte short of one run");
    CheckStart(All / 7, All, REQUESTS, "a seventh");
    CheckStart(EXTENSION_STRIDE, All, REQUESTS, "one extension per run");
    CheckStart(All, All / 2, REQUESTS / 2, "half of the memory");
    CheckStart(EXTENSION_STRIDE, EXTENSION_STRIDE, 1, "a single extension");
    CheckNoMemoryThenRetry();

    return HOST_CHECK_DONE();
}
