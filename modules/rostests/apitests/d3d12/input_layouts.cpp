/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which vertex input layouts Direct3D 12 pipelines take
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <ctype.h>
#include <d3dcompiler.h>
#include "input_layouts.h"

C_ASSERT(sizeof(LAYOUT_ELEMENT) == sizeof(D3D12_INPUT_ELEMENT_DESC));

START_TEST(input_layouts)
{
    const D3D12_ROOT_SIGNATURE_DESC RootDesc = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT };
    ID3D12Device *Device = d3d12_test_create_device();
    ID3D12RootSignature *Root = NULL;
    ID3DBlob *Shaders[LAYOUT_SHADERS], *Blob = NULL;
    UINT State = 12, Pipelines = 0;
    BOOL Formats[LAYOUT_FORMATS];
    LAYOUT_CASE Case;
    HRESULT hr;

    if (!Device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    for (UINT Index = 0; Index < LAYOUT_SHADERS; Index++)
    {
        hr = D3DCompile(LayoutShaders[Index], strlen(LayoutShaders[Index]), NULL, NULL, NULL, "main", "vs_5_0", 0, 0, &Shaders[Index], NULL);
        ok(hr == S_OK, "shader %u: %#lx\n", Index, hr);
        if (FAILED(hr))
            return;
    }
    hr = D3D12SerializeRootSignature(&RootDesc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    if (SUCCEEDED(hr))
        hr = Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Root);
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (UINT Format = 0; Format < LAYOUT_FORMATS; Format++)
    {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT Support = { (DXGI_FORMAT)Format };

        Device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &Support, sizeof(Support));
        Formats[Format] = !!(Support.Support1 & D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER);
        ok(Formats[Format] == !!LayoutBytes(Format) || LayoutOptional(Format), "format %u: support %#x\n", Format, Support.Support1);
    }
    for (UINT Number = 0; LayoutNext(Number, &State, &Case); Number++)
    {
        const BOOL Allowed = LayoutAllowed(&Case, TRUE, Formats);
        D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
        ID3D12PipelineState *Pipeline = NULL;

        Desc.pRootSignature = Root;
        Desc.VS = { Shaders[Case.Shader]->GetBufferPointer(), Shaders[Case.Shader]->GetBufferSize() };
        Desc.InputLayout = { (const D3D12_INPUT_ELEMENT_DESC *)Case.Elements, Case.Count };
        Desc.SampleMask = ~0u;
        Desc.SampleDesc.Count = 1;
        Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        hr = Device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&Pipeline);
        LayoutCheck(&Case, Number, hr, Allowed ? S_OK : E_INVALIDARG, "pipeline");
        if (Pipeline)
            Pipeline->Release();
        Pipelines += Allowed;
    }
    ok(Pipelines > 400, "%u pipelines\n", Pipelines);
    ok(Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Device->GetDeviceRemovedReason());
    for (UINT Index = 0; Index < LAYOUT_SHADERS; Index++)
        Shaders[Index]->Release();
    Blob->Release();
    Root->Release();
    Device->Release();
}
