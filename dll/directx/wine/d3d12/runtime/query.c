/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation of query heaps and command signatures
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "runtime_private.h"

HRESULT d3d12_runtime_check_query_heap(const struct d3d12_runtime *runtime, const D3D12_QUERY_HEAP_DESC *desc, void **out)
{
    if (out)
        *out = NULL;
    if (!desc)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (!desc->Count || !d3d12_runtime_valid_node_mask(runtime, desc->NodeMask))
        return E_INVALIDARG;
    switch ((UINT)desc->Type)
    {
        case D3D12_QUERY_HEAP_TYPE_OCCLUSION:
        case D3D12_QUERY_HEAP_TYPE_TIMESTAMP:
        case D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS:
        case D3D12_QUERY_HEAP_TYPE_SO_STATISTICS:
        case D3D12_QUERY_HEAP_TYPE_COPY_QUEUE_TIMESTAMP:
        /* Type 6 has no name in the headers but is accepted. */
        case 6:
            break;
        case D3D12_QUERY_HEAP_TYPE_VIDEO_DECODE_STATISTICS:
            if (!runtime->callbacks->video_list_type_supported || !runtime->callbacks->video_list_type_supported(
                    runtime->context, D3D12_COMMAND_LIST_TYPE_VIDEO_DECODE, TRUE))
                return E_INVALIDARG;
            break;
        case D3D12_QUERY_HEAP_TYPE_PIPELINE_STATISTICS1:
            if (!runtime->mesh_shaders)
                return E_INVALIDARG;
            break;
        default:
            return E_INVALIDARG;
    }
    if (!out)
        return E_UNEXPECTED;
    return S_OK;
}

static BOOL d3d12_valid_root_argument(const struct d3d12_runtime_root_signature *root, UINT parameter, UINT type,
        UINT *last, BOOL *first)
{
    if (!root || parameter >= root->parameter_count || root->parameter_types[parameter] != type)
        return FALSE;
    if (!*first && parameter < *last)
        return FALSE;
    *last = parameter;
    *first = FALSE;
    return TRUE;
}

static BOOL d3d12_valid_command_signature(const D3D12_COMMAND_SIGNATURE_DESC *desc,
        const struct d3d12_runtime_root_signature *root, UINT raytracing_tier)
{
    D3D12_INDIRECT_ARGUMENT_TYPE action = desc->pArgumentDescs[desc->NumArgumentDescs - 1].Type;
    UINT size = 0, vertex_slots = 0, last = 0, constant_end = 0, i;
    BOOL first = TRUE, index_buffer = FALSE;

    for (i = 0; i < desc->NumArgumentDescs; ++i)
    {
        const D3D12_INDIRECT_ARGUMENT_DESC *argument = &desc->pArgumentDescs[i];
        UINT parameter, previous = last;
        BOOL repeated = !first;

        switch (argument->Type)
        {
            case D3D12_INDIRECT_ARGUMENT_TYPE_DRAW:
            case D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED:
            case D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH:
            case D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH:
            case D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS:
                if (i != desc->NumArgumentDescs - 1)
                    return FALSE;
                size += argument->Type == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW ? sizeof(D3D12_DRAW_ARGUMENTS)
                        : argument->Type == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED ? sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)
                        : argument->Type == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH ? sizeof(D3D12_DISPATCH_ARGUMENTS)
                        : argument->Type == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS ? sizeof(D3D12_DISPATCH_RAYS_DESC)
                        : sizeof(D3D12_DISPATCH_MESH_ARGUMENTS);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW:
                if (argument->VertexBuffer.Slot >= D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT
                        || (vertex_slots & (1u << argument->VertexBuffer.Slot)))
                    return FALSE;
                vertex_slots |= 1u << argument->VertexBuffer.Slot;
                size += sizeof(D3D12_VERTEX_BUFFER_VIEW);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW:
                if (index_buffer)
                    return FALSE;
                index_buffer = TRUE;
                size += sizeof(D3D12_INDEX_BUFFER_VIEW);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT:
                parameter = argument->Constant.RootParameterIndex;
                if (!d3d12_valid_root_argument(root, parameter, D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, &last, &first)
                        || !argument->Constant.Num32BitValuesToSet
                        || argument->Constant.DestOffsetIn32BitValues > root->parameter_constants[parameter]
                        || argument->Constant.Num32BitValuesToSet
                        > root->parameter_constants[parameter] - argument->Constant.DestOffsetIn32BitValues
                        || (repeated && parameter == previous && argument->Constant.DestOffsetIn32BitValues < constant_end))
                    return FALSE;
                constant_end = argument->Constant.DestOffsetIn32BitValues + argument->Constant.Num32BitValuesToSet;
                size += argument->Constant.Num32BitValuesToSet * sizeof(UINT);
                break;
            case D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW:
            case D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW:
            case D3D12_INDIRECT_ARGUMENT_TYPE_UNORDERED_ACCESS_VIEW:
                parameter = argument->ConstantBufferView.RootParameterIndex;
                if (!d3d12_valid_root_argument(root, parameter, argument->Type
                        == D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW ? D3D12_ROOT_PARAMETER_TYPE_CBV
                        : argument->Type == D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW
                        ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV, &last, &first)
                        || (repeated && parameter == previous))
                    return FALSE;
                size += sizeof(D3D12_GPU_VIRTUAL_ADDRESS);
                break;
            /* TODO: accept incrementing constants once execute indirect tier 1.1 is reported */
            default:
                return FALSE;
        }
    }
    if (action != D3D12_INDIRECT_ARGUMENT_TYPE_DRAW && action != D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED
            && action != D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH && action != D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH
            && (action != D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS || raytracing_tier < D3D12_RAYTRACING_TIER_1_1))
        return FALSE;
    if ((vertex_slots && action != D3D12_INDIRECT_ARGUMENT_TYPE_DRAW && action != D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED)
            || (index_buffer && action != D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED))
        return FALSE;
    if (first != !root)
        return FALSE;
    return desc->ByteStride >= size && !(desc->ByteStride % sizeof(UINT));
}

HRESULT d3d12_runtime_check_command_signature(const struct d3d12_runtime *runtime, const D3D12_COMMAND_SIGNATURE_DESC *desc,
        const struct d3d12_runtime_root_signature *root, void **out)
{
    if (out)
        *out = NULL;
    if (!desc)
        return E_INVALIDARG;
    if (d3d12_runtime_device_removed(runtime))
        return DXGI_ERROR_DEVICE_REMOVED;
    if (!desc->NumArgumentDescs || !desc->pArgumentDescs
            || !d3d12_runtime_valid_node_mask(runtime, desc->NodeMask) || !d3d12_valid_command_signature(desc, root, runtime->raytracing_tier))
        return E_INVALIDARG;
    if (!out)
        return E_UNEXPECTED;
    return S_OK;
}
