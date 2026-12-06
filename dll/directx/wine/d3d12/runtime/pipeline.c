/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shared validation of pipeline state descriptions and input layouts
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "runtime_private.h"
#include <string.h>

static BOOL d3d12_dual_source_blend(D3D12_BLEND blend)
{
    return blend == D3D12_BLEND_SRC1_COLOR || blend == D3D12_BLEND_INV_SRC1_COLOR
            || blend == D3D12_BLEND_SRC1_ALPHA || blend == D3D12_BLEND_INV_SRC1_ALPHA;
}

HRESULT d3d12_runtime_check_graphics_pipeline(const struct d3d12_runtime *runtime,
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc, BOOL mesh, BOOL amplification)
{
    static const D3D12_PIPELINE_STATE_FLAGS dynamic_flags = D3D12_PIPELINE_STATE_FLAG_DYNAMIC_DEPTH_BIAS
            | D3D12_PIPELINE_STATE_FLAG_DYNAMIC_INDEX_BUFFER_STRIP_CUT;
    const D3D12_BLEND_DESC *blend = &desc->BlendState;
    const D3D12_RENDER_TARGET_BLEND_DESC *first = &blend->RenderTarget[0];
    UINT i;

    if (desc->NumRenderTargets > D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT
            || !d3d12_runtime_valid_node_mask(runtime, desc->NodeMask)
            || desc->IBStripCutValue > D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF)
        return E_INVALIDARG;
    if (!mesh && (desc->PrimitiveTopologyType < D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT
            || desc->PrimitiveTopologyType > D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH))
        return E_INVALIDARG;
    if (desc->Flags & ~(D3D12_PIPELINE_STATE_FLAG_TOOL_DEBUG | dynamic_flags))
        return E_INVALIDARG;
    if ((desc->Flags & dynamic_flags) && !runtime->dynamic_pipeline_flags)
        return E_INVALIDARG;
    if (mesh)
    {
        if (!runtime->mesh_shaders || desc->VS.BytecodeLength || desc->HS.BytecodeLength || desc->DS.BytecodeLength
                || desc->GS.BytecodeLength || desc->StreamOutput.NumEntries || desc->InputLayout.NumElements)
            return E_INVALIDARG;
    }
    else if (amplification || !desc->VS.pShaderBytecode || !desc->VS.BytecodeLength)
    {
        return E_INVALIDARG;
    }
    if ((desc->HS.pShaderBytecode || desc->DS.pShaderBytecode)
            && desc->PrimitiveTopologyType != D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH)
        return E_INVALIDARG;
    for (i = 0; i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        const D3D12_RENDER_TARGET_BLEND_DESC *target = &blend->RenderTarget[blend->IndependentBlendEnable ? i : 0];

        if (target->LogicOpEnable && (target->BlendEnable || blend->IndependentBlendEnable))
            return E_INVALIDARG;
        if (i >= desc->NumRenderTargets && desc->RTVFormats[i] != DXGI_FORMAT_UNKNOWN)
            return E_INVALIDARG;
    }
    if (first->BlendEnable && (d3d12_dual_source_blend(first->SrcBlend) || d3d12_dual_source_blend(first->DestBlend)
            || d3d12_dual_source_blend(first->SrcBlendAlpha) || d3d12_dual_source_blend(first->DestBlendAlpha)))
    {
        if (desc->NumRenderTargets > 1)
            return E_INVALIDARG;
        for (i = 1; blend->IndependentBlendEnable && i < D3D12_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
        {
            if (blend->RenderTarget[i].BlendEnable)
                return E_INVALIDARG;
        }
    }
    return S_OK;
}

HRESULT d3d12_runtime_check_compute_pipeline(const struct d3d12_runtime *runtime,
        const D3D12_COMPUTE_PIPELINE_STATE_DESC *desc)
{
    if (!desc || !d3d12_runtime_valid_node_mask(runtime, desc->NodeMask))
        return E_INVALIDARG;
    return S_OK;
}

BOOL d3d12_runtime_vertex_format(DXGI_FORMAT format)
{
    struct d3d12_format_info info;

    return d3d12_format_is_shader_view(format) && !d3d12_format_is_compressed(format)
            && !d3d12_format_is_planar_video(format) && !d3d12_format_is_packed_video(format)
            && d3d12_format_get_info(format, &info) && info.block_width == 1 && info.planes == 1;
}

UINT d3d12_runtime_format_bytes(DXGI_FORMAT format)
{
    struct d3d12_format_info info;

    return d3d12_format_get_info(format, &info) ? info.block_bytes : 0;
}

static UINT d3d12_element_alignment(DXGI_FORMAT format)
{
    UINT bytes = d3d12_runtime_format_bytes(format);

    return bytes && bytes < sizeof(UINT) ? bytes : sizeof(UINT);
}

UINT d3d12_runtime_element_offset(const D3D12_INPUT_ELEMENT_DESC *element, UINT next)
{
    UINT alignment = d3d12_element_alignment(element->Format);

    return element->AlignedByteOffset == D3D12_APPEND_ALIGNED_ELEMENT ? (next + alignment - 1) & ~(alignment - 1)
            : element->AlignedByteOffset;
}

static BOOL d3d12_fed_input(const D3D12_INPUT_LAYOUT_DESC *layout, const char *name, UINT index)
{
    UINT i;

    for (i = 0; i < layout->NumElements; ++i)
    {
        if (layout->pInputElementDescs[i].SemanticIndex == index
                && !_stricmp(layout->pInputElementDescs[i].SemanticName, name))
            return TRUE;
    }
    return FALSE;
}

BOOL d3d12_runtime_valid_input_layout(const D3D12_INPUT_LAYOUT_DESC *layout,
        const struct d3d12_runtime_signature *inputs, BOOL assembler)
{
    UINT classes[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT], rates[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT];
    UINT next[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT], moduli[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT];
    UINT residues[D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT], used = 0, i, j;

    if (layout->NumElements > D3D12_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT
            || (layout->NumElements && (!assembler || !layout->pInputElementDescs)))
        return FALSE;
    for (i = 0; i < layout->NumElements; ++i)
    {
        const D3D12_INPUT_ELEMENT_DESC *element = &layout->pInputElementDescs[i];
        SIZE_T length = element->SemanticName ? strlen(element->SemanticName) : 0;
        UINT slot = element->InputSlot, alignment, offset, residue;

        if (!length || (element->SemanticName[length - 1] >= '0' && element->SemanticName[length - 1] <= '9')
                || slot >= D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT
                || element->InputSlotClass > D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA
                || (element->InputSlotClass == D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA
                && element->InstanceDataStepRate)
                || !d3d12_runtime_vertex_format(element->Format))
            return FALSE;
        for (j = 0; j < i; ++j)
        {
            if (element->SemanticIndex == layout->pInputElementDescs[j].SemanticIndex
                    && !_stricmp(element->SemanticName, layout->pInputElementDescs[j].SemanticName))
                return FALSE;
        }
        if (!(used & (1u << slot)))
        {
            used |= 1u << slot;
            classes[slot] = element->InputSlotClass;
            rates[slot] = element->InstanceDataStepRate;
            next[slot] = 0;
            moduli[slot] = 1;
            residues[slot] = 0;
        }
        else if (classes[slot] != (UINT)element->InputSlotClass || rates[slot] != element->InstanceDataStepRate)
        {
            return FALSE;
        }
        alignment = d3d12_element_alignment(element->Format);
        offset = d3d12_runtime_element_offset(element, next[slot]);
        next[slot] = offset + d3d12_runtime_format_bytes(element->Format);
        /* Some start address of the slot must align every element of it. */
        residue = (alignment - offset % alignment) % alignment;
        if (alignment <= moduli[slot])
        {
            if (residues[slot] % alignment != residue)
                return FALSE;
            continue;
        }
        if (residue % moduli[slot] != residues[slot])
            return FALSE;
        moduli[slot] = alignment;
        residues[slot] = residue;
    }
    for (j = 0; inputs && j < inputs->count; ++j)
    {
        if (!inputs->elements[j].system_value && !d3d12_fed_input(layout, inputs->elements[j].name,
                inputs->elements[j].index))
            return FALSE;
    }
    return TRUE;
}
