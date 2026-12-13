/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which Direct3D 12 commands a predicate holds back
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

enum
{
    OP_CLEAR_TARGET,
    OP_CLEAR_TARGET_BOX,
    OP_CLEAR_DEPTH,
    OP_CLEAR_UINT,
    OP_CLEAR_FLOAT,
    OP_DRAW,
    OP_DRAW_INDEXED,
    OP_DRAW_INDIRECT,
    OP_DRAW_BUNDLE,
    OP_DISPATCH,
    OP_DISPATCH_INDIRECT,
    OP_COPY_BUFFER,
    OP_COPY_TEXTURE,
    OP_COPY,
    OP_RESOLVE,
    OP_RESOLVE_BOX,
    OP_RESOLVE_QUERY,
    OP_WRITE,
    OP_ATOMIC_COPY,
    OP_CHANGED,
    OP_COUNT,
};

static const char *const Names[] = {
    "clear target", "clear target box", "clear depth", "clear uint", "clear float", "draw", "draw indexed", "draw indirect", "draw bundle", "dispatch", "dispatch indirect", "copy buffer",
    "copy texture", "copy", "resolve", "resolve box", "resolve query", "write immediate", "atomic copy", "draw after a change of the value",
};

#define ZEROS_AT 0u
#define ONES_AT 256u
#define ARGUMENTS_AT 512u
#define PREDICATE_AT 528u
#define INDICES_AT 768u

static const struct
{
    UINT64 Value;
    D3D12_PREDICATION_OP Operation;
    BOOL Skipped;
} Cases[] = {
    { 0, D3D12_PREDICATION_OP_EQUAL_ZERO, TRUE },
    { 0, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO, FALSE },
    { 1, D3D12_PREDICATION_OP_EQUAL_ZERO, FALSE },
    { 1, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO, TRUE },
    { 1ull << 32, D3D12_PREDICATION_OP_EQUAL_ZERO, FALSE },
    { 1ull << 32, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO, TRUE },
};

struct PREDICATION
{
    struct d3d12_test_context Context;
    ID3D12RootSignature *Root;
    ID3D12PipelineState *Draw, *Dispatch;
    ID3D12CommandSignature *DrawSignature, *DispatchSignature;
    ID3D12Resource *Upload, *Output, *Predicate, *Target, *Depth, *Samples, *Resolved, *Readback;
    ID3D12DescriptorHeap *Views, *CpuViews, *DepthViews;
    ID3D12QueryHeap *Queries;
    ID3D12CommandAllocator *BundleAllocator;
    ID3D12GraphicsCommandList *Bundle;
    ID3D12GraphicsCommandList1 *List1;
    ID3D12GraphicsCommandList2 *List2;
    BOOL Software;
};

static ID3D12Resource *Buffer(PREDICATION *Test, D3D12_HEAP_TYPE Type, UINT Size, D3D12_RESOURCE_FLAGS Flags, D3D12_RESOURCE_STATES State)
{
    const D3D12_HEAP_PROPERTIES Heap = { Type };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, Size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, Flags };
    ID3D12Resource *Result = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Result);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Result;
}

static ID3D12Resource *Texture(PREDICATION *Test, DXGI_FORMAT Format, UINT Samples, D3D12_RESOURCE_FLAGS Flags, D3D12_RESOURCE_STATES State)
{
    const D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, 4, 4, 1, 1, Format, { Samples, 0 }, D3D12_TEXTURE_LAYOUT_UNKNOWN, Flags };
    ID3D12Resource *Result = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Result);

    ok(hr == S_OK, "texture %u: %#lx\n", Format, hr);
    return Result;
}

static ID3D12DescriptorHeap *Heap(PREDICATION *Test, D3D12_DESCRIPTOR_HEAP_TYPE Type, UINT Count, D3D12_DESCRIPTOR_HEAP_FLAGS Flags)
{
    const D3D12_DESCRIPTOR_HEAP_DESC Desc = { Type, Count, Flags };
    ID3D12DescriptorHeap *Result = NULL;
    const HRESULT hr = Test->Context.device->CreateDescriptorHeap(&Desc, __uuidof(ID3D12DescriptorHeap), (void **)&Result);

    ok(hr == S_OK, "descriptor heap %u: %#lx\n", Type, hr);
    return Result;
}

