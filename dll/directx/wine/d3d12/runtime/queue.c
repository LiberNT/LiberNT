/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation of command queues, allocators and lists
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "runtime_private.h"

static BOOL d3d12_runtime_list_type_supported(const struct d3d12_runtime *runtime, D3D12_COMMAND_LIST_TYPE type,
        BOOL queue)
{
    switch (type)
    {
        case D3D12_COMMAND_LIST_TYPE_DIRECT:
        case D3D12_COMMAND_LIST_TYPE_COMPUTE:
        case D3D12_COMMAND_LIST_TYPE_COPY:
            return TRUE;
        case D3D12_COMMAND_LIST_TYPE_BUNDLE:
            return !queue;
        case D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE:
        case D3D12_COMMAND_LIST_TYPE_VIDEO_PROCESS:
        case D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE:
            return runtime->callbacks->video_list_type_supported
                    && runtime->callbacks->video_list_type_supported(runtime->context, type, queue);
        default:
            return FALSE;
    }
}

HRESULT d3d12_runtime_check_command_queue(const struct d3d12_runtime *runtime, const D3D12_COMMAND_QUEUE_DESC *desc,
        void **out)
{
    if (out)
        *out = NULL;
    if (!desc)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if ((desc->Priority != D3D12_COMMAND_QUEUE_PRIORITY_NORMAL && desc->Priority != D3D12_COMMAND_QUEUE_PRIORITY_HIGH
            && desc->Priority != D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME)
            || (desc->Flags & ~D3D12_COMMAND_QUEUE_FLAG_DISABLE_GPU_TIMEOUT)
            || !d3d12_runtime_valid_node_mask(runtime, desc->NodeMask))
        return E_INVALIDARG;
    if (!d3d12_runtime_list_type_supported(runtime, desc->Type, TRUE))
        return E_INVALIDARG;
    /* TODO: create global realtime queues once a back end reports their support */
    if (desc->Priority == D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME)
        return DXGI_ERROR_UNSUPPORTED;
    if (!out)
        return E_UNEXPECTED;
    return S_OK;
}

HRESULT d3d12_runtime_check_command_allocator(const struct d3d12_runtime *runtime, D3D12_COMMAND_LIST_TYPE type,
        void **out)
{
    if (out)
        *out = NULL;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (!d3d12_runtime_list_type_supported(runtime, type, FALSE))
        return E_INVALIDARG;
    if (!out)
        return E_UNEXPECTED;
    return S_OK;
}

HRESULT d3d12_runtime_check_command_list(const struct d3d12_runtime *runtime, UINT node_mask, D3D12_COMMAND_LIST_TYPE type,
        BOOL have_allocator, D3D12_COMMAND_LIST_TYPE allocator_type, void **out)
{
    if (out)
        *out = NULL;
    if (!have_allocator)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (!d3d12_runtime_valid_node_mask(runtime, node_mask))
        return E_INVALIDARG;
    if (allocator_type != type)
        return E_INVALIDARG;
    if (!out)
        return E_UNEXPECTED;
    return S_OK;
}

HRESULT d3d12_runtime_check_command_list1(const struct d3d12_runtime *runtime, UINT node_mask,
        D3D12_COMMAND_LIST_TYPE type, void **out)
{
    if (out)
        *out = NULL;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (!d3d12_runtime_valid_node_mask(runtime, node_mask))
        return E_INVALIDARG;
    if (!d3d12_runtime_list_type_supported(runtime, type, FALSE))
        return E_INVALIDARG;
    if (!out)
        return E_UNEXPECTED;
    return S_OK;
}

HRESULT d3d12_runtime_queue_priority(D3D12_FEATURE_DATA_COMMAND_QUEUE_PRIORITY *data)
{
    if ((UINT)data->CommandListType > D3D12_COMMAND_LIST_TYPE_VIDEO_ENCODE)
        return E_INVALIDARG;
    switch (data->Priority)
    {
        case D3D12_COMMAND_QUEUE_PRIORITY_NORMAL:
        case D3D12_COMMAND_QUEUE_PRIORITY_HIGH:
            data->PriorityForTypeIsSupported = TRUE;
            return S_OK;
        case D3D12_COMMAND_QUEUE_PRIORITY_GLOBAL_REALTIME:
            data->PriorityForTypeIsSupported = FALSE;
            return S_OK;
        default:
            return E_INVALIDARG;
    }
}
