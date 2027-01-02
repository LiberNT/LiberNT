/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     New allocation backing is zeroed and flushed only where the memory manager and a snooping GPU leave it to VidMm
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include <hostrt.h>

#define SIZE 8192

static SIZE_T Flushed;
static UCHAR BackingPages[2 * DXGKP_GPU_PAGE_64K];
static ULONG Requests;
static BOOLEAN ChunkAvailable;

PMDL NTAPI
MmAllocatePagesForMdlEx(
    PHYSICAL_ADDRESS Low,
    PHYSICAL_ADDRESS High,
    PHYSICAL_ADDRESS Skip,
    SIZE_T Bytes,
    MEMORY_CACHING_TYPE CacheType,
    ULONG Flags)
{
    Requests++;
    HOST_CHECK(Low.QuadPart == 0 && High.QuadPart == MAXLONGLONG);
    HOST_CHECK(CacheType == MmCached);
    if (Requests == 1)
    {
        HOST_CHECK(Skip.QuadPart == DXGKP_GPU_PAGE_64K);
        HOST_CHECK(Bytes == sizeof(BackingPages));
        HOST_CHECK(Flags == (MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS | MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT));
        if (!ChunkAvailable)
            return NULL;
    }
    else
    {
        HOST_CHECK(Requests == 2 && !ChunkAvailable);
        HOST_CHECK(Skip.QuadPart == 0 && Flags == 0);
        HOST_CHECK(Bytes == DXGKP_GPU_PAGE_64K + PAGE_SIZE);
    }
    return IoAllocateMdl(BackingPages, (ULONG)Bytes, FALSE, FALSE, NULL);
}

static VOID CheckBacking(BOOLEAN Available)
{
    DXGKRNL_ADAPTER *Adapter = ExAllocatePoolZero(NonPagedPool, sizeof(*Adapter), 'tseT');
    DXGKVMM_ALLOCATION Alloc = {0};
    PVOID Address;

    HOST_CHECK(Adapter != NULL);
    if (!Adapter)
        return;
    Adapter->GpuMmuCapsValid = TRUE;
    Adapter->GpuMmuCaps.SysMem64KBPageSupported = TRUE;
    Alloc.Adapter = Adapter;
    Alloc.Cached = TRUE;
    Requests = 0;
    ChunkAvailable = Available;
    Address = DxgkpVidMmAllocateBacking(&Alloc, DXGKP_GPU_PAGE_64K + PAGE_SIZE);
    HOST_CHECK(Address == BackingPages);
    HOST_CHECK(Requests == (Available ? 1 : 2));
    HOST_CHECK(Alloc.SysMem64KBacking == Available);
    HOST_CHECK(Alloc.SysMemPagesMdl != NULL);
    if (Alloc.SysMemPagesMdl)
    {
        MmUnmapLockedPages(Address, Alloc.SysMemPagesMdl);
        IoFreeMdl(Alloc.SysMemPagesMdl);
    }
    else if (Address && Address != BackingPages)
        ExFreePool(Address);
    ExFreePool(Adapter);
}

VOID FASTCALL KeInvalidateRangeAllCaches(PVOID BaseAddress, ULONG Length)
{
    HOST_CHECK(BaseAddress != NULL);
    Flushed += Length;
}

/* Pages from the memory manager come zero-filled; contiguous memory and pool come back as they were */
static VOID Run(BOOLEAN Pages, BOOLEAN Cached, BOOLEAN CapsValid, BOOLEAN GpuCoherent, ULONG SegmentId, BOOLEAN SegmentCoherent,
                SIZE_T WantFlushed, PCSTR What)
{
    static UCHAR Backing[SIZE];
    static MDL PagesMdl;
    DXGKRNL_SEGMENT Segment;
    DXGKRNL_ADAPTER *Adapter = ExAllocatePoolZero(NonPagedPool, sizeof(*Adapter), 'tseT');
    DXGKVMM_ALLOCATION Alloc;
    SIZE_T Index;
    BOOLEAN Clean = TRUE;

    RtlZeroMemory(&Segment, sizeof(Segment));
    RtlZeroMemory(&Alloc, sizeof(Alloc));
    Segment.Flags.CacheCoherent = SegmentCoherent;
    Adapter->GpuMmuCapsValid = CapsValid;
    Adapter->GpuMmuCaps.CacheCoherentMemorySupported = GpuCoherent;
    Adapter->Segments = &Segment;
    Adapter->SegmentCount = 1;
    Alloc.Adapter = Adapter;
    Alloc.Cached = Cached;
    Alloc.SegmentId = SegmentId;
    RtlFillMemory(Backing, sizeof(Backing), Pages ? 0 : 0xCD);
    PagesMdl.ByteCount = SIZE;
    Alloc.SystemMemory = Backing;
    Alloc.SysMemPagesMdl = Pages ? &PagesMdl : NULL;
    Flushed = 0;

    DxgkpVidMmPrepareBacking(&Alloc, SIZE);
    for (Index = 0; Index < SIZE; Index++)
        Clean &= Backing[Index] == 0;
    HOST_CHECK_MSG(Clean, "%s: the backing reads as zero", What);
    HOST_CHECK_MSG(Flushed == WantFlushed, "%s: %zu bytes flushed, expected %zu", What, (size_t)Flushed, (size_t)WantFlushed);
    ExFreePool(Adapter);
}

int main(void)
{
    CheckBacking(TRUE);
    CheckBacking(FALSE);
    Run(TRUE, FALSE, TRUE, TRUE, 0, FALSE, 0, "write-combined pages");
    Run(TRUE, TRUE, TRUE, TRUE, 0, FALSE, 0, "cached pages behind a snooping GPU MMU");
    Run(TRUE, TRUE, TRUE, TRUE, 1, TRUE, 0, "cached pages in a cache-coherent segment");
    Run(TRUE, TRUE, TRUE, FALSE, 0, FALSE, SIZE, "cached pages behind a GPU MMU that does not snoop");
    Run(TRUE, TRUE, FALSE, FALSE, 0, FALSE, SIZE, "cached pages without GPU MMU caps");
    Run(TRUE, TRUE, TRUE, TRUE, 1, FALSE, SIZE, "cached pages in a segment that is not cache coherent");
    Run(FALSE, FALSE, TRUE, TRUE, 0, FALSE, SIZE, "write-combined contiguous memory");
    Run(FALSE, TRUE, TRUE, TRUE, 0, FALSE, SIZE, "cached pool");
    return HOST_CHECK_DONE();
}
