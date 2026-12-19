/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests unordered access to texels of several components as one word, and the bits that clears write
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define WIDTH 8
#define HEIGHT 4

static const struct
{
    DXGI_FORMAT Texture, View;
    UINT Bits, Count;
} Cases[] =
{
    { DXGI_FORMAT_R10G10B10A2_TYPELESS, DXGI_FORMAT_R32_UINT, 32, 1 }, { DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R32_UINT, 32, 1 },
    { DXGI_FORMAT_R16G16_TYPELESS, DXGI_FORMAT_R32_UINT, 32, 1 }, { DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_UINT, 32, 1 },
    { DXGI_FORMAT_B8G8R8A8_TYPELESS, DXGI_FORMAT_R32_UINT, 32, 1 }, { DXGI_FORMAT_B8G8R8X8_TYPELESS, DXGI_FORMAT_R32_UINT, 32, 1 },
    { DXGI_FORMAT_R32G32B32A32_TYPELESS, DXGI_FORMAT_R32G32B32A32_UINT, 32, 4 }, { DXGI_FORMAT_R16G16B16A16_TYPELESS, DXGI_FORMAT_R16G16B16A16_UINT, 16, 4 },
    { DXGI_FORMAT_R32G32_TYPELESS, DXGI_FORMAT_R32G32_UINT, 32, 2 }, { DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UINT, 8, 4 },
    { DXGI_FORMAT_R16G16_TYPELESS, DXGI_FORMAT_R16G16_UINT, 16, 2 }, { DXGI_FORMAT_R8G8_TYPELESS, DXGI_FORMAT_R8G8_UINT, 8, 2 },
    { DXGI_FORMAT_R16_TYPELESS, DXGI_FORMAT_R16_UINT, 16, 1 }, { DXGI_FORMAT_R8_TYPELESS, DXGI_FORMAT_R8_UINT, 8, 1 },
};
static const UINT Values[][4] =
{
    { ~0u, ~0u, ~0u, ~0u }, { 0x7f800001, 0xff800001, 0x7f807c01, 0xff80fc01 }, { 0x7c01, 0xfc01, 0x7e55, 0xfeaa }, { 0x7c017c01, 0xfc02, 0x80000000, 1 },
    { 0x12345678, 0x9abcdef0, 0x0f1e2d3c, 0x4b5a6978 },
};

struct Objects
{
    ID3D12RootSignature *Root;
    ID3D12PipelineState *Pipeline;
    ID3D12DescriptorHeap *Visible, *Hidden;
    ID3D12Resource *Copy;
};

static ID3D12Resource *MakeTexture(ID3D12Device *Device, DXGI_FORMAT Format)
{
    const D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Texture = NULL;
    HRESULT Hr;

    Desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    Desc.Width = WIDTH;
    Desc.Height = HEIGHT;
    Desc.DepthOrArraySize = 1;
    Desc.MipLevels = 1;
    Desc.Format = Format;
    Desc.SampleDesc.Count = 1;
    Desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    Hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, NULL, __uuidof(ID3D12Resource), (void **)&Texture);
    ok(Hr == S_OK, "format %u: texture %#lx\n", Format, Hr);
    return Texture;
}

