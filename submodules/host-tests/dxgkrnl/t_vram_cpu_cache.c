/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     CPU mappings of video memory segments are never cached
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/vidmm.c"
#include "drivers/directx/dxgkrnl/host_aperture_core.c"
#include <hostrt.h>

#define SIZE 0x4000
#define WINDOW 0x400000000LL
#define OFFSET 0x10000

static DECLSPEC_ALIGN(4096) UCHAR Window[0x20000];
static DECLSPEC_ALIGN(4096) UCHAR System[SIZE];
static MEMORY_CACHING_TYPE MappedType;
static ULONG Maps;

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS PhysicalAddress, SIZE_T NumberOfBytes, MEMORY_CACHING_TYPE CacheType)
{
    HOST_CHECK(PhysicalAddress.QuadPart >= WINDOW);
    HOST_CHECK(PhysicalAddress.QuadPart - WINDOW + (LONGLONG)NumberOfBytes <= (LONGLONG)sizeof(Window));
    Maps++;
    MappedType = CacheType;
    return Window + (PhysicalAddress.QuadPart - WINDOW);
}

VOID NTAPI
MmUnmapIoSpace(PVOID BaseAddress, SIZE_T NumberOfBytes)
{
    HOST_CHECK(BaseAddress != NULL && NumberOfBytes != 0);
}

VOID NTAPI
MmBuildMdlForNonPagedPool(PMDL Mdl)
{
    HOST_CHECK(Mdl != NULL);
}

NTSTATUS
DxgkDetachBootScreen(PHYSICAL_ADDRESS ApertureBase, ULONG AperturePageSize, ULONG FirstPage, ULONG PageCount)
{
    (void)ApertureBase; (void)AperturePageSize; (void)FirstPage; (void)PageCount;
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkGpuVaMapCpuHostAperture(PDXGKRNL_ADAPTER Adapter, HANDLE hAllocation, WORD SegmentId, UINT64 NumberOfPages,
                            UINT32 *pCpuHostAperturePages, UINT64 *pMemorySegmentPages)
{
    (void)Adapter; (void)hAllocation; (void)SegmentId; (void)pCpuHostAperturePages; (void)pMemorySegmentPages;
    HOST_CHECK(NumberOfPages == SIZE / PAGE_SIZE);
    return STATUS_SUCCESS;
}

NTSTATUS
DxgkGpuVaUnmapCpuHostAperture(PDXGKRNL_ADAPTER Adapter, UINT64 NumberOfPages, UINT32 *pCpuHostAperturePages, WORD SegmentId)
{
    (void)Adapter; (void)NumberOfPages; (void)pCpuHostAperturePages; (void)SegmentId;
    return STATUS_SUCCESS;
}

static DXGKRNL_SEGMENT Segment;
static DXGKRNL_ADAPTER Adapter;
static DXGKVMM_ALLOCATION Allocation;

static VOID
Setup(BOOLEAN Aperture, BOOLEAN SegmentCoherent, BOOLEAN AllocationCached)
{
    RtlZeroMemory(&Segment, sizeof(Segment));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Allocation, sizeof(Allocation));
    ExInitializeFastMutex(&Segment.Lock);
    InitializeListHead(&Segment.AllocationList);
    Segment.SegmentId = 1;
    Segment.Size = sizeof(Window);
    Segment.Flags.CpuVisible = 1;
    Segment.Flags.Aperture = Aperture;
    Segment.Flags.CacheCoherent = SegmentCoherent;
    Segment.CpuTranslatedAddress.QuadPart = Aperture ? 0 : WINDOW;
    Adapter.Segments = &Segment;
    Adapter.SegmentCount = 1;
    Allocation.Adapter = &Adapter;
    Allocation.Size = SIZE;
    Allocation.SegmentId = 1;
    Allocation.SegmentOffset = OFFSET;
    Allocation.Resident = TRUE;
    Allocation.Cached = AllocationCached;
    Allocation.SystemMemory = Aperture ? System : NULL;
    Maps = 0;
    MappedType = MmNonCached;
}

