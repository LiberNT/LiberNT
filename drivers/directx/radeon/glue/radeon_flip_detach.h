/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Retire a scanout slot before reuse or teardown
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static
inline
void
RadeonRetireFlipSlot(
    struct dma_fence **Slot,
    struct dma_fence_cb *Callback,
    long Timeout)
{
    struct dma_fence *Fence = *Slot;

    if (!Fence)
        return;

    if (Timeout)
        (void)dma_fence_wait_timeout(Fence, false, Timeout);

    /* Removal takes the fence lock and waits for any running callback. */
    dma_fence_remove_callback(Fence, Callback);
    *Slot = NULL;
    dma_fence_put(Fence);
}
