/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which vertices the indexed draws of Direct3D 12 reach
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>
#include "index_fetch.h"

#define OUTPUT_SIZE (INDEX_MAX * sizeof(INDEX_VALUE))

struct INDEX_TEST
{
    struct d3d12_test_context Context;
    ID3D12RootSignature *Root;
    ID3D12Resource *Vertices, *Indices, *Output, *Filled, *Zero, *Readback;
    ID3DBlob *Code;
};

static ID3D12Resource *CreateBuffer(INDEX_TEST *Test, D3D12_HEAP_TYPE Type, UINT Size, D3D12_RESOURCE_STATES State)
{
    const D3D12_HEAP_PROPERTIES Heap = { Type };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, Size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR };
    ID3D12Resource *Buffer = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Buffer);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Buffer;
}

static void Check(INDEX_TEST *Test, const INDEX_CASE *Case, UINT Number)
{
    static const D3D12_INPUT_ELEMENT_DESC Element = { "A", 0, DXGI_FORMAT_R32_UINT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
    static const D3D12_SO_DECLARATION_ENTRY Entry = { 0, "V", 0, 0, 4, 0 };
    static const UINT Stride = sizeof(INDEX_VALUE);
    const D3D12_VERTEX_BUFFER_VIEW Vertices = { Test->Vertices->GetGPUVirtualAddress(), INDEX_VERTICES * sizeof(UINT), sizeof(UINT) };
    const D3D12_INDEX_BUFFER_VIEW Indices = { Test->Indices->GetGPUVirtualAddress() + Case->ViewOffset, Case->ViewSize,
                                              Case->Bytes == 4 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT };
    const D3D12_STREAM_OUTPUT_BUFFER_VIEW Output = { Test->Output->GetGPUVirtualAddress(), OUTPUT_SIZE, Test->Filled->GetGPUVirtualAddress() };
    ID3D12GraphicsCommandList *List = Test->Context.list;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    ID3D12PipelineState *Pipeline = NULL;
    BYTE *Data;
    INDEX_VALUE *Values;
    HRESULT hr;

    hr = Test->Indices->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
    if (FAILED(hr))
        return;
    IndexFill(Data, Case->Bytes, Case->Cuts);
    Desc.pRootSignature = Test->Root;
    Desc.VS = { Test->Code->GetBufferPointer(), Test->Code->GetBufferSize() };
    Desc.StreamOutput = { &Entry, 1, &Stride, 1, D3D12_SO_NO_RASTERIZED_STREAM };
    Desc.InputLayout = { &Element, 1 };
    Desc.IBStripCutValue = !Case->Cuts ? D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED
                         : Case->Bytes == 4 ? D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFFFFFF : D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_0xFFFF;
    Desc.SampleMask = ~0u;
    Desc.SampleDesc.Count = 1;
    Desc.PrimitiveTopologyType = Case->Topology == D3D_PRIMITIVE_TOPOLOGY_POINTLIST ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT
                               : Case->Topology == D3D_PRIMITIVE_TOPOLOGY_LINELIST || Case->Topology == D3D_PRIMITIVE_TOPOLOGY_LINESTRIP ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE
                               : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    hr = Test->Context.device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&Pipeline);
    ok(hr == S_OK, "case %u: pipeline %#lx\n", Number, hr);
    if (SUCCEEDED(hr))
    {
        d3d12_test_transition(List, Test->Filled, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_DEST);
        d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_DEST);
        List->CopyBufferRegion(Test->Filled, 0, Test->Zero, 0, sizeof(UINT64));
        List->CopyBufferRegion(Test->Output, 0, Test->Zero, 0, OUTPUT_SIZE);
        d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
        d3d12_test_transition(List, Test->Filled, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
        List->SetGraphicsRootSignature(Test->Root);
        List->SetPipelineState(Pipeline);
        List->IASetPrimitiveTopology((D3D12_PRIMITIVE_TOPOLOGY)Case->Topology);
        List->IASetVertexBuffers(0, 1, &Vertices);
        List->IASetIndexBuffer(Case->Unbound ? NULL : &Indices);
        List->SOSetTargets(0, 1, &Output);
        List->DrawIndexedInstanced(Case->Count, Case->Instances, Case->First, Case->Base, Case->Instances == 1 ? 0 : 5);
        d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_STREAM_OUT, D3D12_RESOURCE_STATE_COPY_SOURCE);
        List->CopyBufferRegion(Test->Readback, 0, Test->Output, 0, OUTPUT_SIZE);
        d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_STREAM_OUT);
        if (d3d12_test_execute(&Test->Context, List, D3D12_TEST_WAIT))
        {
            hr = Test->Readback->Map(0, NULL, (void **)&Values);
            ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
            if (SUCCEEDED(hr))
            {
                IndexCheck(Case, Number, Data, Values);
                Test->Readback->Unmap(0, NULL);
            }
            hr = Test->Context.allocator->Reset();
            ok(hr == S_OK, "case %u: allocator %#lx\n", Number, hr);
            hr = List->Reset(Test->Context.allocator, NULL);
            ok(hr == S_OK, "case %u: list %#lx\n", Number, hr);
        }
        Pipeline->Release();
    }
    Test->Indices->Unmap(0, NULL);
}

static BOOL Init(INDEX_TEST *Test)
{
    const D3D12_ROOT_SIGNATURE_DESC Desc = { 0, NULL, 0, NULL,
                                             D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT };
    ID3DBlob *Blob = NULL;
    UINT *Mapped;
    HRESULT hr;

    if (!d3d12_test_init(&Test->Context))
        return FALSE;
    hr = D3DCompile(IndexShader, sizeof(IndexShader) - 1, NULL, NULL, NULL, "main", "vs_5_0", 0, 0, &Test->Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Context.device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Test->Root);
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    Blob->Release();
    Test->Vertices = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, INDEX_VERTICES * sizeof(UINT), D3D12_RESOURCE_STATE_GENERIC_READ);
    Test->Indices = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, INDEX_DATA_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ);
    Test->Zero = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, OUTPUT_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ);
    Test->Output = CreateBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, OUTPUT_SIZE, D3D12_RESOURCE_STATE_STREAM_OUT);
    Test->Filled = CreateBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_STATE_STREAM_OUT);
    Test->Readback = CreateBuffer(Test, D3D12_HEAP_TYPE_READBACK, OUTPUT_SIZE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!Test->Root || !Test->Vertices || !Test->Indices || !Test->Zero || !Test->Output || !Test->Filled || !Test->Readback)
        return FALSE;
    hr = Test->Vertices->Map(0, NULL, (void **)&Mapped);
    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    for (UINT Index = 0; Index < INDEX_VERTICES; Index++)
        Mapped[Index] = INDEX_FIRST_VALUE + Index;
    Test->Vertices->Unmap(0, NULL);
    return TRUE;
}

START_TEST(index_fetch)
{
    INDEX_TEST Test = {};
    INDEX_CASE Case;

    if (Init(&Test))
    {
        IndexHardware = IndexListCutsOpen = !d3d12_test_is_software(Test.Context.device);
        for (UINT Number = 0; IndexNext(Number, &Case); Number++)
            Check(&Test, &Case, Number);
        ok(Test.Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Context.device->GetDeviceRemovedReason());
    }
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Filled)
        Test.Filled->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Zero)
        Test.Zero->Release();
    if (Test.Indices)
        Test.Indices->Release();
    if (Test.Vertices)
        Test.Vertices->Release();
    if (Test.Code)
        Test.Code->Release();
    if (Test.Root)
        Test.Root->Release();
    d3d12_test_destroy(&Test.Context);
}
