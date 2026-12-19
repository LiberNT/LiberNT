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