static BOOL MakeObjects(ID3D12Device *Device, Objects *o)
{
    static const char Source[] =
        "RWTexture2D<uint> t : register(u0);\n"
        "[numthreads(8, 4, 1)] void main(uint2 p : SV_DispatchThreadID) { t[p] = (t[p] ^ 0x80402010) + p.x * 256 + p.y; }\n";
    const D3D12_DESCRIPTOR_RANGE Range = { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, 0 };
    const D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_READBACK };
    D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = { D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
    D3D12_COMPUTE_PIPELINE_STATE_DESC PipelineDesc = {};
    D3D12_ROOT_SIGNATURE_DESC RootDesc = {};
    D3D12_RESOURCE_DESC CopyDesc = {};
    D3D12_ROOT_PARAMETER Parameter = {};
    ID3DBlob *Blob = NULL;
    HRESULT Hr;

    Parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    Parameter.DescriptorTable.NumDescriptorRanges = 1;
    Parameter.DescriptorTable.pDescriptorRanges = &Range;
    RootDesc.NumParameters = 1;
    RootDesc.pParameters = &Parameter;
    Hr = D3D12SerializeRootSignature(&RootDesc, D3D_ROOT_SIGNATURE_VERSION_1_0, &Blob, NULL);
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    if (FAILED(Hr))
        return FALSE;
    Hr = Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&o->Root);
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    DROP(Blob);
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Blob, NULL);
    ok(Hr == S_OK, "compile: %#lx\n", Hr);
    if (FAILED(Hr) || !o->Root)
        return FALSE;
    PipelineDesc.pRootSignature = o->Root;
    PipelineDesc.CS = { Blob->GetBufferPointer(), Blob->GetBufferSize() };
    Hr = Device->CreateComputePipelineState(&PipelineDesc, __uuidof(ID3D12PipelineState), (void **)&o->Pipeline);
    ok(Hr == S_OK, "pipeline: %#lx\n", Hr);
    DROP(Blob);
    Hr = Device->CreateDescriptorHeap(&HeapDesc, __uuidof(ID3D12DescriptorHeap), (void **)&o->Visible);
    ok(Hr == S_OK, "visible heap: %#lx\n", Hr);
    HeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    Hr = Device->CreateDescriptorHeap(&HeapDesc, __uuidof(ID3D12DescriptorHeap), (void **)&o->Hidden);
    ok(Hr == S_OK, "hidden heap: %#lx\n", Hr);
    CopyDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    CopyDesc.Width = HEIGHT * D3D12_TEXTURE_DATA_PITCH_ALIGNMENT;
    CopyDesc.Height = 1;
    CopyDesc.DepthOrArraySize = 1;
    CopyDesc.MipLevels = 1;
    CopyDesc.SampleDesc.Count = 1;
    CopyDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &CopyDesc, D3D12_RESOURCE_STATE_COPY_DEST, NULL, __uuidof(ID3D12Resource), (void **)&o->Copy);
    ok(Hr == S_OK, "readback: %#lx\n", Hr);
    return o->Pipeline && o->Visible && o->Hidden && o->Copy;
}

