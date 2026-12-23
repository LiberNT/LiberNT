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

static BOOL d3d12_valid_sample_counts(const struct d3d12_runtime *runtime,
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc)
{
    const UINT forced = desc->RasterizerState.ForcedSampleCount, samples = desc->SampleDesc.Count;

    if (!desc->NumRenderTargets && desc->DSVFormat == DXGI_FORMAT_UNKNOWN && samples > 1
            && !(runtime->outputless_sample_counts & samples))
        return FALSE;
    if (!forced)
        return TRUE;
    if (forced != 1 && forced != 4 && forced != 8 && forced != 16)
        return FALSE;
    return (forced == 1 || samples <= 1) && !desc->DepthStencilState.DepthEnable
            && !desc->DepthStencilState.StencilEnable && desc->DSVFormat == DXGI_FORMAT_UNKNOWN;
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
    if (!d3d12_valid_sample_counts(runtime, desc))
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

static BOOL d3d12_runtime_vertex_format(const struct d3d12_runtime_formats *formats, DXGI_FORMAT format)
{
    return (UINT)format < ARRAYSIZE(formats->support1)
            && (formats->support1[format] & D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER);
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

BOOL d3d12_runtime_valid_input_layout(const struct d3d12_runtime *runtime, const D3D12_INPUT_LAYOUT_DESC *layout,
        const struct d3d12_runtime_signature *inputs, BOOL assembler)
{
    const struct d3d12_runtime_formats *formats = d3d12_runtime_formats(runtime);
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

        if (!element->SemanticName || (length && element->SemanticName[length - 1] >= '0'
                && element->SemanticName[length - 1] <= '9')
                || slot >= D3D12_IA_VERTEX_INPUT_RESOURCE_SLOT_COUNT
                || element->InputSlotClass > D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA
                || (element->InputSlotClass == D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA
                && element->InstanceDataStepRate)
                || !d3d12_runtime_vertex_format(formats, element->Format))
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

static const UINT d3d12_no_register = ~0u;

static const struct d3d12_runtime_signature_element *d3d12_find_element(const struct d3d12_runtime_signature *signature,
        const char *name, UINT index, UINT stream)
{
    UINT i;

    for (i = 0; i < signature->count; ++i)
    {
        const struct d3d12_runtime_signature_element *element = &signature->elements[i];

        if (element->stream == stream && element->index == index && !_stricmp(element->name, name))
            return element;
    }
    return NULL;
}

static BOOL d3d12_same_storage(const struct d3d12_runtime_signature_element *output,
        const struct d3d12_runtime_signature_element *input)
{
    return output && output->register_index == input->register_index && output->component_type == input->component_type
            && output->min_precision == input->min_precision && !(input->mask & ~output->mask);
}

static BOOL d3d12_has_position(const struct d3d12_runtime_signature *outputs)
{
    UINT stream;

    for (stream = 0; stream < D3D12_SO_STREAM_COUNT; ++stream)
    {
        if (d3d12_find_element(outputs, "SV_Position", 0, stream))
            return TRUE;
    }
    return FALSE;
}

/* The rasterizer makes these values when the stage before it does not write them. */
static BOOL d3d12_rasterizer_value(const struct d3d12_runtime_signature_element *input, BOOL geometry)
{
    switch (input->system_value)
    {
        case D3D_NAME_PRIMITIVE_ID:
            return !geometry;
        case D3D_NAME_IS_FRONT_FACE:
        case D3D_NAME_SAMPLE_INDEX:
        case D3D_NAME_SHADINGRATE:
            return TRUE;
        default:
            return FALSE;
    }
}

static BOOL d3d12_inputs_link(const struct d3d12_runtime_signature *outputs,
        const struct d3d12_runtime_signature *inputs, BOOL pixel, BOOL geometry)
{
    UINT i;

    for (i = 0; i < inputs->count; ++i)
    {
        const struct d3d12_runtime_signature_element *input = &inputs->elements[i];
        const struct d3d12_runtime_signature_element *output = d3d12_find_element(outputs, input->name, input->index, 0);

        if (input->register_index == d3d12_no_register || (!output && pixel && d3d12_rasterizer_value(input, geometry)))
            continue;
        if (!d3d12_same_storage(output, input))
            return FALSE;
    }
    return TRUE;
}

static BOOL d3d12_signatures_match(const struct d3d12_runtime_signature *outputs, const struct d3d12_runtime_signature *inputs)
{
    UINT i, j, count[2] = { 0, 0 };

    for (i = 0; i < outputs->count; ++i)
        count[0] += outputs->elements[i].register_index != d3d12_no_register;
    for (j = 0; j < inputs->count; ++j)
    {
        const struct d3d12_runtime_signature_element *input = &inputs->elements[j], *output;

        if (input->register_index == d3d12_no_register)
            continue;
        ++count[1];
        output = d3d12_find_element(outputs, input->name, input->index, 0);
        if (!d3d12_same_storage(output, input) || output->mask != input->mask)
            return FALSE;
    }
    return count[0] == count[1];
}

static BOOL d3d12_geometry_input_matches(D3D12_PRIMITIVE_TOPOLOGY_TYPE topology, const struct d3d12_runtime_stage *hull,
        UINT primitive)
{
    if (hull->present)
    {
        switch (hull->primitive)
        {
            case D3D_TESSELLATOR_OUTPUT_POINT:
                return primitive == D3D_PRIMITIVE_POINT;
            case D3D_TESSELLATOR_OUTPUT_LINE:
                return primitive == D3D_PRIMITIVE_LINE;
            default:
                return primitive == D3D_PRIMITIVE_TRIANGLE;
        }
    }
    switch (topology)
    {
        case D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT:
            return primitive == D3D_PRIMITIVE_POINT;
        case D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE:
            return primitive == D3D_PRIMITIVE_LINE || primitive == D3D_PRIMITIVE_LINE_ADJ;
        case D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE:
            return primitive == D3D_PRIMITIVE_TRIANGLE || primitive == D3D_PRIMITIVE_TRIANGLE_ADJ;
        case D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH:
            return primitive >= D3D_PRIMITIVE_1_CONTROL_POINT_PATCH && primitive <= D3D_PRIMITIVE_32_CONTROL_POINT_PATCH;
        default:
            return FALSE;
    }
}

BOOL d3d12_runtime_stages_link(const D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc, const struct d3d12_runtime_stages *stages)
{
    const UINT stream = desc->StreamOutput.NumEntries ? desc->StreamOutput.RasterizedStream : 0;
    const struct d3d12_runtime_stage *hull = &stages->hull, *domain = &stages->domain, *last = &stages->vertex;
    const BOOL depth = desc->DSVFormat != DXGI_FORMAT_UNKNOWN
            && (desc->DepthStencilState.DepthEnable || desc->DepthStencilState.StencilEnable);

    if (hull->present != domain->present
            || (hull->present && desc->PrimitiveTopologyType != D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH))
        return FALSE;
    /* Patches that are not tessellated cannot be drawn. */
    if (!hull->present && desc->PrimitiveTopologyType == D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH
            && (stages->pixel.present || depth))
        return FALSE;
    if (hull->present)
    {
        if (!d3d12_inputs_link(&last->output, &hull->input, FALSE, FALSE)
                || !d3d12_signatures_match(&hull->output, &domain->input)
                || !d3d12_signatures_match(&hull->patch, &domain->patch)
                || hull->output_points != domain->input_points || hull->domain != domain->domain)
            return FALSE;
        last = domain;
    }
    if (stages->geometry.present)
    {
        if (!d3d12_inputs_link(&last->output, &stages->geometry.input, FALSE, FALSE)
                || !d3d12_geometry_input_matches(desc->PrimitiveTopologyType, hull, stages->geometry.primitive))
            return FALSE;
        last = &stages->geometry;
    }
    if (stream == D3D12_SO_NO_RASTERIZED_STREAM)
        return TRUE;
    if (stream >= D3D12_SO_STREAM_COUNT || !(last->streams & (1u << stream)))
        return FALSE;
    if ((stages->pixel.present || depth) && !d3d12_has_position(&last->output))
        return FALSE;
    /* Whatever stream is drawn, the pixel shader is checked against the first one. */
    return !stages->pixel.present
            || d3d12_inputs_link(&last->output, &stages->pixel.input, TRUE, stages->geometry.present);
}
