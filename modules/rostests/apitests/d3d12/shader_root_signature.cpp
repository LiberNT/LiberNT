/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Root signatures and pipelines made from a root signature in shader source
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define BUFFER_SIZE 256u

static const char ShaderSource[] =
    "cbuffer values : register(b0) { uint first, second; };\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "#define SIGNATURE \"RootConstants(num32BitConstants = 2, b0), \" \\\n"
    "                  \"UAV(u0)\"\n"
    "[RootSignature(SIGNATURE)] [numthreads(1, 1, 1)] void main()\n"
    "{\n"
    "    results.Store2(0, uint2(first, second));\n"
    "}\n";

static ID3D12Resource *CreateBuffer(ID3D12Device *Device, D3D12_HEAP_TYPE Type, D3D12_RESOURCE_FLAGS Flags,
                                    D3D12_RESOURCE_STATES State)
{
    const D3D12_HEAP_PROPERTIES Heap = { Type };
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Buffer = NULL;
    HRESULT hr;

    Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = BUFFER_SIZE;
    Desc.Height = Desc.DepthOrArraySize = Desc.MipLevels = 1;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Desc.Flags = Flags;
    hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Buffer);
    ok(hr == S_OK, "buffer of heap type %u: %#lx\n", Type, hr);
    return Buffer;
}

static ID3D12RootSignature *CreateRoot(ID3D12Device *Device, ID3DBlob *Blob, const char *Name)
{
    ID3D12RootSignature *Root = NULL;
    HRESULT hr;

    hr = Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Root);
    ok(hr == S_OK, "root signature from %s: %#lx\n", Name, hr);
    return Root;
}

static void CheckDispatch(struct d3d12_test_context *Context, ID3DBlob *Code, ID3D12RootSignature *Root,
                          ID3D12RootSignature *PipelineRoot, const char *Name, UINT First)
{
    const UINT Values[2] = { First, ~First };
    D3D12_COMPUTE_PIPELINE_STATE_DESC Desc = {};
    ID3D12PipelineState *Pipeline = NULL;
    ID3D12Resource *Results, *Readback;
    HRESULT hr;
    UINT *Data;

    Desc.pRootSignature = PipelineRoot;
    Desc.CS.pShaderBytecode = Code->GetBufferPointer();
    Desc.CS.BytecodeLength = Code->GetBufferSize();
    hr = Context->device->CreateComputePipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&Pipeline);
    ok(hr == S_OK, "%s: pipeline: %#lx\n", Name, hr);
    if (FAILED(hr))
        return;
    Results = CreateBuffer(Context->device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
    Readback = CreateBuffer(Context->device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (Results && Readback)
    {
        d3d12_test_transition(Context->list, Results, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        Context->list->SetComputeRootSignature(Root);
        Context->list->SetPipelineState(Pipeline);
        Context->list->SetComputeRoot32BitConstants(0, ARRAYSIZE(Values), Values, 0);
        Context->list->SetComputeRootUnorderedAccessView(1, Results->GetGPUVirtualAddress());
        Context->list->Dispatch(1, 1, 1);
        d3d12_test_transition(Context->list, Results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        Context->list->CopyResource(Readback, Results);
        if (d3d12_test_execute(Context, Context->list, D3D12_TEST_WAIT))
        {
            hr = Readback->Map(0, NULL, (void **)&Data);
            ok(hr == S_OK, "%s: map: %#lx\n", Name, hr);
            if (SUCCEEDED(hr))
            {
                ok(Data[0] == Values[0] && Data[1] == Values[1], "%s: %#x %#x\n", Name, Data[0], Data[1]);
                Readback->Unmap(0, NULL);
            }
        }
        hr = Context->allocator->Reset();
        ok(hr == S_OK, "%s: allocator: %#lx\n", Name, hr);
        hr = Context->list->Reset(Context->allocator, NULL);
        ok(hr == S_OK, "%s: list: %#lx\n", Name, hr);
    }
    if (Readback)
        Readback->Release();
    if (Results)
        Results->Release();
    Pipeline->Release();
}

START_TEST(shader_root_signature)
{
    ID3D12RootSignature *Root = NULL, *PartRoot = NULL;
    struct d3d12_test_context Context = {};
    ID3DBlob *Code = NULL, *Part = NULL;
    HRESULT hr;

    hr = D3DCompile(ShaderSource, sizeof(ShaderSource) - 1, NULL, NULL, NULL, "main", "cs_5_1", 0, 0, &Code, NULL);
    ok(hr == S_OK, "D3DCompile: %#lx\n", hr);
    if (SUCCEEDED(hr) && d3d12_test_init(&Context))
    {
        hr = D3DGetBlobPart(Code->GetBufferPointer(), Code->GetBufferSize(), D3D_BLOB_ROOT_SIGNATURE, 0, &Part);
        ok(hr == S_OK, "D3DGetBlobPart: %#lx\n", hr);
        Root = CreateRoot(Context.device, Code, "the shader");
        if (Part)
            PartRoot = CreateRoot(Context.device, Part, "its part");
        if (Root)
        {
            CheckDispatch(&Context, Code, Root, Root, "given", 0x1234567);
            CheckDispatch(&Context, Code, Root, NULL, "taken from the shader", 0x89abcdef);
        }
        if (PartRoot)
            CheckDispatch(&Context, Code, PartRoot, PartRoot, "from the part", 0x13579bdf);
    }
    if (PartRoot)
        PartRoot->Release();
    if (Root)
        Root->Release();
    if (Part)
        Part->Release();
    if (Code)
        Code->Release();
    d3d12_test_destroy(&Context);
}
