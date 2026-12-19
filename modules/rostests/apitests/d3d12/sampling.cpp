/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the texels that Direct3D 12 samplers return
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "sampling.h"

#define OUTPUT_SIZE (SAMPLING_QUERIES * OP_COUNT * sizeof(SAMPLING_VALUE))
#define QUERIES_SIZE (SAMPLING_QUERIES * sizeof(SAMPLING_QUERY))
#define UPLOAD_SIZE (1024u * 1024u)
#define SETS 4u

struct SAMPLING_TEST
{
    struct d3d12_test_context Context;
    ID3D12RootSignature *Root;
    ID3D12PipelineState *Pipeline;
    ID3D12DescriptorHeap *Views, *Samplers;
    ID3D12Resource *Textures[SETS][TEXTURE_COUNT], *Queries, *Upload, *Output, *Readback;
    UINT UploadAt;
};

static ID3D12Resource *CreateBuffer(SAMPLING_TEST *Test, D3D12_HEAP_TYPE Type, UINT Size, D3D12_RESOURCE_STATES State, D3D12_RESOURCE_FLAGS Flags)
{
    const D3D12_HEAP_PROPERTIES Heap = { Type };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, Size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, Flags };
    ID3D12Resource *Buffer = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Buffer);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Buffer;
}

static BOOL CreateTexture(SAMPLING_TEST *Test, UINT Set, UINT Texture, BYTE *Upload)
{
    static float Data[8 * 8 * 4 * 4];
    const D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    const SAMPLING_SHAPE Shape = SamplingShape(Texture, Set & 1);
    const BOOL Bytes = Set / 2 && Texture != TEXTURE_COMPARE;
    const UINT Views = Test->Context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE Handle = Test->Views->GetCPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC View = {};
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Resource = NULL;
    HRESULT hr;

    Desc.Dimension = (D3D12_RESOURCE_DIMENSION)(D3D12_RESOURCE_DIMENSION_TEXTURE1D + Shape.Dimensions - 1);
    Desc.Width = Shape.Width;
    Desc.Height = Shape.Height;
    Desc.DepthOrArraySize = (UINT16)(Shape.Dimensions == 3 ? Shape.Depth : Shape.Slices);
    Desc.MipLevels = (UINT16)Shape.Mips;
    Desc.Format = Bytes ? DXGI_FORMAT_R8G8B8A8_UNORM : Shape.Channels == 4 ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32_FLOAT;
    Desc.SampleDesc.Count = 1;
    hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_COPY_DEST, NULL, __uuidof(ID3D12Resource), (void **)&Resource);
    ok(hr == S_OK, "set %u, texture %u: %#lx\n", Set, Texture, hr);
    if (FAILED(hr))
        return FALSE;
    Test->Textures[Set][Texture] = Resource;
    for (UINT Slice = 0; Slice < Shape.Slices; Slice++)
    {
        for (UINT Mip = 0; Mip < Shape.Mips; Mip++)
        {
            const UINT Row = SamplingMip(Shape.Width, Mip) * Shape.Channels * (Bytes ? 1 : (UINT)sizeof(float));
            const UINT Subresource = Slice * Shape.Mips + Mip;
            D3D12_TEXTURE_COPY_LOCATION To = { Resource, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, From = { Test->Upload, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
            UINT64 Size;

            Test->Context.device->GetCopyableFootprints(&Desc, Subresource, 1, Test->UploadAt, &From.PlacedFootprint, NULL, NULL, &Size);
            ok(Test->UploadAt + Size <= UPLOAD_SIZE, "set %u, texture %u: upload buffer too small\n", Set, Texture);
            if (Test->UploadAt + Size > UPLOAD_SIZE)
                return FALSE;
            SamplingFill(&Shape, Slice, Mip, Bytes, Data);
            for (UINT Line = 0; Line < SamplingMip(Shape.Height, Mip) * SamplingMip(Shape.Depth, Mip); Line++)
                memcpy(Upload + Test->UploadAt + Line * From.PlacedFootprint.Footprint.RowPitch, (const BYTE *)Data + Line * Row, Row);
            To.SubresourceIndex = Subresource;
            Test->Context.list->CopyTextureRegion(&To, 0, 0, 0, &From, NULL);
            Test->UploadAt = (Test->UploadAt + (UINT)Size + D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1) & ~(D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT - 1);
        }
    }
    d3d12_test_transition(Test->Context.list, Resource, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    View.Format = Desc.Format;
    View.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    View.ViewDimension = Shape.Dimensions == 3 ? D3D12_SRV_DIMENSION_TEXTURE3D
                       : Shape.Dimensions == 2 ? Texture == TEXTURE_2D_ARRAY ? D3D12_SRV_DIMENSION_TEXTURE2DARRAY : D3D12_SRV_DIMENSION_TEXTURE2D
                       : Texture == TEXTURE_1D_ARRAY ? D3D12_SRV_DIMENSION_TEXTURE1DARRAY : D3D12_SRV_DIMENSION_TEXTURE1D;
    if (Texture == TEXTURE_2D_ARRAY)
        View.Texture2DArray = { 0, Shape.Mips, 0, Shape.Slices };
    else if (Texture == TEXTURE_1D_ARRAY)
        View.Texture1DArray = { 0, Shape.Mips, 0, Shape.Slices };
    else
        View.Texture2D.MipLevels = Shape.Mips;
    Handle.ptr += (Set * TEXTURE_COUNT + Texture) * Views;
    Test->Context.device->CreateShaderResourceView(Resource, &View, Handle);
    return TRUE;
}

static BOOL CreatePipeline(SAMPLING_TEST *Test)
{
    const D3D12_DESCRIPTOR_RANGE Textures = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, TEXTURE_COUNT, 1 }, Samplers = { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 2 };
    D3D12_ROOT_PARAMETER Parameters[4] = {};
    const D3D12_ROOT_SIGNATURE_DESC Desc = { ARRAYSIZE(Parameters), Parameters };
    D3D12_COMPUTE_PIPELINE_STATE_DESC Pipeline = {};
    ID3DBlob *Blob = NULL, *Code = NULL;
    HRESULT hr;

    Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    Parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    Parameters[2].DescriptorTable = { 1, &Textures };
    Parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    Parameters[3].DescriptorTable = { 1, &Samplers };
    hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Context.device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Test->Root);
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    Blob->Release();
    hr = D3DCompile(SamplingShader, sizeof(SamplingShader) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr) || !Test->Root)
        return FALSE;
    Pipeline.pRootSignature = Test->Root;
    Pipeline.CS = { Code->GetBufferPointer(), Code->GetBufferSize() };
    hr = Test->Context.device->CreateComputePipelineState(&Pipeline, __uuidof(ID3D12PipelineState), (void **)&Test->Pipeline);
    ok(hr == S_OK, "pipeline: %#lx\n", hr);
    Code->Release();
    return Test->Pipeline != NULL;
}