static ID3D12CommandSignature *Signature(PREDICATION *Test, D3D12_INDIRECT_ARGUMENT_TYPE Type)
{
    D3D12_INDIRECT_ARGUMENT_DESC Argument = { Type };
    const D3D12_COMMAND_SIGNATURE_DESC Desc = { 16, 1, &Argument };
    ID3D12CommandSignature *Result = NULL;
    const HRESULT hr = Test->Context.device->CreateCommandSignature(&Desc, NULL, __uuidof(ID3D12CommandSignature), (void **)&Result);

    ok(hr == S_OK, "command signature %u: %#lx\n", Type, hr);
    return Result;
}

static void CreateDispatch(PREDICATION *Test)
{
    static const char Source[] = "RWByteAddressBuffer u : register(u0); [numthreads(1, 1, 1)] void main() { u.Store(0, 9); }";
    D3D12_ROOT_PARAMETER Parameter = { D3D12_ROOT_PARAMETER_TYPE_UAV };
    const D3D12_ROOT_SIGNATURE_DESC Root = { 1, &Parameter };
    D3D12_COMPUTE_PIPELINE_STATE_DESC Desc = {};
    ID3DBlob *Blob = NULL, *Code = NULL;
    HRESULT hr;

    hr = D3D12SerializeRootSignature(&Root, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(hr == S_OK, "serialize: %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = Test->Context.device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Test->Root);
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    Blob->Release();
    hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr))
        return;
    Desc.pRootSignature = Test->Root;
    Desc.CS = { Code->GetBufferPointer(), Code->GetBufferSize() };
    hr = Test->Context.device->CreateComputePipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&Test->Dispatch);
    ok(hr == S_OK, "compute pipeline: %#lx\n", hr);
    Code->Release();
}

