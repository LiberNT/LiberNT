/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation of root signature blobs and descriptions
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "runtime_private.h"

struct d3d12_register_range
{
    UINT type, space, base, visibility;
    UINT64 count;
};

static HRESULT d3d12_add_register_range(struct d3d12_register_range *ranges, UINT capacity, UINT *count, UINT type,
        UINT space, UINT base, UINT64 registers, D3D12_SHADER_VISIBILITY visibility)
{
    struct d3d12_register_range *range;

    if (*count >= capacity)
        return E_INVALIDARG;
    range = &ranges[(*count)++];
    range->type = type;
    range->space = space;
    range->base = base;
    range->count = registers;
    range->visibility = visibility;
    return S_OK;
}

static BOOL d3d12_valid_root_parameter_flags(const D3D12_ROOT_PARAMETER1 *parameter, BOOL mesh)
{
    UINT i;

    if (parameter->ShaderVisibility > (mesh ? D3D12_SHADER_VISIBILITY_MESH : D3D12_SHADER_VISIBILITY_PIXEL))
        return FALSE;
    if (parameter->ParameterType == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS)
        return TRUE;
    if (parameter->ParameterType != D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE)
        return (UINT)parameter->Descriptor.Flags <= 0xffff;
    for (i = 0; i < parameter->DescriptorTable.NumDescriptorRanges; ++i)
    {
        const D3D12_DESCRIPTOR_RANGE1 *range = &parameter->DescriptorTable.pDescriptorRanges[i];

        if (range->RangeType > D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER
                || (UINT)range->Flags > ((UINT)D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_STATIC_KEEPING_BUFFER_BOUNDS_CHECKS << 1) - 1)
            return FALSE;
    }
    return TRUE;
}

HRESULT d3d12_runtime_check_root_signature_blob(const struct d3d12_runtime *runtime, UINT node_mask, const void *bytecode,
        SIZE_T length, void **out)
{
    const BYTE *data = bytecode;
    UINT size, parts, offset, i;

    if (out)
        *out = NULL;
    if (!d3d12_runtime_valid_node_mask(runtime, node_mask))
        return E_INVALIDARG;
    if (!bytecode || !length)
        return E_FAIL;
    if (length < 32 || memcmp(data, "DXBC", 4))
        return E_FAIL;
    memcpy(&size, data + 24, sizeof(size));
    memcpy(&parts, data + 28, sizeof(parts));
    if (size != length || parts > (length - 32) / sizeof(UINT))
        return E_INVALIDARG;
    for (i = 0; i < parts; ++i)
    {
        memcpy(&offset, data + 32 + i * sizeof(UINT), sizeof(offset));
        if (offset <= length - 8 && !memcmp(data + offset, "RTS0", 4))
            return S_OK;
    }
    return E_FAIL;
}

BOOL d3d12_runtime_same_root_signature(const void *cached, const void *bytecode, SIZE_T length)
{
    /* The container checksum, bytes 4 to 19, does not identify the root signature. */
    static const SIZE_T checksum_start = 4, checksum_end = 20;
    const BYTE *a = cached, *b = bytecode;

    if (length < checksum_end)
        return !memcmp(a, b, length);
    return !memcmp(a, b, checksum_start) && !memcmp(a + checksum_end, b + checksum_end, length - checksum_end);
}

