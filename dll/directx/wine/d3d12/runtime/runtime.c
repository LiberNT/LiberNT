/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation state: node masks and device removal
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "runtime_private.h"

void d3d12_runtime_init(struct d3d12_runtime *runtime, const struct d3d12_runtime_callbacks *callbacks, void *context,
        HRESULT *removed_reason, UINT node_count)
{
    assert(runtime);
    assert(callbacks);
    assert(removed_reason);
    assert(node_count && node_count <= 32);

    runtime->callbacks = callbacks;
    runtime->context = context;
    runtime->removed_reason = removed_reason;
    runtime->node_count = node_count;
    runtime->anisotropic_point_mip = FALSE;
}

BOOL d3d12_runtime_valid_node_mask(const struct d3d12_runtime *runtime, UINT mask)
{
    return !(mask & (mask - 1)) && mask < 1u << runtime->node_count;
}

BOOL d3d12_runtime_existing_nodes(const struct d3d12_runtime *runtime, UINT mask)
{
    return !(mask & ~((1u << runtime->node_count) - 1));
}

void d3d12_runtime_remove_device(const struct d3d12_runtime *runtime, HRESULT reason)
{
    assert(FAILED(reason));
    InterlockedCompareExchange((LONG volatile *)runtime->removed_reason, reason, S_OK);
}