static MEMORY_CACHING_TYPE
UserMapping(PCSTR What, PFN_NUMBER ExpectedFirstPfn)
{
    MEMORY_CACHING_TYPE CacheType = MmNonCached;
    ULONG_PTR UserOffset = 1;
    PMDL Mdl = NULL;
    NTSTATUS Status;

    Status = DxgkpVidMmBuildAllocationUserMdl(&Allocation, &Mdl, &UserOffset, &CacheType);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "%s: the lock mapping was built: 0x%08x", What, (unsigned)Status);
    HOST_CHECK_MSG(Mdl != NULL, "%s: the lock mapping has an MDL", What);
    HOST_CHECK_MSG(UserOffset == 0, "%s: the placement is page aligned", What);
    if (Mdl != NULL && ExpectedFirstPfn != 0)
    {
        HOST_CHECK_MSG(MmGetMdlPfnArray(Mdl)[0] == ExpectedFirstPfn, "%s: the mapping names the placement in the window", What);
    }
    if (Mdl != NULL)
        IoFreeMdl(Mdl);
    return CacheType;
}

static VOID
LockedCachedAllocationInVideoMemory(VOID)
{
    Setup(FALSE, FALSE, TRUE);
    HOST_CHECK_MSG(UserMapping("cached allocation in video memory", (PFN_NUMBER)((WINDOW + OFFSET) >> PAGE_SHIFT)) == MmWriteCombined,
                   "cached allocation in video memory: the process sees video memory write-combined, never cached");
}

static VOID
LockedAllocationInCoherentClaimedVideoMemory(VOID)
{
    Setup(FALSE, TRUE, FALSE);
    HOST_CHECK_MSG(UserMapping("video memory segment flagged coherent", (PFN_NUMBER)((WINDOW + OFFSET) >> PAGE_SHIFT)) == MmWriteCombined,
                   "video memory segment flagged coherent: the flag means nothing for a memory segment, the mapping stays write-combined");
}

static VOID
LockedUncachedAllocationInVideoMemory(VOID)
{
    Setup(FALSE, FALSE, FALSE);
    HOST_CHECK_MSG(UserMapping("uncached allocation in video memory", (PFN_NUMBER)((WINDOW + OFFSET) >> PAGE_SHIFT)) == MmWriteCombined,
                   "uncached allocation in video memory: write-combined");
}

static VOID
LockedSwizzledCachedAllocation(VOID)
{
    Setup(FALSE, FALSE, TRUE);
    Allocation.Swizzled = TRUE;
    Allocation.SwizzleRangeHeld = TRUE;
    Allocation.SwizzleRangePhysical.QuadPart = WINDOW + 0x8000;
    HOST_CHECK_MSG(UserMapping("cached allocation through a swizzling range", (PFN_NUMBER)((WINDOW + 0x8000) >> PAGE_SHIFT)) == MmWriteCombined,
                   "cached allocation through a swizzling range: the range is video memory, write-combined");
}

static VOID
LockedCachedAllocationInAperture(VOID)
{
    Setup(TRUE, TRUE, TRUE);
    HOST_CHECK_MSG(UserMapping("cached allocation in an aperture segment", 0) == MmCached,
                   "cached allocation in an aperture segment: its system memory stays cached");
}

static VOID
KernelMappingOfCoherentClaimedVideoMemory(VOID)
{
    NTSTATUS Status;

    Setup(FALSE, TRUE, FALSE);
    if (VidMmMapsWholeSegments())
    {
        Status = VidMmMapSegmentCpu(&Segment);
        HOST_CHECK_MSG(NT_SUCCESS(Status), "kernel segment mapping: 0x%08x", (unsigned)Status);
        HOST_CHECK_MSG(Segment.CpuBase == Window, "kernel segment mapping: the whole window is mapped");
    }
    else
    {
        Status = DxgkpVidMmMapAllocationSegmentRange(&Allocation, &Segment);
        HOST_CHECK_MSG(NT_SUCCESS(Status), "kernel allocation mapping: 0x%08x", (unsigned)Status);
        HOST_CHECK_MSG(Allocation.SegmentCpuMapping == Window + OFFSET, "kernel allocation mapping: the placement is mapped");
    }
    HOST_CHECK_MSG(Maps == 1, "kernel mapping: mapped once, %u time(s)", (unsigned)Maps);
    HOST_CHECK_MSG(MappedType == MmWriteCombined, "kernel mapping: video memory is mapped write-combined, not cached (%d)", (int)MappedType);
}

