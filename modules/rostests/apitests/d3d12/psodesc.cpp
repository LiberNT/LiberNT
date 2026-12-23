/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Pipeline state creation checks the node, topology, strip cut and input layout
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

#define MAX_ELEMENTS 40

static const char *const texcoord = "TEXCOORD";

static ID3D12RootSignature *CreateRoot(ID3D12Device *device, D3D12_ROOT_SIGNATURE_FLAGS flags)
{
    D3D12_ROOT_SIGNATURE_DESC desc = {};
    ID3D12RootSignature *root = NULL;
    ID3DBlob *blob = NULL;
    HRESULT hr;

    desc.Flags = flags;
    hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "D3D12SerializeRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return NULL;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), __uuidof(ID3D12RootSignature),
            reinterpret_cast<void **>(&root));
    ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
    blob->Release();
    return root;
}

static void BaseDesc(D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc, ID3D12RootSignature *root,
        D3D12_INPUT_ELEMENT_DESC *elements)
{
    memset(desc, 0, sizeof(*desc));
    desc->pRootSignature = root;
    desc->VS.pShaderBytecode = vs_position_code;
    desc->VS.BytecodeLength = vs_position_code_size;
    desc->PS.pShaderBytecode = ps_green_code;
    desc->PS.BytecodeLength = ps_green_code_size;
    desc->BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc->SampleMask = ~0u;
    desc->RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc->RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc->RasterizerState.DepthClipEnable = TRUE;
    desc->PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc->NumRenderTargets = 1;
    desc->RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc->SampleDesc.Count = 1;
    memset(elements, 0, MAX_ELEMENTS * sizeof(*elements));
    elements[0].SemanticName = "POSITION";
    elements[0].Format = DXGI_FORMAT_R32G32_FLOAT;
    desc->InputLayout.pInputElementDescs = elements;
    desc->InputLayout.NumElements = 1;
}

static void AddElement(D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc, D3D12_INPUT_ELEMENT_DESC *elements,
        const char *name, UINT index, DXGI_FORMAT format, UINT slot, UINT offset, UINT classification, UINT rate)
{
    D3D12_INPUT_ELEMENT_DESC *element = &elements[desc->InputLayout.NumElements++];

    element->SemanticName = name;
    element->SemanticIndex = index;
    element->Format = format;
    element->InputSlot = slot;
    element->AlignedByteOffset = offset;
    element->InputSlotClass = static_cast<D3D12_INPUT_CLASSIFICATION>(classification);
    element->InstanceDataStepRate = rate;
}

static void Check(ID3D12Device *device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *desc, const char *name,
        HRESULT expected)
{
    ID3D12PipelineState *state = NULL;
    HRESULT hr;

    hr = device->CreateGraphicsPipelineState(desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&state));
    ok(hr == expected, "%s: CreateGraphicsPipelineState returned %#lx\n", name, hr);
    ok((state != NULL) == SUCCEEDED(hr), "%s: state %p\n", name, state);
    if (state) state->Release();
}

static void TestCompute(ID3D12Device *device)
{
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    D3D12_ROOT_PARAMETER parameters[3] = {};
    D3D12_ROOT_SIGNATURE_DESC root_desc = {};
    ID3D12RootSignature *root = NULL;
    ID3D12PipelineState *state;
    ID3DBlob *blob = NULL;
    HRESULT hr;

    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[1].Constants.ShaderRegister = 1;
    parameters[1].Constants.Num32BitValues = 1;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    root_desc.NumParameters = 3;
    root_desc.pParameters = parameters;
    hr = D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "D3D12SerializeRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), __uuidof(ID3D12RootSignature),
            reinterpret_cast<void **>(&root));
    blob->Release();
    ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return;

    desc.pRootSignature = root;
    desc.CS.pShaderBytecode = cs_root_state_code;
    desc.CS.BytecodeLength = cs_root_state_code_size;
    hr = device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState), NULL);
    ok(hr == S_FALSE, "compute without an output: %#lx\n", hr);
    desc.NodeMask = 1;
    state = NULL;
    hr = device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&state));
    ok(hr == S_OK, "compute on node 1: %#lx\n", hr);
    if (state) state->Release();
    desc.NodeMask = 2;
    state = NULL;
    hr = device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&state));
    ok(hr == E_INVALIDARG, "compute on node 2: %#lx\n", hr);
    if (state) state->Release();
    root->Release();
}

