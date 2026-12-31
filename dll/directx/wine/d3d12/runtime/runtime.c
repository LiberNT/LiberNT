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

    memset(runtime, 0, sizeof(*runtime));
    runtime->callbacks = callbacks;
    runtime->context = context;
    runtime->removed_reason = removed_reason;
    runtime->node_count = node_count;
    runtime->anisotropic_point_mip = FALSE;
    runtime->mesh_shaders = FALSE;
    runtime->outputless_sample_counts = 1;
    runtime->max_sampler_heap_size = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
    runtime->resource_heap_tier = D3D12_RESOURCE_HEAP_TIER_1;
    runtime->uma = FALSE;
    runtime->gpu_upload_heaps = FALSE;
    runtime->unrestricted_copy_pitch = FALSE;
    runtime->sample_positions_tier = D3D12_PROGRAMMABLE_SAMPLE_POSITIONS_TIER_NOT_SUPPORTED;
}

void d3d12_runtime_set_formats(struct d3d12_runtime *runtime, const struct d3d12_runtime_formats *formats)
{
    assert(formats);
    WritePointerRelease((void *volatile *)&runtime->formats, (void *)formats);
}

const struct d3d12_runtime_formats *d3d12_runtime_formats(const struct d3d12_runtime *runtime)
{
    const struct d3d12_runtime_formats *formats = ReadPointerAcquire((void *volatile *)&runtime->formats);

    assert(formats);
    return formats;
}

BOOL d3d12_runtime_valid_node_mask(const struct d3d12_runtime *runtime, UINT mask)
{
    return !(mask & (mask - 1)) && mask < 1u << runtime->node_count;
}

BOOL d3d12_runtime_existing_nodes(const struct d3d12_runtime *runtime, UINT mask)
{
    return !(mask & ~((1u << runtime->node_count) - 1));
}

UINT d3d12_runtime_creation_node_mask(UINT mask)
{
    return mask ? mask : 1;
}

void d3d12_runtime_remove_device(const struct d3d12_runtime *runtime, HRESULT reason)
{
    assert(FAILED(reason));
    InterlockedCompareExchange((LONG volatile *)runtime->removed_reason, reason, S_OK);
}

BOOL d3d12_runtime_device_removed(const struct d3d12_runtime *runtime)
{
    return FAILED(ReadAcquire((LONG volatile *)runtime->removed_reason));
}

HRESULT d3d12_runtime_feature_levels(D3D12_FEATURE_DATA_FEATURE_LEVELS *data, D3D_FEATURE_LEVEL device_level)
{
    UINT i;

    if (!data->NumFeatureLevels || !data->pFeatureLevelsRequested)
        return E_INVALIDARG;
    data->MaxSupportedFeatureLevel = (D3D_FEATURE_LEVEL)0;
    for (i = 0; i < data->NumFeatureLevels; ++i)
    {
        D3D_FEATURE_LEVEL level = data->pFeatureLevelsRequested[i];

        if (level <= device_level && level > data->MaxSupportedFeatureLevel)
            data->MaxSupportedFeatureLevel = level;
    }
    return data->MaxSupportedFeatureLevel ? S_OK : DXGI_ERROR_UNSUPPORTED;
}

BOOL d3d12_runtime_valid_feature_level(D3D_FEATURE_LEVEL level)
{
    switch (level)
    {
        case D3D_FEATURE_LEVEL_1_0_CORE:
        case D3D_FEATURE_LEVEL_11_0:
        case D3D_FEATURE_LEVEL_11_1:
        case D3D_FEATURE_LEVEL_12_0:
        case D3D_FEATURE_LEVEL_12_1:
        case D3D_FEATURE_LEVEL_12_2:
            return TRUE;
        default:
            return FALSE;
    }
}

HRESULT d3d12_runtime_root_signature_feature(const D3D12_FEATURE_DATA_ROOT_SIGNATURE *data)
{
    if (data->HighestVersion < D3D_ROOT_SIGNATURE_VERSION_1_0 || data->HighestVersion > D3D_ROOT_SIGNATURE_VERSION_1_2)
        return E_INVALIDARG;
    return S_OK;
}

HRESULT d3d12_runtime_session_types(const struct d3d12_runtime *runtime,
        const D3D12_FEATURE_DATA_PROTECTED_RESOURCE_SESSION_TYPES *data)
{
    if (data->NodeIndex >= runtime->node_count || data->Count)
        return E_INVALIDARG;
    return S_OK;
}

