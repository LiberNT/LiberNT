/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which mip levels Direct3D 12 shaders reach
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "sampling_lod.h"

#define UPLOAD_SIZE (256u * 1024u)
#define ROW_PITCH 512u

C_ASSERT(2 * LOD_OPS * sizeof(LOD_VALUE) <= ROW_PITCH);

struct LOD_TEST
{
    struct d3d12_test_context Context;
    ID3D12RootSignature *Root;
    ID3D12PipelineState *Pipeline;
    ID3D12DescriptorHeap *Views, *Samplers, *Targets;
    ID3D12Resource *Textures[2], *Upload, *Target, *Readback;
};

static ID3D12Resource *CreateBuffer(LOD_TEST *Test, D3D12_HEAP_TYPE Type, UINT Size, D3D12_RESOURCE_STATES State)
{
    const D3D12_HEAP_PROPERTIES Heap = { Type };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, Size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR };
    ID3D12Resource *Buffer = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Buffer);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Buffer;
}

static ID3D12Resource *CreateTexture(LOD_TEST *Test, UINT Width, UINT Height, UINT Mips, DXGI_FORMAT Format, D3D12_RESOURCE_STATES State, D3D12_RESOURCE_FLAGS Flags)
{
    const D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, Width, Height, 1, (UINT16)Mips, Format, { 1, 0 }, D3D12_TEXTURE_LAYOUT_UNKNOWN, Flags };
    ID3D12Resource *Texture = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Texture);

    ok(hr == S_OK, "texture of format %u: %#lx\n", Format, hr);
    return Texture;
}

static ID3DBlob *Compile(const char *Source, const char *Profile)
{
    ID3DBlob *Code = NULL;
    const HRESULT hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Profile, 0, 0, &Code, NULL);

    ok(hr == S_OK, "%s: %#lx\n", Profile, hr);
    return Code;
}

static BOOL CreatePipeline(LOD_TEST *Test)
{
    const D3D12_DESCRIPTOR_RANGE Views = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3 }, Samplers = { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 2 };
    D3D12_ROOT_PARAMETER Parameters[3] = {};
    const D3D12_ROOT_SIGNATURE_DESC Desc = { ARRAYSIZE(Parameters), Parameters };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Pipeline = {};
    ID3DBlob *Blob = NULL, *Vertex, *Pixel;
    HRESULT hr;

    Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    Parameters[0].Constants = { 0, 0, sizeof(LOD_CONSTANTS) / sizeof(UINT) };
    Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    Parameters[1].DescriptorTable = { 1, &Views };
    Parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    Parameters[2].DescriptorTable = { 1, &Samplers };
    hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Context.device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Test->Root);
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    Blob->Release();
    Vertex = Compile(LodVertexShader, "vs_5_0");
    Pixel = Compile(LodPixelShader, "ps_5_0");
    if (Test->Root && Vertex && Pixel)
    {
        Pipeline.pRootSignature = Test->Root;
        Pipeline.VS = { Vertex->GetBufferPointer(), Vertex->GetBufferSize() };
        Pipeline.PS = { Pixel->GetBufferPointer(), Pixel->GetBufferSize() };
        Pipeline.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        Pipeline.SampleMask = ~0u;
        Pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        Pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        Pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        Pipeline.NumRenderTargets = 1;
        Pipeline.RTVFormats[0] = DXGI_FORMAT_R32G32B32A32_FLOAT;
        Pipeline.SampleDesc.Count = 1;
        hr = Test->Context.device->CreateGraphicsPipelineState(&Pipeline, __uuidof(ID3D12PipelineState), (void **)&Test->Pipeline);
        ok(hr == S_OK, "pipeline: %#lx\n", hr);
    }
    if (Vertex)
        Vertex->Release();
    if (Pixel)
        Pixel->Release();
    return Test->Pipeline != NULL;
}

static BOOL Submit(LOD_TEST *Test)
{
    HRESULT hr;

    if (!d3d12_test_execute(&Test->Context, Test->Context.list, D3D12_TEST_WAIT))
        return FALSE;
    hr = Test->Context.allocator->Reset();
    ok(hr == S_OK, "allocator: %#lx\n", hr);
    hr = Test->Context.list->Reset(Test->Context.allocator, NULL);
    ok(hr == S_OK, "list: %#lx\n", hr);
    return TRUE;
}

