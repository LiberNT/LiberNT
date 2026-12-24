/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify DMA cleanup when TTM cannot obtain the page descriptor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include "sdk/lib/drivers/drm/ttm/ttm_pool.c"

static struct page TestPage;
static unsigned char Buffer[PAGE_SIZE * 2];
static unsigned int Metadata;
static unsigned int Allocations;
static unsigned int Releases;
static bool FailAllocation;

void *
lc_kmalloc(size_t Size, gfp_t Flags)
{
    ++Metadata;
    return malloc(Size);
}

void
lc_kfree(const void *Address)
{
    --Metadata;
    free((void *)Address);
}

struct page *
lc_alloc_pages(gfp_t Flags, unsigned int Order)
{
    return &TestPage;
}

void *
lc_dma_alloc_attrs(struct device *Device, size_t Size, dma_addr_t *Address,
                   gfp_t Flags, unsigned long Attributes)
{
    if (FailAllocation)
        return NULL;
    if (Size != sizeof(Buffer))
        abort();
    ++Allocations;
    *Address = 0x12000;
    return Buffer;
}

void
lc_dma_free_attrs(struct device *Device, size_t Size, void *BufferAddress,
                  dma_addr_t Address, unsigned long Attributes)
{
    if (BufferAddress != Buffer || Address != 0x12000 || Size != sizeof(Buffer) ||
        Attributes != (DMA_ATTR_FORCE_CONTIGUOUS | DMA_ATTR_NO_WARN))
        abort();
    ++Releases;
}

int
main(void)
{
    struct ttm_pool Pool = {0};
    unsigned int Failures = 0;

    if (ttm_pool_alloc_page(&Pool, GFP_KERNEL, 1) != &TestPage || TestPage.private != 1)
        ++Failures;
    Pool.use_dma_alloc = true;
    FailAllocation = true;
    if (ttm_pool_alloc_page(&Pool, GFP_KERNEL, 1) || Metadata || Allocations || Releases)
        ++Failures;
    FailAllocation = false;
    if (ttm_pool_alloc_page(&Pool, GFP_KERNEL, 1) || Metadata || Allocations != 1 || Releases != 1)
        ++Failures;
    printf("3 checks, %u failures\n", Failures);
    return Failures != 0;
}