/* Clears a texture, all of it or but the first column, and lets the shader edit the words when asked. */
static BOOL Run(d3d12_test_context *Context, Objects *o, UINT Case, const UINT *Value, BOOL Partly, BOOL Edit)
{
    const D3D12_CPU_DESCRIPTOR_HANDLE Visible = o->Visible->GetCPUDescriptorHandleForHeapStart(), Hidden = o->Hidden->GetCPUDescriptorHandleForHeapStart();
    const D3D12_RECT Rect = { 1, 0, WIDTH, HEIGHT };
    D3D12_UNORDERED_ACCESS_VIEW_DESC View = { Cases[Case].View, D3D12_UAV_DIMENSION_TEXTURE2D };
    D3D12_TEXTURE_COPY_LOCATION From = {}, To = {};
    static const UINT Zero[4] = {};
    D3D12_RESOURCE_BARRIER Barrier = {};
    ID3D12Resource *Texture = MakeTexture(Context->device, Cases[Case].Texture);
    ID3D12GraphicsCommandList *List = Context->list;
    BOOL Result;

    if (!Texture)
        return FALSE;
    Context->device->CreateUnorderedAccessView(Texture, NULL, &View, Visible);
    Context->device->CreateUnorderedAccessView(Texture, NULL, &View, Hidden);
    Context->allocator->Reset();
    List->Reset(Context->allocator, NULL);
    List->SetDescriptorHeaps(1, &o->Visible);
    Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    Barrier.UAV.pResource = Texture;
    if (Partly)
    {
        List->ClearUnorderedAccessViewUint(o->Visible->GetGPUDescriptorHandleForHeapStart(), Hidden, Texture, Zero, 0, NULL);
        List->ResourceBarrier(1, &Barrier);
    }
    List->ClearUnorderedAccessViewUint(o->Visible->GetGPUDescriptorHandleForHeapStart(), Hidden, Texture, Value, Partly, Partly ? &Rect : NULL);
    List->ResourceBarrier(1, &Barrier);
    if (Edit)
    {
        List->SetComputeRootSignature(o->Root);
        List->SetPipelineState(o->Pipeline);
        List->SetComputeRootDescriptorTable(0, o->Visible->GetGPUDescriptorHandleForHeapStart());
        List->Dispatch(1, 1, 1);
    }
    d3d12_test_transition(List, Texture, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    From.pResource = Texture;
    From.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    To.pResource = o->Copy;
    To.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    To.PlacedFootprint.Footprint = { Cases[Case].Texture, WIDTH, HEIGHT, 1, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT };
    List->CopyTextureRegion(&To, 0, 0, 0, &From, NULL);
    Result = d3d12_test_execute(Context, List, D3D12_TEST_WAIT);
    ok(Result, "format %u: not finished\n", Cases[Case].Texture);
    Texture->Release();
    return Result;
}

START_TEST(word_views)
{
    d3d12_test_context Context;
    Objects o = {};

    if (!d3d12_test_init(&Context))
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    Context.list->Close();
    if (MakeObjects(Context.device, &o))
    {
        for (UINT Case = 0; Case < ARRAYSIZE(Cases); Case++)
            for (UINT Value = 0; Value < ARRAYSIZE(Values); Value++)
                for (UINT Mode = 0; Mode < (Cases[Case].View == DXGI_FORMAT_R32_UINT ? 3u : 2u); Mode++)
                {
                    const UINT Mask = Cases[Case].Bits == 32 ? ~0u : (1u << Cases[Case].Bits) - 1, Bytes = Cases[Case].Bits / 8;
                    const BYTE *Data = NULL;
                    UINT Wrong = 0, First = 0, FirstWanted = 0;
                    HRESULT Hr;

                    if (!Run(&Context, &o, Case, Values[Value], Mode == 1, Mode == 2))
                        continue;
                    Hr = o.Copy->Map(0, NULL, (void **)&Data);
                    ok(Hr == S_OK, "map: %#lx\n", Hr);
                    if (FAILED(Hr))
                        continue;
                    for (UINT y = 0; y < HEIGHT; y++)
                        for (UINT x = 0; x < WIDTH; x++)
                            for (UINT c = 0; c < Cases[Case].Count; c++)
                            {
                                UINT Wanted = Mode == 1 && !x ? 0 : Values[Value][c] & Mask, Got = 0;

                                if (Mode == 2)
                                    Wanted = (Wanted ^ 0x80402010) + x * 256 + y;
                                memcpy(&Got, Data + y * D3D12_TEXTURE_DATA_PITCH_ALIGNMENT + (x * Cases[Case].Count + c) * Bytes, Bytes);
                                if (Got != Wanted && !Wrong++)
                                {
                                    First = Got;
                                    FirstWanted = Wanted;
                                }
                            }
                    o.Copy->Unmap(0, NULL);
                    ok(!Wrong, "format %u, view %u, value %u, mode %u: %u wrong, first %#x, expected %#x\n", Cases[Case].Texture, Cases[Case].View, Value, Mode,
                       Wrong, First, FirstWanted);
                }
        ok(Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Context.device->GetDeviceRemovedReason());
    }
    DROP(o.Copy);
    DROP(o.Hidden);
    DROP(o.Visible);
    DROP(o.Pipeline);
    DROP(o.Root);
    d3d12_test_destroy(&Context);
}
