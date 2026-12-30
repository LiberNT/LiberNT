/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify lc_alloc_pages propagates GFP_ATOMIC/GFP_NOWAIT to MM_ALLOCATE_NO_WAIT and guards order overflow
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/drivers/linux-compat/lc_nt.c"
#include <hostrt.h>

/* Forward declarations from lc/mem.h (avoid mixing Linux and NT headers in one TU) */
typedef uint32_t gfp_t;
#define TEST_GFP_KERNEL     0x1u
#define TEST_GFP_ATOMIC     0x2u
#define TEST_GFP_NOWAIT     0x4u
#define TEST_GFP_NORETRY    0x800u

struct page
{
    uint64_t pfn;
    void *allocation;
    void *kva;
    void *map_cookie;
};

struct page *lc_alloc_pages(gfp_t gfp, unsigned int order);
void lc_free_pages(struct page *page, unsigned int order);

static ULONG LastFlags;
static SIZE_T LastBytes;
static MEMORY_CACHING_TYPE LastCacheType;
static ULONG AllocCalls;
static ULONG FreePagesCalls;
static ULONG PoolAllocCalls;
static LONG LiveMdls;
static BOOLEAN FailNextAlloc;
static BOOLEAN ShortNextMdl;
static SIZE_T ExtraPfnSlots;

extern ULONG HostPoolAllocations, HostPoolFrees;

PVOID NTAPI
ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Block;

    (void)PoolType;
    (void)Tag;
    PoolAllocCalls++;
    Block = malloc(NumberOfBytes ? NumberOfBytes : 1);
    if (Block)
    {
        memset(Block, 0xA5, NumberOfBytes);
        HostPoolAllocations++;
    }
    return Block;
}

PMDL NTAPI
MmAllocatePagesForMdlEx(
    PHYSICAL_ADDRESS LowAddress,
    PHYSICAL_ADDRESS HighAddress,
    PHYSICAL_ADDRESS SkipBytes,
    SIZE_T TotalBytes,
    MEMORY_CACHING_TYPE CacheType,
    ULONG Flags)
{
    SIZE_T PageCount;
    SIZE_T ExtraSlots;
    SIZE_T BackingSlots;
    SIZE_T MdlSize;
    PMDL Mdl;
    PPFN_NUMBER Pfn;
    BOOLEAN ShortMdl;
    SIZE_T i;

    (void)LowAddress;
    (void)HighAddress;
    (void)SkipBytes;

    AllocCalls++;
    LastFlags = Flags;
    LastBytes = TotalBytes;
    LastCacheType = CacheType;

    ShortMdl = ShortNextMdl;
    ShortNextMdl = FALSE;
    ExtraSlots = ExtraPfnSlots;
    ExtraPfnSlots = 0;

    if (FailNextAlloc)
    {
        FailNextAlloc = FALSE;
        return NULL;
    }

    PageCount = (TotalBytes + PAGE_SIZE - 1) >> PAGE_SHIFT;
    BackingSlots = PageCount + ExtraSlots;
    MdlSize = sizeof(MDL) + BackingSlots * sizeof(PFN_NUMBER);
    Mdl = ExAllocatePool2(POOL_FLAG_NON_PAGED, MdlSize, 'ldMT');
    if (!Mdl)
        return NULL;

    Mdl->Size = (CSHORT)MdlSize;
    Mdl->ByteCount = ShortMdl ? (ULONG)(TotalBytes > PAGE_SIZE ? TotalBytes - PAGE_SIZE : 0) : (ULONG)TotalBytes;

    Pfn = MmGetMdlPfnArray(Mdl);
    for (i = 0; i < BackingSlots; ++i)
        Pfn[i] = (PFN_NUMBER)(0x1000 + i);

    LiveMdls++;
    return Mdl;
}

VOID NTAPI
MmFreePagesFromMdl(PMDL MemoryDescriptorList)
{
    HOST_CHECK(MemoryDescriptorList != NULL);
    FreePagesCalls++;
    LiveMdls--;
}

static void CheckAlloc(gfp_t gfp, unsigned int order, ULONG expected_flags)
{
    struct page *pages;
    size_t count = (size_t)1 << order;
    size_t i;

    LastFlags = 0;
    LastBytes = 0;
    pages = lc_alloc_pages(gfp, order);
    HOST_CHECK(pages != NULL);
    HOST_CHECK(LastFlags == expected_flags);
    HOST_CHECK(LastBytes == (count << PAGE_SHIFT));
    HOST_CHECK(LastCacheType == MmWriteCombined);
    HOST_CHECK(LiveMdls == 1);
    if (pages)
    {
        for (i = 0; i < count; ++i)
        {
            HOST_CHECK(pages[i].pfn == 0x1000 + i);
            HOST_CHECK((i == 0) ? (pages[i].allocation != NULL) : (pages[i].allocation == NULL));
        }
        lc_free_pages(pages, order);
    }
    HOST_CHECK(LiveMdls == 0);
}