START_TEST(psodesc)
{
    D3D12_INPUT_ELEMENT_DESC elements[MAX_ELEMENTS];
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc;
    ID3D12RootSignature *root, *plain;
    ID3D12Device *device;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    root = CreateRoot(device, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);
    plain = CreateRoot(device, D3D12_ROOT_SIGNATURE_FLAG_NONE);
    if (!root || !plain)
    {
        if (root) root->Release();
        if (plain) plain->Release();
        device->Release();
        return;
    }

    BaseDesc(&desc, root, elements);
    Check(device, &desc, "base", S_OK);
    hr = device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState), NULL);
    ok(hr == S_FALSE, "without an output: %#lx\n", hr);
    desc.NodeMask = 1;
    Check(device, &desc, "node 1", S_OK);
    desc.NodeMask = 2;
    Check(device, &desc, "node 2", E_INVALIDARG);

    BaseDesc(&desc, root, elements);
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    Check(device, &desc, "points", S_OK);
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_UNDEFINED;
    Check(device, &desc, "undefined topology", E_INVALIDARG);
    desc.PrimitiveTopologyType = static_cast<D3D12_PRIMITIVE_TOPOLOGY_TYPE>(5);
    Check(device, &desc, "topology type 5", E_INVALIDARG);
    BaseDesc(&desc, root, elements);
    desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF;
    Check(device, &desc, "32-bit strip cut", S_OK);
    desc.IBStripCutValue = static_cast<D3D12_INDEX_BUFFER_STRIP_CUT_VALUE>(3);
    Check(device, &desc, "strip cut 3", E_INVALIDARG);

    BaseDesc(&desc, plain, elements);
    Check(device, &desc, "layout without input assembler access", E_INVALIDARG);
    desc.InputLayout.NumElements = 0;
    desc.VS.pShaderBytecode = vs_fullscreen_code;
    desc.VS.BytecodeLength = vs_fullscreen_code_size;
    Check(device, &desc, "no layout without input assembler access", S_OK);

    BaseDesc(&desc, root, elements);
    for (UINT i = 0; i < D3D12_IA_VERTEX_INPUT_STRUCTURE_ELEMENT_COUNT - 1; ++i)
        AddElement(&desc, elements, texcoord, i, DXGI_FORMAT_R32_FLOAT, 1, D3D12_APPEND_ALIGNED_ELEMENT, 0, 0);
    Check(device, &desc, "most elements", S_OK);
    AddElement(&desc, elements, texcoord, 99, DXGI_FORMAT_R32_FLOAT, 1, D3D12_APPEND_ALIGNED_ELEMENT, 0, 0);
    Check(device, &desc, "too many elements", E_INVALIDARG);

    BaseDesc(&desc, root, elements);
    elements[0].InputSlotClass = static_cast<D3D12_INPUT_CLASSIFICATION>(2);
    Check(device, &desc, "classification 2", E_INVALIDARG);
    BaseDesc(&desc, root, elements);
    elements[0].InstanceDataStepRate = 1;
    Check(device, &desc, "vertex data with a step rate", E_INVALIDARG);
    BaseDesc(&desc, root, elements);
    elements[0].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA;
    elements[0].InstanceDataStepRate = 0;
    Check(device, &desc, "instance data without a step rate", S_OK);
    BaseDesc(&desc, root, elements);
    elements[0].Format = DXGI_FORMAT_BC1_UNORM;
    Check(device, &desc, "compressed format", E_INVALIDARG);
    elements[0].Format = DXGI_FORMAT_R32G32_TYPELESS;
    Check(device, &desc, "typeless format", E_INVALIDARG);

    BaseDesc(&desc, root, elements);
    AddElement(&desc, elements, "EXTRA1", 0, DXGI_FORMAT_R32_FLOAT, 0, D3D12_APPEND_ALIGNED_ELEMENT, 0, 0);
    Check(device, &desc, "name ending in a digit", E_INVALIDARG);
    BaseDesc(&desc, root, elements);
    AddElement(&desc, elements, "POSITION", 0, DXGI_FORMAT_R32_FLOAT, 1, 0, 0, 0);
    Check(device, &desc, "duplicate element", E_INVALIDARG);
    BaseDesc(&desc, root, elements);
    AddElement(&desc, elements, "EXTRA", 0, DXGI_FORMAT_R32_FLOAT, 1, 0, 0, 0);
    Check(device, &desc, "unread element", S_OK);

    BaseDesc(&desc, root, elements);
    AddElement(&desc, elements, "EXTRA", 0, DXGI_FORMAT_R32_FLOAT, 1, 0, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1);
    AddElement(&desc, elements, "EXTRA", 1, DXGI_FORMAT_R32_FLOAT, 1, 4, D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA, 1);
    Check(device, &desc, "instance slot", S_OK);
    elements[2].InstanceDataStepRate = 2;
    Check(device, &desc, "slot with two step rates", E_INVALIDARG);
    elements[2].InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
    elements[2].InstanceDataStepRate = 0;
    Check(device, &desc, "slot with two classifications", E_INVALIDARG);

    BaseDesc(&desc, root, elements);
    AddElement(&desc, elements, "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 2, 1, 0, 0);
    AddElement(&desc, elements, "INDEX", 0, DXGI_FORMAT_R16_UINT, 2, 3, 0, 0);
    Check(device, &desc, "slot start that suits both", S_OK);
    elements[2].AlignedByteOffset = 4;
    Check(device, &desc, "slot start that suits one", E_INVALIDARG);
    elements[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    Check(device, &desc, "appended element that suits one", E_INVALIDARG);

    BaseDesc(&desc, root, elements);
    elements[0].SemanticName = "EXTRA";
    Check(device, &desc, "unfed input", E_INVALIDARG);
    desc.InputLayout.NumElements = 0;
    Check(device, &desc, "no layout", E_INVALIDARG);

    TestCompute(device);
    plain->Release();
    root->Release();
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