static BOOL Init(LOD_TEST *Test)
{
    const D3D12_DESCRIPTOR_HEAP_DESC Views = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 3, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    const D3D12_DESCRIPTOR_HEAP_DESC Samplers = { D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    const D3D12_DESCRIPTOR_HEAP_DESC Targets = { D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1 };
    UINT64 At = 0, Size;
    BYTE *Data;
    HRESULT hr;

    if (!d3d12_test_init(&Test->Context) || !CreatePipeline(Test))
        return FALSE;
    hr = Test->Context.device->CreateDescriptorHeap(&Views, __uuidof(ID3D12DescriptorHeap), (void **)&Test->Views);
    ok(hr == S_OK, "view heap: %#lx\n", hr);
    hr = Test->Context.device->CreateDescriptorHeap(&Samplers, __uuidof(ID3D12DescriptorHeap), (void **)&Test->Samplers);
    ok(hr == S_OK, "sampler heap: %#lx\n", hr);
    hr = Test->Context.device->CreateDescriptorHeap(&Targets, __uuidof(ID3D12DescriptorHeap), (void **)&Test->Targets);
    ok(hr == S_OK, "target heap: %#lx\n", hr);
    Test->Upload = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, UPLOAD_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ);
    Test->Readback = CreateBuffer(Test, D3D12_HEAP_TYPE_READBACK, ROW_PITCH * 2, D3D12_RESOURCE_STATE_COPY_DEST);
    Test->Target = CreateTexture(Test, 2 * LOD_OPS, 2, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
    if (!Test->Views || !Test->Samplers || !Test->Targets || !Test->Upload || !Test->Readback || !Test->Target)
        return FALSE;
    Test->Context.device->CreateRenderTargetView(Test->Target, NULL, Test->Targets->GetCPUDescriptorHandleForHeapStart());
    hr = Test->Upload->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "map the upload buffer: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    for (UINT Texture = 0; Texture < 2; Texture++)
    {
        const UINT Channels = Texture ? 1 : 4;
        D3D12_RESOURCE_DESC Desc;

        Test->Textures[Texture] = CreateTexture(Test, LOD_WIDTH, LOD_HEIGHT, LOD_MIPS, Texture ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_STATE_COPY_DEST,
                                                D3D12_RESOURCE_FLAG_NONE);
        if (!Test->Textures[Texture])
            return FALSE;
        Desc = Test->Textures[Texture]->GetDesc();
        for (UINT Mip = 0; Mip < LOD_MIPS; Mip++)
        {
            D3D12_TEXTURE_COPY_LOCATION To = { Test->Textures[Texture], D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, From = { Test->Upload, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };

            Test->Context.device->GetCopyableFootprints(&Desc, Mip, 1, At, &From.PlacedFootprint, NULL, NULL, &Size);
            ok(At + Size <= UPLOAD_SIZE, "upload buffer too small\n");
            if (At + Size > UPLOAD_SIZE)
                return FALSE;
            for (UINT Line = 0; Line < From.PlacedFootprint.Footprint.Height; Line++)
                for (UINT Index = 0; Index < From.PlacedFootprint.Footprint.Width * Channels; Index++)
                    ((float *)(Data + At + Line * From.PlacedFootprint.Footprint.RowPitch))[Index] = LodTexel(Mip, Index % Channels);
            To.SubresourceIndex = Mip;
            Test->Context.list->CopyTextureRegion(&To, 0, 0, 0, &From, NULL);
            At = (At + Size + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1) & ~(UINT64)(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1);
        }
        d3d12_test_transition(Test->Context.list, Test->Textures[Texture], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    }
    Test->Upload->Unmap(0, NULL);
    return Submit(Test);
}

static void Check(LOD_TEST *Test, const LOD_CASE *Case, UINT Number)
{
    const D3D12_CPU_DESCRIPTOR_HANDLE Target = Test->Targets->GetCPUDescriptorHandleForHeapStart();
    const D3D12_VIEWPORT Viewport = { 0, 0, 2 * LOD_OPS, 2, 0, 1 };
    const D3D12_RECT Scissor = { 0, 0, 2 * LOD_OPS, 2 };
    ID3D12DescriptorHeap *Heaps[2] = { Test->Views, Test->Samplers };
    ID3D12GraphicsCommandList *List = Test->Context.list;
    D3D12_CPU_DESCRIPTOR_HANDLE Handle = Test->Samplers->GetCPUDescriptorHandleForHeapStart();
    D3D12_TEXTURE_COPY_LOCATION To = { Test->Readback, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT }, From = { Test->Target, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX };
    D3D12_SAMPLER_DESC Desc = {};
    BYTE *Data;
    HRESULT hr;

    Desc.AddressU = Desc.AddressV = Desc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    Desc.MipLODBias = Case->SamplerBias;
    Desc.MinLOD = Case->MinLod;
    Desc.MaxLOD = Case->MaxLod;
    Desc.MaxAnisotropy = Case->Anisotropy;
    for (UINT Compare = 0; Compare < 2; Compare++)
    {
        Desc.Filter = (D3D12_FILTER)(Case->Filter | (Compare ? 0x80 : 0));
        Desc.ComparisonFunc = Compare ? D3D12_COMPARISON_FUNC_LESS_EQUAL : D3D12_COMPARISON_FUNC_NEVER;
        Test->Context.device->CreateSampler(&Desc, Handle);
        Handle.ptr += Test->Context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    }
    Handle = Test->Views->GetCPUDescriptorHandleForHeapStart();
    for (UINT Index = 0; Index < 3; Index++)
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC View = { Index ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_SRV_DIMENSION_TEXTURE2D, D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING };

        View.Texture2D = { Case->First, Case->Mips, 0, Case->ResourceMin };
        Test->Context.device->CreateShaderResourceView(Test->Textures[Index ? 1 : 0], &View, Handle);
        Handle.ptr += Test->Context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }
    List->SetDescriptorHeaps(2, Heaps);
    List->SetGraphicsRootSignature(Test->Root);
    List->SetPipelineState(Test->Pipeline);
    List->SetGraphicsRoot32BitConstants(0, sizeof(Case->Constants) / sizeof(UINT), &Case->Constants, 0);
    List->SetGraphicsRootDescriptorTable(1, Test->Views->GetGPUDescriptorHandleForHeapStart());
    List->SetGraphicsRootDescriptorTable(2, Test->Samplers->GetGPUDescriptorHandleForHeapStart());
    List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    List->OMSetRenderTargets(1, &Target, FALSE, NULL);
    List->RSSetViewports(1, &Viewport);
    List->RSSetScissorRects(1, &Scissor);
    List->DrawInstanced(3, 1, 0, 0);
    d3d12_test_transition(List, Test->Target, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    To.PlacedFootprint.Footprint = { DXGI_FORMAT_R32G32B32A32_FLOAT, 2 * LOD_OPS, 2, 1, ROW_PITCH };
    List->CopyTextureRegion(&To, 0, 0, 0, &From, NULL);
    d3d12_test_transition(List, Test->Target, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (!Submit(Test))
        return;
    hr = Test->Readback->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
    if (FAILED(hr))
        return;
    LodCheck(Case, Number, Data);
    Test->Readback->Unmap(0, NULL);
}

START_TEST(sampling_lod)
{
    LOD_TEST Test = {};
    LOD_CASE Case;

    if (Init(&Test))
    {
        LodQuirks = !is_reactos() && d3d12_test_is_software(Test.Context.device);
        for (UINT Number = 0; LodNext(Number, &Case); Number++)
            Check(&Test, &Case, Number);
        ok(Test.Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Context.device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < 2; Index++)
        if (Test.Textures[Index])
            Test.Textures[Index]->Release();
    if (Test.Target)
        Test.Target->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Upload)
        Test.Upload->Release();
    if (Test.Targets)
        Test.Targets->Release();
    if (Test.Samplers)
        Test.Samplers->Release();
    if (Test.Views)
        Test.Views->Release();
    if (Test.Pipeline)
        Test.Pipeline->Release();
    if (Test.Root)
        Test.Root->Release();
    d3d12_test_destroy(&Test.Context);
}