static BOOL Submit(SAMPLING_TEST *Test)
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

static BOOL Init(SAMPLING_TEST *Test, const SAMPLING_QUERY *Queries)
{
    const D3D12_DESCRIPTOR_HEAP_DESC Views = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, SETS * TEXTURE_COUNT, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    const D3D12_DESCRIPTOR_HEAP_DESC Samplers = { D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 2, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    BYTE *Data;
    HRESULT hr;

    if (!d3d12_test_init(&Test->Context) || !CreatePipeline(Test))
        return FALSE;
    hr = Test->Context.device->CreateDescriptorHeap(&Views, __uuidof(ID3D12DescriptorHeap), (void **)&Test->Views);
    ok(hr == S_OK, "view heap: %#lx\n", hr);
    hr = Test->Context.device->CreateDescriptorHeap(&Samplers, __uuidof(ID3D12DescriptorHeap), (void **)&Test->Samplers);
    ok(hr == S_OK, "sampler heap: %#lx\n", hr);
    Test->Queries = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, QUERIES_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    Test->Upload = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, UPLOAD_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    Test->Output = CreateBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, OUTPUT_SIZE, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    Test->Readback = CreateBuffer(Test, D3D12_HEAP_TYPE_READBACK, OUTPUT_SIZE, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    if (!Test->Views || !Test->Samplers || !Test->Queries || !Test->Upload || !Test->Output || !Test->Readback)
        return FALSE;
    hr = Test->Queries->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "map the queries: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    memcpy(Data, Queries, QUERIES_SIZE);
    Test->Queries->Unmap(0, NULL);
    hr = Test->Upload->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "map the upload buffer: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    for (UINT Index = 0; Index < SETS * TEXTURE_COUNT; Index++)
        if (!CreateTexture(Test, Index / TEXTURE_COUNT, Index % TEXTURE_COUNT, Data))
            return FALSE;
    Test->Upload->Unmap(0, NULL);
    return Submit(Test);
}

static void Check(SAMPLING_TEST *Test, const SAMPLING_STATE *State, UINT Number, BOOL Odd, BOOL Bytes, const SAMPLING_QUERY *Queries)
{
    ID3D12DescriptorHeap *Heaps[2] = { Test->Views, Test->Samplers };
    ID3D12GraphicsCommandList *List = Test->Context.list;
    D3D12_CPU_DESCRIPTOR_HANDLE Sampler = Test->Samplers->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE Textures = Test->Views->GetGPUDescriptorHandleForHeapStart();
    D3D12_SAMPLER_DESC Desc = {};
    SAMPLING_VALUE *Values;
    HRESULT hr;

    Desc.AddressU = (D3D12_TEXTURE_ADDRESS_MODE)State->Address[0];
    Desc.AddressV = (D3D12_TEXTURE_ADDRESS_MODE)State->Address[1];
    Desc.AddressW = (D3D12_TEXTURE_ADDRESS_MODE)State->Address[2];
    Desc.MipLODBias = State->Bias;
    Desc.MinLOD = State->MinLod;
    Desc.MaxLOD = State->MaxLod;
    Desc.MaxAnisotropy = 1;
    memcpy(Desc.BorderColor, State->Border, sizeof(Desc.BorderColor));
    for (UINT Compare = 0; Compare < 2; Compare++)
    {
        Desc.Filter = (D3D12_FILTER)(SamplingFilter(State) | (Compare ? 0x80 : 0));
        Desc.ComparisonFunc = Compare ? (D3D12_COMPARISON_FUNC)State->Function : D3D12_COMPARISON_FUNC_NEVER;
        Test->Context.device->CreateSampler(&Desc, Sampler);
        Sampler.ptr += Test->Context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    }
    Textures.ptr += (Bytes * 2 + Odd) * TEXTURE_COUNT * Test->Context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    List->SetDescriptorHeaps(2, Heaps);
    List->SetComputeRootSignature(Test->Root);
    List->SetPipelineState(Test->Pipeline);
    List->SetComputeRootShaderResourceView(0, Test->Queries->GetGPUVirtualAddress());
    List->SetComputeRootUnorderedAccessView(1, Test->Output->GetGPUVirtualAddress());
    List->SetComputeRootDescriptorTable(2, Textures);
    List->SetComputeRootDescriptorTable(3, Test->Samplers->GetGPUDescriptorHandleForHeapStart());
    List->Dispatch(SAMPLING_QUERIES, 1, 1);
    d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    List->CopyBufferRegion(Test->Readback, 0, Test->Output, 0, OUTPUT_SIZE);
    if (!Submit(Test))
        return;
    hr = Test->Readback->Map(0, NULL, (void **)&Values);
    ok(hr == S_OK, "state %u: map %#lx\n", Number, hr);
    if (FAILED(hr))
        return;
    SamplingCheck(State, Number, Odd, Bytes, Queries, Values);
    Test->Readback->Unmap(0, NULL);
}

START_TEST(sampling)
{
    SAMPLING_QUERY Queries[SAMPLING_QUERIES];
    SAMPLING_TEST Test = {};
    SAMPLING_STATE State;
    BOOL Odd;

    SamplingQueries(Queries);
    if (Init(&Test, Queries))
    {
        SamplingQuirks = !is_reactos() && d3d12_test_is_software(Test.Context.device);
        for (UINT Number = 0; SamplingNext(Number, &State, &Odd); Number += 3)
        {
            Check(&Test, &State, Number, Odd, FALSE, Queries);
            for (UINT Channel = 0; Channel < 4; Channel++)
                State.Border[Channel] = min(max(State.Border[Channel] / 255, 0.0f), 1.0f);
            Check(&Test, &State, Number, Odd, TRUE, Queries);
        }
        ok(Test.Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Context.device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < SETS * TEXTURE_COUNT; Index++)
        if (Test.Textures[Index / TEXTURE_COUNT][Index % TEXTURE_COUNT])
            Test.Textures[Index / TEXTURE_COUNT][Index % TEXTURE_COUNT]->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Upload)
        Test.Upload->Release();
    if (Test.Queries)
        Test.Queries->Release();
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