static void CheckDirectHelper(void)
{
    static const uint64_t Sentinel0 = 0xDEADBEEF00000001ULL;
    static const uint64_t Sentinel1 = 0xDEADBEEF00000002ULL;
    uint64_t pfns[2];
    void *alloc;
    ULONG calls_before;
    ULONG alloc_before;

    pfns[0] = Sentinel0;
    pfns[1] = Sentinel1;
    ExtraPfnSlots = 1;
    calls_before = FreePagesCalls;
    alloc = lc_nt_alloc_pages(PAGE_SIZE, ~0ULL, LC_NT_CACHE_WRITECOMBINED, pfns, 2, 0);
    HOST_CHECK(alloc == NULL);
    HOST_CHECK(FreePagesCalls == calls_before + 1);
    HOST_CHECK(LiveMdls == 0);
    HOST_CHECK(pfns[0] == Sentinel0 && pfns[1] == Sentinel1);
    if (alloc)
        lc_nt_free_pages(alloc);

    pfns[0] = Sentinel0;
    pfns[1] = Sentinel1;
    ExtraPfnSlots = 1;
    alloc = lc_nt_alloc_pages(PAGE_SIZE, ~0ULL, LC_NT_CACHE_WRITECOMBINED, pfns, 1, 0);
    HOST_CHECK(alloc != NULL);
    HOST_CHECK(pfns[0] == 0x1000 && pfns[1] == Sentinel1);
    if (alloc)
        lc_nt_free_pages(alloc);
    HOST_CHECK(LiveMdls == 0);

    alloc_before = AllocCalls;
    HOST_CHECK(lc_nt_alloc_pages(0, ~0ULL, LC_NT_CACHE_WRITECOMBINED, pfns, 1, 0) == NULL &&
               AllocCalls == alloc_before);
    HOST_CHECK(lc_nt_alloc_pages(PAGE_SIZE, ~0ULL, LC_NT_CACHE_WRITECOMBINED, pfns, 0, 0) == NULL &&
               AllocCalls == alloc_before);
    HOST_CHECK(lc_nt_alloc_pages(PAGE_SIZE, ~0ULL, LC_NT_CACHE_WRITECOMBINED, NULL, 1, 0) == NULL &&
               AllocCalls == alloc_before);
}

static void CheckOverflowOrder(unsigned int order)
{
    struct page *pages;
    ULONG alloc_before = AllocCalls;
    ULONG pool_before = PoolAllocCalls;

    pages = lc_alloc_pages(TEST_GFP_KERNEL, order);
    HOST_CHECK(pages == NULL);
    HOST_CHECK(AllocCalls == alloc_before);
    HOST_CHECK(PoolAllocCalls == pool_before);
    HOST_CHECK(LiveMdls == 0);
}

int main(void)
{
    struct page *pages;
    ULONG calls_before;
    const unsigned int max_order = (unsigned int)(sizeof(size_t) * 8 - PAGE_SHIFT);

    /* Blocking / reclaim-allowed flags must not set MM_ALLOCATE_NO_WAIT.
     * In Linux, __GFP_NORETRY still permits lightweight reclaim/waiting. */
    CheckAlloc(TEST_GFP_KERNEL, 0, MM_ALLOCATE_FULLY_REQUIRED);
    CheckAlloc(TEST_GFP_KERNEL, 2, MM_ALLOCATE_FULLY_REQUIRED);
    CheckAlloc(TEST_GFP_NORETRY, 0, MM_ALLOCATE_FULLY_REQUIRED);
    CheckAlloc(TEST_GFP_KERNEL | TEST_GFP_NORETRY, 0, MM_ALLOCATE_FULLY_REQUIRED);
    CheckAlloc(TEST_GFP_KERNEL | TEST_GFP_NORETRY, 2, MM_ALLOCATE_FULLY_REQUIRED);

    /* Non-blocking flags (alone or combined) must propagate MM_ALLOCATE_NO_WAIT */
    CheckAlloc(TEST_GFP_ATOMIC, 0, MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT);
    CheckAlloc(TEST_GFP_NOWAIT, 0, MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT);
    CheckAlloc(TEST_GFP_ATOMIC | TEST_GFP_NORETRY, 0, MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT);
    CheckAlloc(TEST_GFP_NOWAIT | TEST_GFP_NORETRY, 2, MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT);
    CheckAlloc(TEST_GFP_KERNEL | TEST_GFP_ATOMIC, 0, MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT);
    CheckAlloc(TEST_GFP_KERNEL | TEST_GFP_NOWAIT, 1, MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT);

    /* Allocation failure path returns NULL without leaking MDLs */
    FailNextAlloc = TRUE;
    pages = lc_alloc_pages(TEST_GFP_ATOMIC, 1);
    HOST_CHECK(pages == NULL);
    HOST_CHECK(LastFlags == (MM_ALLOCATE_FULLY_REQUIRED | MM_ALLOCATE_NO_WAIT));
    HOST_CHECK(LiveMdls == 0);

    /* Short MDL failure path frees the partial MDL and returns NULL */
    ShortNextMdl = TRUE;
    calls_before = FreePagesCalls;
    pages = lc_alloc_pages(TEST_GFP_NOWAIT, 1);
    HOST_CHECK(pages == NULL);
    HOST_CHECK(FreePagesCalls == calls_before + 1);
    HOST_CHECK(LiveMdls == 0);

    CheckDirectHelper();

    /* Order boundary checks: count << PAGE_SHIFT overflow must fail before allocating */
    CheckOverflowOrder(max_order);
    CheckOverflowOrder(max_order + 1);
    CheckOverflowOrder((unsigned int)(sizeof(size_t) * 8 - 1));

    HOST_CHECK(HostPoolAllocations == HostPoolFrees);

    return HOST_CHECK_DONE();
}