static VOID
HostApertureViews(PCSTR What, BOOLEAN SupportsCached, BOOLEAN AllocationCached)
{
    static ULONG Bits[1];
    MEMORY_CACHING_TYPE Want = SupportsCached ? MmCached : MmWriteCombined;
    MEMORY_CACHING_TYPE First, Again;

    Setup(FALSE, FALSE, AllocationCached);
    Segment.Flags.SupportsCpuHostAperture = 1;
    Segment.Flags.SupportsCachedCpuHostAperture = SupportsCached;
    Segment.HostAperture = TRUE;
    Segment.HostApertureBase.QuadPart = WINDOW;
    Segment.HostAperturePages = sizeof(Window) / PAGE_SIZE;
    Segment.HostAperturePageSize = PAGE_SIZE;
    Bits[0] = 0;
    RtlInitializeBitMap(&Segment.HostApertureMap, Bits, Segment.HostAperturePages);
    KeInitializeMutex(&Segment.HostApertureLock, 0);
    DxgkHostApertureCoreInitialize(&Segment.HostApertureRuns);

    First = UserMapping(What, (PFN_NUMBER)(WINDOW >> PAGE_SHIFT));
    HOST_CHECK_MSG(Maps == 1, "%s: the kernel mapped the window run once, %u time(s)", What, (unsigned)Maps);
    HOST_CHECK_MSG(Allocation.HostAperturePageCount == SIZE / PAGE_SIZE, "%s: the allocation holds its window run", What);
    HOST_CHECK_MSG(MappedType == Want, "%s: kernel view %d, expected %d", What, (int)MappedType, (int)Want);
    HOST_CHECK_MSG(First == Want, "%s: process view %d, expected %d", What, (int)First, (int)Want);
    HOST_CHECK_MSG(First == MappedType, "%s: the process and the kernel see the run with one cache type", What);

    Again = UserMapping(What, (PFN_NUMBER)(WINDOW >> PAGE_SHIFT));
    HOST_CHECK_MSG(Maps == 1, "%s: a second lock reuses the run, %u kernel mapping(s)", What, (unsigned)Maps);
    HOST_CHECK_MSG(Again == MappedType, "%s: a lock of the held run %d, kernel view %d", What, (int)Again, (int)MappedType);
}

static VOID
SystemMemorySegmentViews(PCSTR What, BOOLEAN Coherent)
{
    MEMORY_CACHING_TYPE Want = Coherent ? MmCached : MmWriteCombined;
    MEMORY_CACHING_TYPE UserType;
    NTSTATUS Status;

    Setup(FALSE, Coherent, FALSE);
    Segment.Flags.PopulatedFromSystemMemory = 1;

    if (VidMmMapsWholeSegments())
    {
        Status = VidMmMapSegmentCpu(&Segment);
        HOST_CHECK_MSG(NT_SUCCESS(Status), "%s: kernel segment mapping: 0x%08x", What, (unsigned)Status);
        HOST_CHECK_MSG(Segment.CpuBase == Window, "%s: whole system-memory segment mapped", What);
    }
    else
    {
        Status = DxgkpVidMmMapAllocationSegmentRange(&Allocation, &Segment);
        HOST_CHECK_MSG(NT_SUCCESS(Status), "%s: kernel range mapping: 0x%08x", What, (unsigned)Status);
        HOST_CHECK_MSG(Allocation.SegmentCpuMapping == Window + OFFSET, "%s: allocation range mapped", What);
    }
    HOST_CHECK_MSG(Maps == 1, "%s: mapped once, %u time(s)", What, (unsigned)Maps);
    HOST_CHECK_MSG(MappedType == Want, "%s: kernel view %d, expected %d", What, (int)MappedType, (int)Want);

    UserType = UserMapping(What, (PFN_NUMBER)((WINDOW + OFFSET) >> PAGE_SHIFT));
    HOST_CHECK_MSG(UserType == Want, "%s: process view %d, expected %d", What, (int)UserType, (int)Want);
    HOST_CHECK_MSG(UserType == MappedType, "%s: kernel and process views share one cache type", What);
}

int main(void)
{
    LockedCachedAllocationInVideoMemory();
    LockedAllocationInCoherentClaimedVideoMemory();
    LockedUncachedAllocationInVideoMemory();
    LockedSwizzledCachedAllocation();
    LockedCachedAllocationInAperture();
    KernelMappingOfCoherentClaimedVideoMemory();
    SystemMemorySegmentViews("coherent system-memory segment", TRUE);
    SystemMemorySegmentViews("write-combined system-memory segment", FALSE);
    HostApertureViews("cached allocation, window without cached CPU access", FALSE, TRUE);
    HostApertureViews("uncached allocation, window without cached CPU access", FALSE, FALSE);
    HostApertureViews("cached allocation, window with cached CPU access", TRUE, TRUE);
    HostApertureViews("uncached allocation, window with cached CPU access", TRUE, FALSE);
    return HOST_CHECK_DONE();
}
