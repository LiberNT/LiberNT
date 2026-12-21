/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the vertex data that Direct3D 12 hands to shaders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include "vertex_fetch.h"

#define OUTPUT_SIZE (FETCH_MAX * sizeof(FETCH_VALUE))

struct FETCH_TEST
{
    struct d3d12_test_context Context;
    ID3D12RootSignature *Root;
    ID3D12Resource *Vertices, *Output, *Filled, *Zero, *Readback;
    ID3DBlob *Code[2];
    BYTE *Data;
};

static ID3D12Resource *CreateBuffer(FETCH_TEST *Test, D3D12_HEAP_TYPE Type, UINT Size, D3D12_RESOURCE_STATES State)
{
    const D3D12_HEAP_PROPERTIES Heap = { Type };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, Size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR };
    ID3D12Resource *Buffer = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Buffer);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Buffer;
}

static void Check(FETCH_TEST *Test, const FETCH_CASE *Case, UINT Number)
{
    const D3D12_INPUT_ELEMENT_DESC Element = { "A", 0, (DXGI_FORMAT)Case->Format, 3, Case->Offset,
                                               Case->Rate == FETCH_PER_VERTEX ? D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA : D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA,
                                               Case->Rate == FETCH_PER_VERTEX ? 0 : Case->Rate };
    const D3D12_VERTEX_BUFFER_VIEW View = { Test->Vertices->GetGPUVirtualAddress() + Case->ViewOffset, Case->ViewSize, Case->Stride };
    const D3D12_STREAM_OUTPUT_BUFFER_VIEW Output = { Test->Output->GetGPUVirtualAddress(), OUTPUT_SIZE, Test->Filled->GetGPUVirtualAddress() };
    static const D3D12_SO_DECLARATION_ENTRY Entry = { 0, "V", 0, 0, 4, 0 };
    static const UINT Stride = sizeof(FETCH_VALUE);
    D3D12_FEATURE_DATA_FORMAT_SUPPORT Support = { (DXGI_FORMAT)Case->Format };
    const UINT Integer = FetchInteger(Case->Format);
    ID3D12GraphicsCommandList *List = Test->Context.list;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    ID3D12PipelineState *Pipeline = NULL;
    FETCH_VALUE *Values;
    HRESULT hr;

    Test->Context.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &Support, sizeof(Support));
    if (!(Support.Support1 & D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER) || FetchCrashes(Case->Format))
        return;
    Desc.pRootSignature = Test->Root;
    Desc.VS = { Test->Code[Integer]->GetBufferPointer(), Test->Code[Integer]->GetBufferSize() };
    Desc.StreamOutput = { &Entry, 1, &Stride, 1, D3D12_SO_NO_RASTERIZED_STREAM };
    Desc.InputLayout = { &Element, 1 };
    Desc.SampleMask = ~0u;
    Desc.SampleDesc.Count = 1;
    Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    hr = Test->Context.device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&Pipeline);
    ok(hr == S_OK, "case %u: pipeline %#lx\n", Number, hr);
    if (FAILED(hr))
        return;
    d3d12_test_transition(List, Test->Filled, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_DEST);
    List->CopyBufferRegion(Test->Filled, 0, Test->Zero, 0, sizeof(UINT64));
    d3d12_test_transition(List, Test->Filled, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
    List->SetGraphicsRootSignature(Test->Root);
    List->SetPipelineState(Pipeline);
    List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_POINTLIST);
    List->IASetVertexBuffers(3, 1, &View);
    List->SOSetTargets(0, 1, &Output);
    List->DrawInstanced(Case->Vertices, Case->Instances, Case->FirstVertex, Case->FirstInstance);
    d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE);
    List->CopyBufferRegion(Test->Readback, 0, Test->Output, 0, OUTPUT_SIZE);
    d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_STREAM_OUT);
    if (d3d12_test_execute(&Test->Context, List, D3D12_TEST_WAIT))
    {
        hr = Test->Readback->Map(0, NULL, (void **)&Values);
        ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
        if (SUCCEEDED(hr))
        {
            FetchCheck(Case, Number, Test->Data, Values);
            Test->Readback->Unmap(0, NULL);
        }
        hr = Test->Context.allocator->Reset();
        ok(hr == S_OK, "case %u: allocator %#lx\n", Number, hr);
        hr = List->Reset(Test->Context.allocator, NULL);
        ok(hr == S_OK, "case %u: list %#lx\n", Number, hr);
    }
    Pipeline->Release();
}

static BOOL Init(FETCH_TEST *Test)
{
    static const D3D_SHADER_MACRO Macros[] = { { "INTEGER", "1" }, {} };
    const D3D12_ROOT_SIGNATURE_DESC Desc = { 0, NULL, 0, NULL,
                                             D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT };
    ID3DBlob *Blob = NULL;
    void *Mapped;
    HRESULT hr;

    if (!d3d12_test_init(&Test->Context))
        return FALSE;
    for (UINT Index = 0; Index < 2; Index++)
    {
        hr = D3DCompile(FetchShader, sizeof(FetchShader) - 1, NULL, Index ? Macros : NULL, NULL, "main", "vs_5_0", 0, 0, &Test->Code[Index], NULL);
        ok(hr == S_OK, "shader: %#lx\n", hr);
        if (FAILED(hr))
            return FALSE;
    }
    hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Context.device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Test->Root);
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    Blob->Release();
    Test->Vertices = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, FETCH_DATA_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ);
    Test->Zero = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, 256, D3D12_RESOURCE_STATE_GENERIC_READ);
    Test->Output = CreateBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, OUTPUT_SIZE, D3D12_RESOURCE_STATE_STREAM_OUT);
    Test->Filled = CreateBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_STATE_STREAM_OUT);
    Test->Readback = CreateBuffer(Test, D3D12_HEAP_TYPE_READBACK, OUTPUT_SIZE, D3D12_RESOURCE_STATE_COPY_DEST);
    Test->Data = (BYTE *)malloc(FETCH_DATA_SIZE);
    if (!Test->Root || !Test->Vertices || !Test->Zero || !Test->Output || !Test->Filled || !Test->Readback || !Test->Data)
        return FALSE;
    FetchFill(Test->Data);
    hr = Test->Vertices->Map(0, NULL, &Mapped);
    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    memcpy(Mapped, Test->Data, FETCH_DATA_SIZE);
    Test->Vertices->Unmap(0, NULL);
    return TRUE;
}

START_TEST(vertex_fetch)
{
    FETCH_TEST Test = {};
    FETCH_CASE Case;

    if (Init(&Test))
    {
        if (d3d12_test_is_software(Test.Context.device))
        {
            for (UINT Number = 0; FetchNext(Number, &Case); Number++)
                Check(&Test, &Case, Number);
        }
        else
        {
            skip("fetches outside the buffer are undefined on hardware\n");
        }
        ok(Test.Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Context.device->GetDeviceRemovedReason());
    }
    free(Test.Data);
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Filled)
        Test.Filled->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Zero)
        Test.Zero->Release();
    if (Test.Vertices)
        Test.Vertices->Release();
    for (UINT Index = 0; Index < 2; Index++)
        if (Test.Code[Index])
            Test.Code[Index]->Release();
    if (Test.Root)
        Test.Root->Release();
    d3d12_test_destroy(&Test.Context);
}