HRESULT d3d12_runtime_validate_root_signature(const struct d3d12_runtime *runtime, const D3D12_ROOT_SIGNATURE_DESC2 *desc)
{
    UINT capacity = desc->NumStaticSamplers, count = 0, cost = 0, i, j;
    BOOL local = !!(desc->Flags & D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE);
    struct d3d12_register_range *ranges;
    HRESULT hr = S_OK;

    if (((UINT)desc->Flags & 0x7fff0000) || (local && (!runtime->raytracing_tier
            || desc->Flags != D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE)))
        return E_FAIL;
    for (i = 0; i < desc->NumParameters; ++i)
    {
        if (!d3d12_valid_root_parameter_flags(&desc->pParameters[i], runtime->mesh_shaders)
                || (local && desc->pParameters[i].ShaderVisibility != D3D12_SHADER_VISIBILITY_ALL))
            return E_FAIL;
        capacity += desc->pParameters[i].ParameterType == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE
                ? desc->pParameters[i].DescriptorTable.NumDescriptorRanges : 1;
    }
    for (i = 0; i < desc->NumStaticSamplers; ++i)
    {
        if (local && desc->pStaticSamplers[i].ShaderVisibility != D3D12_SHADER_VISIBILITY_ALL)
            return E_FAIL;
    }
    /* TODO: check the filters, address modes and visibility of static samplers */
    if (!capacity)
        return S_OK;
    if (!(ranges = HeapAlloc(GetProcessHeap(), 0, capacity * sizeof(*ranges))))
        return E_OUTOFMEMORY;

    for (i = 0; i < desc->NumParameters && SUCCEEDED(hr); ++i)
    {
        const D3D12_ROOT_PARAMETER1 *parameter = &desc->pParameters[i];

        switch (parameter->ParameterType)
        {
            case D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE:
            {
                BOOL unbounded = FALSE;
                UINT64 table_offset = 0;

                cost += 1;
                for (j = 0; j < parameter->DescriptorTable.NumDescriptorRanges && SUCCEEDED(hr); ++j)
                {
                    const D3D12_DESCRIPTOR_RANGE1 *range = &parameter->DescriptorTable.pDescriptorRanges[j];
                    UINT64 start = range->OffsetInDescriptorsFromTableStart == D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND
                            ? table_offset : range->OffsetInDescriptorsFromTableStart;
                    UINT64 registers;

                    if (!range->NumDescriptors
                            || (range->NumDescriptors != UINT_MAX
                            && (range->NumDescriptors > UINT_MAX - range->BaseShaderRegister
                            || start + range->NumDescriptors > UINT_MAX))
                            || (unbounded && range->OffsetInDescriptorsFromTableStart
                            == D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND))
                    {
                        hr = E_FAIL;
                        break;
                    }
                    table_offset = start + range->NumDescriptors;
                    registers = range->NumDescriptors == UINT_MAX
                            ? 0x100000000ull - range->BaseShaderRegister : range->NumDescriptors;
                    if (range->NumDescriptors == UINT_MAX)
                        unbounded = TRUE;
                    hr = d3d12_add_register_range(ranges, capacity, &count, range->RangeType, range->RegisterSpace,
                            range->BaseShaderRegister, registers, parameter->ShaderVisibility);
                }
                break;
            }
            case D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS:
                cost += parameter->Constants.Num32BitValues;
                hr = d3d12_add_register_range(ranges, capacity, &count, D3D12_DESCRIPTOR_RANGE_TYPE_CBV,
                        parameter->Constants.RegisterSpace, parameter->Constants.ShaderRegister, 1,
                        parameter->ShaderVisibility);
                break;
            case D3D12_ROOT_PARAMETER_TYPE_CBV:
            case D3D12_ROOT_PARAMETER_TYPE_SRV:
            case D3D12_ROOT_PARAMETER_TYPE_UAV:
                cost += 2;
                hr = d3d12_add_register_range(ranges, capacity, &count,
                        parameter->ParameterType == D3D12_ROOT_PARAMETER_TYPE_CBV ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV
                        : parameter->ParameterType == D3D12_ROOT_PARAMETER_TYPE_SRV ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV
                        : D3D12_DESCRIPTOR_RANGE_TYPE_UAV, parameter->Descriptor.RegisterSpace,
                        parameter->Descriptor.ShaderRegister, 1, parameter->ShaderVisibility);
                break;
            default:
                hr = E_INVALIDARG;
                break;
        }
    }
    if (SUCCEEDED(hr) && !local && cost > D3D12_MAX_ROOT_COST)
        hr = E_INVALIDARG;
    for (i = 0; i < desc->NumStaticSamplers && SUCCEEDED(hr); ++i)
        hr = d3d12_add_register_range(ranges, capacity, &count, D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER,
                desc->pStaticSamplers[i].RegisterSpace, desc->pStaticSamplers[i].ShaderRegister, 1,
                desc->pStaticSamplers[i].ShaderVisibility);

    for (i = 0; i < count && SUCCEEDED(hr); ++i)
    {
        for (j = i + 1; j < count; ++j)
        {
            const struct d3d12_register_range *a = &ranges[i], *b = &ranges[j];

            if (a->type != b->type || a->space != b->space)
                continue;
            if (a->visibility != D3D12_SHADER_VISIBILITY_ALL && b->visibility != D3D12_SHADER_VISIBILITY_ALL
                    && a->visibility != b->visibility)
                continue;
            if (a->base < b->base + b->count && b->base < a->base + a->count)
            {
                hr = E_FAIL;
                break;
            }
        }
    }
    HeapFree(GetProcessHeap(), 0, ranges);
    return hr;
}
