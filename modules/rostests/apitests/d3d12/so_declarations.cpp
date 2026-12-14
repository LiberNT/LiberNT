/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which stream output declarations Direct3D 12 takes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <stdio.h>
#define SO_ENTRY D3D12_SO_DECLARATION_ENTRY
#include "so_streams.h"
#include "so_declarations.h"

START_TEST(so_declarations)
{
    const D3D12_ROOT_SIGNATURE_DESC RootDesc = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT };
    ID3D12RootSignature *Root = NULL;
    ID3D12Device *Device;
    ID3DBlob *Blob = NULL;
    HRESULT Hr;

    Device = d3d12_test_create_device();
    if (!Device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    Hr = D3D12SerializeRootSignature(&RootDesc, D3D_ROOT_SIGNATURE_VERSION_1_0, &Blob, NULL);
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    Hr = Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Root);
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    Blob->Release();
    for (UINT Index = 0; Root && Index < ARRAYSIZE(Declarations); Index++)
    {
        D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
        ID3D12PipelineState *State = NULL;

        Desc.pRootSignature = Root;
        Desc.VS = { StreamVertex, sizeof(StreamVertex) };
        if (Declarations[Index].Vertex)
            Desc.VS = { StreamPlainVertex, sizeof(StreamPlainVertex) };
        else
            Desc.GS = { StreamGeometryA, sizeof(StreamGeometryA) };
        Desc.StreamOutput = { Declarations[Index].Entries, Declarations[Index].Count, Declarations[Index].Strides, Declarations[Index].StrideCount,
                              Declarations[Index].Rasterized };
        Desc.SampleMask = ~0u;
        Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
        Desc.SampleDesc.Count = 1;
        Hr = Device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&State);
        ok(Hr == Declarations[Index].Result12, "%s: %#lx\n", Declarations[Index].Name, Hr);
        if (State)
            State->Release();
    }
    if (Root)
        Root->Release();
    Device->Release();
}