static BOOL Init(PREDICATION *Test)
{
    const D3D12_QUERY_HEAP_DESC Queries = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, 1 };
    ID3D12Device *Device = Test->Context.device;
    UINT *Data = NULL;
    HRESULT hr;

    Test->Software = d3d12_test_is_software(Device);
    CreateDispatch(Test);
    Test->Draw = d3d12_test_create_pipeline(&Test->Context, ps_green_code, ps_green_code_size, 1, NULL);
    Test->DrawSignature = Signature(Test, D3D12_INDIRECT_ARGUMENT_TYPE_DRAW);
    Test->DispatchSignature = Signature(Test, D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH);
    Test->Upload = Buffer(Test, D3D12_HEAP_TYPE_UPLOAD, 1024, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    Test->Output = Buffer(Test, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    Test->Predicate = Buffer(Test, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
    Test->Readback = Buffer(Test, D3D12_HEAP_TYPE_READBACK, OP_COUNT * 1024, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    Test->Target = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Test->Resolved = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, 1, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Test->Samples = Texture(Test, DXGI_FORMAT_R8G8B8A8_UNORM, 4, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Test->Depth = Texture(Test, DXGI_FORMAT_D32_FLOAT, 1, D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    Test->Views = Heap(Test, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE);
    Test->CpuViews = Heap(Test, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE);
    Test->DepthViews = Heap(Test, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE);
    hr = Device->CreateQueryHeap(&Queries, __uuidof(ID3D12QueryHeap), (void **)&Test->Queries);
    ok(hr == S_OK, "query heap: %#lx\n", hr);
    hr = Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_BUNDLE, __uuidof(ID3D12CommandAllocator), (void **)&Test->BundleAllocator);
    ok(hr == S_OK, "bundle allocator: %#lx\n", hr);
    if (FAILED(hr) || !Test->Draw || !Test->Dispatch || !Test->DrawSignature || !Test->DispatchSignature || !Test->Upload || !Test->Output || !Test->Predicate || !Test->Readback || !Test->Target ||
        !Test->Resolved || !Test->Samples || !Test->Depth || !Test->Views || !Test->CpuViews || !Test->DepthViews || !Test->Queries)
        return FALSE;
    hr = Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_BUNDLE, Test->BundleAllocator, Test->Draw, __uuidof(ID3D12GraphicsCommandList), (void **)&Test->Bundle);
    ok(hr == S_OK, "bundle: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    Test->Bundle->SetGraphicsRootSignature(Test->Context.root_signature);
    Test->Bundle->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    Test->Bundle->DrawInstanced(3, 1, 0, 0);
    hr = Test->Bundle->Close();
    ok(hr == S_OK, "bundle close: %#lx\n", hr);
    Test->Context.list->QueryInterface(__uuidof(ID3D12GraphicsCommandList1), (void **)&Test->List1);
    Test->Context.list->QueryInterface(__uuidof(ID3D12GraphicsCommandList2), (void **)&Test->List2);
    ok(Test->List1 && Test->List2, "no newer command lists\n");
    for (UINT Index = 0; Index < 2; Index++)
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC Desc = { DXGI_FORMAT_R32_FLOAT, D3D12_UAV_DIMENSION_BUFFER };

        Desc.Buffer.NumElements = 64;
        Device->CreateUnorderedAccessView(Test->Output, NULL, &Desc, (Index ? Test->CpuViews : Test->Views)->GetCPUDescriptorHandleForHeapStart());
    }
    Device->CreateDepthStencilView(Test->Depth, NULL, Test->DepthViews->GetCPUDescriptorHandleForHeapStart());
    Device->CreateRenderTargetView(Test->Target, NULL, d3d12_test_rtv(&Test->Context, 0));
    Device->CreateRenderTargetView(Test->Samples, NULL, d3d12_test_rtv(&Test->Context, 1));
    Device->CreateRenderTargetView(Test->Resolved, NULL, d3d12_test_rtv(&Test->Context, 2));
    hr = Test->Upload->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "upload: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    memset(Data, 0, 1024);
    for (UINT Index = 0; Index < 64; Index++)
        Data[ONES_AT / 4 + Index] = 0x3f800000;
    /* A draw of three vertices, or three groups. */
    Data[ARGUMENTS_AT / 4] = 3;
    Data[ARGUMENTS_AT / 4 + 1] = 1;
    Data[ARGUMENTS_AT / 4 + 2] = 1;
    for (UINT Index = 0; Index < ARRAYSIZE(Cases); Index++)
        memcpy(&Data[PREDICATE_AT / 4 + Index * 2], &Cases[Index].Value, sizeof(UINT64));
    for (UINT Index = 0; Index < 3; Index++)
        Data[INDICES_AT / 4 + Index] = Index;
    Test->Upload->Unmap(0, NULL);
    return Test->List1 && Test->List2;
}

static void Record(PREDICATION *Test, UINT Case, UINT Operation)
{
    static const float White[4] = { 1, 1, 1, 1 }, Black[4] = {};
    static const UINT Ones[4] = { 1, 1, 1, 1 };
    static const D3D12_RECT Corner = { 0, 0, 2, 2 };
    ID3D12GraphicsCommandList *List = Test->Context.list;
    const D3D12_CPU_DESCRIPTOR_HANDLE Target = d3d12_test_rtv(&Test->Context, 0), Samples = d3d12_test_rtv(&Test->Context, 1), Resolved = d3d12_test_rtv(&Test->Context, 2);
    const D3D12_INDEX_BUFFER_VIEW Indices = { Test->Upload->GetGPUVirtualAddress() + INDICES_AT, 12, DXGI_FORMAT_R32_UINT };
    ID3D12Resource *Result = Test->Output;
    D3D12_RESOURCE_STATES State = D3D12_RESOURCE_STATE_COPY_DEST, ResultState = State;
    D3D12_TEXTURE_COPY_LOCATION Source = {}, Destination = {};
    const D3D12_BOX Texel = { 0, 0, 0, 1, 1, 1 };

    d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    List->CopyBufferRegion(Test->Output, 0, Test->Upload, ZEROS_AT, 256);
    d3d12_test_transition(List, Test->Predicate, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    List->CopyBufferRegion(Test->Predicate, 0, Test->Upload, PREDICATE_AT + Case * sizeof(UINT64), sizeof(UINT64));
    d3d12_test_transition(List, Test->Predicate, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PREDICATION);
    List->ClearRenderTargetView(Target, Black, 0, NULL);
    List->ClearRenderTargetView(Samples, White, 0, NULL);
    List->ClearRenderTargetView(Resolved, Black, 0, NULL);
    List->ClearDepthStencilView(Test->DepthViews->GetCPUDescriptorHandleForHeapStart(), D3D12_CLEAR_FLAG_DEPTH, 0, 0, 0, NULL);
    List->EndQuery(Test->Queries, D3D12_QUERY_TYPE_TIMESTAMP, 0);
    d3d12_test_bind_target(&Test->Context, List, 1, &Target);
    List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    List->IASetIndexBuffer(&Indices);
    List->SetGraphicsRootSignature(Test->Context.root_signature);
    List->SetComputeRootSignature(Test->Root);
    List->SetComputeRootUnorderedAccessView(0, Test->Output->GetGPUVirtualAddress());
    List->SetDescriptorHeaps(1, &Test->Views);
    List->SetPipelineState(Operation == OP_DISPATCH || Operation == OP_DISPATCH_INDIRECT ? Test->Dispatch : Test->Draw);
    if (Operation == OP_CLEAR_UINT || Operation == OP_CLEAR_FLOAT || Operation == OP_DISPATCH || Operation == OP_DISPATCH_INDIRECT)
        State = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    if (State != D3D12_RESOURCE_STATE_COPY_DEST)
        d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COPY_DEST, State);
    ResultState = State;
    if (Operation == OP_COPY_TEXTURE || Operation == OP_RESOLVE || Operation == OP_RESOLVE_BOX)
    {
        Result = Test->Resolved;
        ResultState = Operation == OP_COPY_TEXTURE ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_RESOLVE_DEST;
        d3d12_test_transition(List, Result, D3D12_RESOURCE_STATE_RENDER_TARGET, ResultState);
        d3d12_test_transition(List, Test->Samples, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
    }

    List->SetPredication(Test->Predicate, 0, Cases[Case].Operation);
    switch (Operation)
    {
        case OP_CLEAR_TARGET: List->ClearRenderTargetView(Target, White, 0, NULL); break;
        case OP_CLEAR_TARGET_BOX: List->ClearRenderTargetView(Target, White, 1, &Corner); break;
        case OP_CLEAR_DEPTH: List->ClearDepthStencilView(Test->DepthViews->GetCPUDescriptorHandleForHeapStart(), D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, NULL); break;
        case OP_CLEAR_UINT:
            List->ClearUnorderedAccessViewUint(Test->Views->GetGPUDescriptorHandleForHeapStart(), Test->CpuViews->GetCPUDescriptorHandleForHeapStart(), Test->Output, Ones, 0, NULL);
            break;
        case OP_CLEAR_FLOAT:
            List->ClearUnorderedAccessViewFloat(Test->Views->GetGPUDescriptorHandleForHeapStart(), Test->CpuViews->GetCPUDescriptorHandleForHeapStart(), Test->Output, White, 0, NULL);
            break;
        case OP_CHANGED:
        {
            const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER Parameters[] = { { Test->Predicate->GetGPUVirtualAddress(), !Cases[Case].Value }, { Test->Predicate->GetGPUVirtualAddress() + 4, 0 } };

            d3d12_test_transition(List, Test->Predicate, D3D12_RESOURCE_STATE_PREDICATION, D3D12_RESOURCE_STATE_COPY_DEST);
            Test->List2->WriteBufferImmediate(2, Parameters, NULL);
            d3d12_test_transition(List, Test->Predicate, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PREDICATION);
            List->DrawInstanced(3, 1, 0, 0);
            break;
        }
        case OP_DRAW: List->DrawInstanced(3, 1, 0, 0); break;
        case OP_DRAW_INDEXED: List->DrawIndexedInstanced(3, 1, 0, 0, 0); break;
        case OP_DRAW_INDIRECT: List->ExecuteIndirect(Test->DrawSignature, 1, Test->Upload, ARGUMENTS_AT, NULL, 0); break;
        case OP_DRAW_BUNDLE: List->ExecuteBundle(Test->Bundle); break;
        case OP_DISPATCH: List->Dispatch(1, 1, 1); break;
        case OP_DISPATCH_INDIRECT: List->ExecuteIndirect(Test->DispatchSignature, 1, Test->Upload, ARGUMENTS_AT, NULL, 0); break;
        case OP_COPY_BUFFER: List->CopyBufferRegion(Test->Output, 0, Test->Upload, ONES_AT, 16); break;
        case OP_COPY_TEXTURE:
            Source.pResource = Test->Upload;
            Source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            Source.PlacedFootprint.Footprint = { DXGI_FORMAT_R8G8B8A8_UNORM, 4, 1, 1, 256 };
            /* A footprint starts at a multiple of 512 bytes; the draw arguments are there. */
            Source.PlacedFootprint.Offset = ARGUMENTS_AT;
            Destination.pResource = Test->Resolved;
            List->CopyTextureRegion(&Destination, 0, 0, 0, &Source, NULL);
            break;
        case OP_COPY: List->CopyBufferRegion(Test->Output, 0, Test->Upload, ONES_AT, 256); break;
        case OP_RESOLVE: List->ResolveSubresource(Test->Resolved, 0, Test->Samples, 0, DXGI_FORMAT_R8G8B8A8_UNORM); break;
        case OP_RESOLVE_BOX: Test->List1->ResolveSubresourceRegion(Test->Resolved, 0, 0, 0, Test->Samples, 0, NULL, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOLVE_MODE_AVERAGE); break;
        case OP_RESOLVE_QUERY: List->ResolveQueryData(Test->Queries, D3D12_QUERY_TYPE_TIMESTAMP, 0, 1, Test->Output, 0); break;
        case OP_WRITE:
        {
            const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER Parameter = { Test->Output->GetGPUVirtualAddress(), 5 };

            Test->List2->WriteBufferImmediate(1, &Parameter, NULL);
            break;
        }
        case OP_ATOMIC_COPY: Test->List1->AtomicCopyBufferUINT(Test->Output, 0, Test->Upload, ONES_AT, 0, NULL, NULL); break;
    }
    List->SetPredication(NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);

    if (Operation <= OP_CLEAR_TARGET_BOX || (Operation >= OP_DRAW && Operation <= OP_DRAW_BUNDLE) || Operation == OP_CHANGED)
    {
        Result = Test->Target;
        ResultState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
    else if (Operation == OP_CLEAR_DEPTH)
    {
        Result = Test->Depth;
        ResultState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    }
    d3d12_test_transition(List, Result, ResultState, D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (Result == Test->Output)
    {
        List->CopyBufferRegion(Test->Readback, Operation * 1024, Result, 0, 16);
    }
    else
    {
        Source = {};
        Source.pResource = Result;
        Destination = {};
        Destination.pResource = Test->Readback;
        Destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        Destination.PlacedFootprint.Offset = Operation * 1024;
        Destination.PlacedFootprint.Footprint = { Result == Test->Depth ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM, 4, 4, 1, 256 };
        List->CopyTextureRegion(&Destination, 0, 0, 0, &Source, Result == Test->Depth ? NULL : &Texel);
    }
    if (Result == Test->Output)
    {
        d3d12_test_transition(List, Result, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    }
    else
    {
        d3d12_test_transition(List, Result, D3D12_RESOURCE_STATE_COPY_SOURCE, Result == Test->Depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET);
        d3d12_test_transition(List, Test->Output, State, D3D12_RESOURCE_STATE_COMMON);
    }
    if (Operation == OP_COPY_TEXTURE || Operation == OP_RESOLVE || Operation == OP_RESOLVE_BOX)
        d3d12_test_transition(List, Test->Samples, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    d3d12_test_transition(List, Test->Predicate, D3D12_RESOURCE_STATE_PREDICATION, D3D12_RESOURCE_STATE_COMMON);
}

static void Check(PREDICATION *Test, UINT Case)
{
    const BYTE *Data = NULL;
    HRESULT hr;

    if (Case)
    {
        Test->Context.allocator->Reset();
        Test->Context.list->Reset(Test->Context.allocator, NULL);
    }
    for (UINT Operation = 0; Operation < OP_COUNT; Operation++)
        Record(Test, Case, Operation);
    if (!d3d12_test_execute(&Test->Context, Test->Context.list, D3D12_TEST_WAIT))
    {
        ok(FALSE, "case %u did not finish\n", Case);
        return;
    }
    hr = Test->Readback->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (UINT Operation = 0; Operation < OP_COUNT; Operation++)
    {
        UINT64 Value;

        memcpy(&Value, Data + Operation * 1024, sizeof(Value));
        /* Other hardware may finish a query or an immediate write all the same. */
        if ((Operation == OP_RESOLVE_QUERY || Operation == OP_WRITE) && !Test->Software)
            continue;
        ok((Value == 0) == Cases[Case].Skipped, "value %I64x, operation %u, %s: %s\n", Cases[Case].Value, Cases[Case].Operation, Names[Operation], Value ? "not held back" : "held back");
    }
    Test->Readback->Unmap(0, NULL);
}

START_TEST(predication)
{
    PREDICATION Test = {};

    if (!d3d12_test_init(&Test.Context))
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    if (Init(&Test))
    {
        for (UINT Case = 0; Case < ARRAYSIZE(Cases); Case++)
            Check(&Test, Case);
        ok(Test.Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Context.device->GetDeviceRemovedReason());
    }
    IUnknown *const Objects[] = { Test.List1, Test.List2, Test.Bundle, Test.BundleAllocator, Test.Queries, Test.Views, Test.CpuViews, Test.DepthViews, Test.Upload, Test.Output, Test.Predicate,
                                  Test.Target, Test.Depth, Test.Samples, Test.Resolved, Test.Readback, Test.DrawSignature, Test.DispatchSignature, Test.Draw, Test.Dispatch, Test.Root };

    for (UINT Index = 0; Index < ARRAYSIZE(Objects); Index++)
        if (Objects[Index])
            Objects[Index]->Release();
    d3d12_test_destroy(&Test.Context);
}
