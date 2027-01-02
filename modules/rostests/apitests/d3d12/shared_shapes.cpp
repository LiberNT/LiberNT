/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 12 resources of every shape and heaps opened from a shared handle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3d11_1.h>

#define DROP(Object) do { if (Object) { (Object)->Release(); (Object) = NULL; } } while (0)
#define check_hr(Expression, Expected, ...) do { HRESULT Result_ = (Expression); \
    ok(Result_ == (Expected), __VA_ARGS__); if (Result_ != (Expected)) trace("  returned %#lx\n", Result_); } while (0)

struct SHAPE
{
    const char *Name;
    D3D12_RESOURCE_DIMENSION Dimension;
    UINT64 Width;
    UINT Height;
    UINT16 Depth;
    UINT16 Mips;
    DXGI_FORMAT Format;
    UINT Samples;
    D3D12_RESOURCE_FLAGS Flags;
    HRESULT Open11;
};

static const D3D12_RESOURCE_FLAGS Plain = D3D12_RESOURCE_FLAG_NONE;
static const D3D12_RESOURCE_FLAGS Target = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
static const D3D12_RESOURCE_FLAGS Depth = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
static const D3D12_RESOURCE_FLAGS Simultaneous = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;
static const D3D12_RESOURCE_FLAGS Unordered = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;

static const SHAPE Shapes[] =
{
    { "buffer", D3D12_RESOURCE_DIMENSION_BUFFER, 5000, 1, 1, 1, DXGI_FORMAT_UNKNOWN, 1, Plain, E_INVALIDARG },
    { "unordered buffer", D3D12_RESOURCE_DIMENSION_BUFFER, 100000, 1, 1, 1, DXGI_FORMAT_UNKNOWN, 1, Unordered, E_INVALIDARG },
    { "2D", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target, S_OK },
    { "plain 2D", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Plain, E_INVALIDARG },
    { "unordered color", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Unordered, E_INVALIDARG },
    { "unordered target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target | Unordered, E_INVALIDARG },
    { "simultaneous", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Plain | Simultaneous, E_INVALIDARG },
    { "simultaneous target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target | Simultaneous, S_OK },
    { "simultaneous mips", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 4, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target | Simultaneous, E_INVALIDARG },
    { "simultaneous array", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 3, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target | Simultaneous, S_OK },
    { "target array", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 3, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target, S_OK },
    { "float target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, Target, S_OK },
    { "red target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8_UNORM, 1, Target, S_OK },
    { "integer target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R32_UINT, 1, Target, E_INVALIDARG },
    { "BGRA target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, 1, Target, S_OK },
    { "typeless target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, 1, Target, E_INVALIDARG },
    { "NV12 target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 64, 32, 1, 1, DXGI_FORMAT_NV12, 1, Target, E_INVALIDARG },
    { "simultaneous integer", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R32_UINT, 1, Target | Simultaneous, S_OK },
    { "simultaneous small float", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R11G11B10_FLOAT, 1, Target | Simultaneous, S_OK },
    { "simultaneous wide float", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, Target | Simultaneous, E_INVALIDARG },
    { "simultaneous pair", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R32G32_FLOAT, 1, Target | Simultaneous, E_INVALIDARG },
    { "simultaneous short pair", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R16G16_UNORM, 1, Target | Simultaneous, S_OK },
    { "simultaneous unordered target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target | Unordered | Simultaneous, S_OK },
    { "simultaneous typeless", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, 1, Target | Simultaneous, S_OK },
    { "SRGB target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, 1, Target, S_OK },
    { "ten bit target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R10G10B10A2_UNORM, 1, Target, S_OK },
    { "short target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R16_UNORM, 1, Target, S_OK },
    { "small float target", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 1, DXGI_FORMAT_R11G11B10_FLOAT, 1, Target, E_INVALIDARG },
    { "2D mips", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 60, 36, 1, 4, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Target, E_INVALIDARG },
    { "2D array", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 32, 20, 3, 2, DXGI_FORMAT_R16G16B16A16_FLOAT, 1, Target, E_INVALIDARG },
    { "cube faces", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 32, 32, 6, 1, DXGI_FORMAT_R8_UNORM, 1, Plain, E_INVALIDARG },
    { "unordered 2D", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 48, 16, 1, 1, DXGI_FORMAT_R32_UINT, 1, Unordered, E_INVALIDARG },
    { "compressed", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 64, 32, 1, 3, DXGI_FORMAT_BC1_UNORM, 1, Plain, E_INVALIDARG },
    { "1D", D3D12_RESOURCE_DIMENSION_TEXTURE1D, 100, 1, 2, 3, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Plain, E_INVALIDARG },
    { "3D", D3D12_RESOURCE_DIMENSION_TEXTURE3D, 20, 12, 5, 2, DXGI_FORMAT_R8G8B8A8_UNORM, 1, Plain, E_INVALIDARG },
    { "depth", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 40, 24, 1, 1, DXGI_FORMAT_D32_FLOAT, 1, Depth, E_INVALIDARG },
    { "NV12", D3D12_RESOURCE_DIMENSION_TEXTURE2D, 64, 32, 1, 1, DXGI_FORMAT_NV12, 1, Plain, E_INVALIDARG },
    { "multisample", D3D12_RESOURCE_DIMENSION_TEXTURE2D, D3D12_TEST_SIZE, D3D12_TEST_SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 4, Target, E_INVALIDARG },
};

struct SHARED_SETUP
{
    d3d12_test_context Context;
    ID3D11Device1 *Device11;
    ID3D11DeviceContext *Context11;
};

static ID3D12Resource *MakeBuffer(ID3D12Device *Device, D3D12_HEAP_TYPE Type, UINT64 Bytes)
{
    D3D12_HEAP_PROPERTIES Heap = { Type };
    D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, Bytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 },
                                 D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
    ID3D12Resource *Buffer = NULL;

    check_hr(Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc,
                                             Type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST,
                                             NULL, IID_PPV_ARGS(&Buffer)), S_OK, "staging buffer\n");
    return Buffer;
}

static BOOL Run(SHARED_SETUP &S)
{
    BOOL Done = d3d12_test_execute(&S.Context, S.Context.list, D3D12_TEST_WAIT);

    check_hr(S.Context.allocator->Reset(), S_OK, "allocator reset\n");
    check_hr(S.Context.list->Reset(S.Context.allocator, NULL), S_OK, "list reset\n");
    return Done;
}

static BYTE Pattern(UINT64 Offset)
{
    return (BYTE)(Offset * 13 + Offset / 251 + 5);
}

static BOOL IsHalfNan(UINT Value)
{
    return (Value & 0x7c00) == 0x7c00 && (Value & 0x3ff);
}

static BOOL SameByte(const SHAPE &Shape, const BYTE *Line, UINT64 Byte, UINT64 Start)
{
    const UINT64 Half = Byte & ~1ull;

    if (Line[Byte] == Pattern(Start + Byte))
        return TRUE;
    return Shape.Format == DXGI_FORMAT_R16G16B16A16_FLOAT && IsHalfNan(Line[Half] | Line[Half + 1] << 8) &&
           IsHalfNan(Pattern(Start + Half) | Pattern(Start + Half + 1) << 8);
}

static UINT Footprints(ID3D12Device *Device, const D3D12_RESOURCE_DESC *Desc, D3D12_PLACED_SUBRESOURCE_FOOTPRINT *Layouts,
                       UINT *Rows, UINT64 *RowBytes, UINT64 *Total)
{
    UINT Count = Desc->MipLevels;

    if (Desc->Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE3D)
        Count *= Desc->DepthOrArraySize;
    if (Desc->Format == DXGI_FORMAT_NV12)
        Count *= 2;
    Device->GetCopyableFootprints(Desc, 0, Count, 0, Layouts, Rows, RowBytes, Total);
    return Count;
}

static void CopyAll(ID3D12GraphicsCommandList *List, ID3D12Resource *Texture, ID3D12Resource *Buffer,
                    const D3D12_PLACED_SUBRESOURCE_FOOTPRINT *Layouts, UINT Count, BOOL Upload)
{
    UINT Index;

    for (Index = 0; Index < Count; Index++)
    {
        D3D12_TEXTURE_COPY_LOCATION Image = {}, Linear = {};

        Image.pResource = Texture;
        Image.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        Image.SubresourceIndex = Index;
        Linear.pResource = Buffer;
        Linear.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        Linear.PlacedFootprint = Layouts[Index];
        if (Upload)
            List->CopyTextureRegion(&Image, 0, 0, 0, &Linear, NULL);
        else
            List->CopyTextureRegion(&Linear, 0, 0, 0, &Image, NULL);
    }
}

static UINT64 Mismatches(const BYTE *Data, const D3D12_PLACED_SUBRESOURCE_FOOTPRINT *Layouts, const UINT *Rows,
                         const UINT64 *RowBytes, UINT Count)
{
    UINT64 Bad = 0, Byte;
    UINT Index, Slice, Row;

    for (Index = 0; Index < Count; Index++)
        for (Slice = 0; Slice < Layouts[Index].Footprint.Depth; Slice++)
            for (Row = 0; Row < Rows[Index]; Row++)
            {
                UINT64 Start = Layouts[Index].Offset + (UINT64)(Slice * Rows[Index] + Row) * Layouts[Index].Footprint.RowPitch;
                for (Byte = 0; Byte < RowBytes[Index]; Byte++)
                    Bad += Data[Start + Byte] != Pattern(Start + Byte);
            }
    return Bad;
}

static void TransferD3D12(SHARED_SETUP &S, const SHAPE &Shape, ID3D12Resource *Original, ID3D12Resource *Opened)
{
    D3D12_RESOURCE_DESC Desc = Original->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT Layouts[16];
    UINT64 RowBytes[16], Total = 0;
    ID3D12Resource *Upload, *Readback;
    BYTE *Data = NULL;
    UINT Rows[16], Count = 0;
    UINT64 Index, Bad = 0;

    if (Shape.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
        Total = Shape.Width;
    else
        Count = Footprints(S.Context.device, &Desc, Layouts, Rows, RowBytes, &Total);
    Upload = MakeBuffer(S.Context.device, D3D12_HEAP_TYPE_UPLOAD, Total);
    Readback = MakeBuffer(S.Context.device, D3D12_HEAP_TYPE_READBACK, Total);
    if (Upload && Readback && SUCCEEDED(Upload->Map(0, NULL, (void **)&Data)))
    {
        for (Index = 0; Index < Total; Index++)
            Data[Index] = Pattern(Index);
        Upload->Unmap(0, NULL);
        if (!Count)
            S.Context.list->CopyBufferRegion(Original, 0, Upload, 0, Total);
        else
            CopyAll(S.Context.list, Original, Upload, Layouts, Count, TRUE);
        d3d12_test_transition(S.Context.list, Original, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
        ok(Run(S), "%s: the upload did not finish\n", Shape.Name);
        d3d12_test_transition(S.Context.list, Opened, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (!Count)
            S.Context.list->CopyBufferRegion(Readback, 0, Opened, 0, Total);
        else
            CopyAll(S.Context.list, Opened, Readback, Layouts, Count, FALSE);
        d3d12_test_transition(S.Context.list, Opened, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        ok(Run(S), "%s: the readback did not finish\n", Shape.Name);
        Data = NULL;
        check_hr(Readback->Map(0, NULL, (void **)&Data), S_OK, "%s: map the readback\n", Shape.Name);
        if (Data)
        {
            if (!Count)
                for (Index = 0; Index < Total; Index++)
                    Bad += Data[Index] != Pattern(Index);
            else
                Bad = Mismatches(Data, Layouts, Rows, RowBytes, Count);
            ok(!Bad, "%s: %u bytes differ through the opened resource\n", Shape.Name, (UINT)Bad);
            Readback->Unmap(0, NULL);
        }
    }
    DROP(Upload);
    DROP(Readback);
}

static ID3D11Resource *MakeStaging(ID3D11Device *Device, ID3D11Resource *Resource, const SHAPE &Shape)
{
    ID3D11Resource *Staging = NULL;

    switch (Shape.Dimension)
    {
        case D3D12_RESOURCE_DIMENSION_BUFFER:
        {
            D3D11_BUFFER_DESC Desc;
            static_cast<ID3D11Buffer *>(Resource)->GetDesc(&Desc);
            ok(Desc.ByteWidth == Shape.Width, "%s: Direct3D 11 width %u\n", Shape.Name, Desc.ByteWidth);
            D3D11_BUFFER_DESC Copy = { Desc.ByteWidth, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0 };
            Device->CreateBuffer(&Copy, NULL, reinterpret_cast<ID3D11Buffer **>(&Staging));
            break;
        }
        case D3D12_RESOURCE_DIMENSION_TEXTURE1D:
        {
            D3D11_TEXTURE1D_DESC Desc;
            static_cast<ID3D11Texture1D *>(Resource)->GetDesc(&Desc);
            ok(Desc.Width == Shape.Width && Desc.ArraySize == Shape.Depth && Desc.MipLevels == Shape.Mips && Desc.Format == Shape.Format,
               "%s: Direct3D 11 width %u array %u mips %u format %u\n", Shape.Name, Desc.Width, Desc.ArraySize, Desc.MipLevels, Desc.Format);
            Desc.Usage = D3D11_USAGE_STAGING;
            Desc.BindFlags = Desc.MiscFlags = 0;
            Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            Device->CreateTexture1D(&Desc, NULL, reinterpret_cast<ID3D11Texture1D **>(&Staging));
            break;
        }
        case D3D12_RESOURCE_DIMENSION_TEXTURE2D:
        {
            D3D11_TEXTURE2D_DESC Desc;
            static_cast<ID3D11Texture2D *>(Resource)->GetDesc(&Desc);
            ok(Desc.Width == Shape.Width && Desc.Height == Shape.Height && Desc.ArraySize == Shape.Depth && Desc.MipLevels == Shape.Mips &&
               Desc.Format == Shape.Format && Desc.SampleDesc.Count == Shape.Samples,
               "%s: Direct3D 11 %ux%u array %u mips %u format %u samples %u\n", Shape.Name, Desc.Width, Desc.Height, Desc.ArraySize,
               Desc.MipLevels, Desc.Format, Desc.SampleDesc.Count);
            ok(Desc.BindFlags == (UINT)(Shape.Flags & Unordered ? 0xa8 : 0x28) && Desc.MiscFlags == 0x802 && !Desc.CPUAccessFlags &&
               Desc.Usage == D3D11_USAGE_DEFAULT, "%s: Direct3D 11 bind %#x misc %#x cpu %#x usage %u\n", Shape.Name, Desc.BindFlags,
               Desc.MiscFlags, Desc.CPUAccessFlags, Desc.Usage);
            if (Shape.Samples > 1 || Shape.Format == DXGI_FORMAT_NV12)
                break;
            Desc.Usage = D3D11_USAGE_STAGING;
            Desc.BindFlags = Desc.MiscFlags = 0;
            Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            Device->CreateTexture2D(&Desc, NULL, reinterpret_cast<ID3D11Texture2D **>(&Staging));
            break;
        }
        default:
        {
            D3D11_TEXTURE3D_DESC Desc;
            static_cast<ID3D11Texture3D *>(Resource)->GetDesc(&Desc);
            ok(Desc.Width == Shape.Width && Desc.Height == Shape.Height && Desc.Depth == Shape.Depth && Desc.MipLevels == Shape.Mips &&
               Desc.Format == Shape.Format, "%s: Direct3D 11 %ux%ux%u mips %u format %u\n", Shape.Name, Desc.Width, Desc.Height, Desc.Depth,
               Desc.MipLevels, Desc.Format);
            Desc.Usage = D3D11_USAGE_STAGING;
            Desc.BindFlags = Desc.MiscFlags = 0;
            Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            Device->CreateTexture3D(&Desc, NULL, reinterpret_cast<ID3D11Texture3D **>(&Staging));
            break;
        }
    }
    return Staging;
}

static void CheckD3D11(SHARED_SETUP &S, const SHAPE &Shape, const D3D12_RESOURCE_DESC &Desc, HANDLE Handle)
{
    D3D11_RESOURCE_DIMENSION Dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT Layouts[16];
    ID3D11Resource *Resource = NULL, *Staging;
    UINT64 RowBytes[16], Total, Bad = 0, Byte;
    UINT Rows[16], Count = 1, Index, Slice, Row;
    D3D11_MAPPED_SUBRESOURCE Mapped;

    if (!S.Device11)
        return;
    check_hr(S.Device11->OpenSharedResource1(Handle, IID_PPV_ARGS(&Resource)), Shape.Open11, "%s: open on a Direct3D 11 device\n", Shape.Name);
    if (!Resource)
        return;
    Resource->GetType(&Dimension);
    ok((UINT)Dimension == (UINT)Shape.Dimension, "%s: Direct3D 11 dimension %u\n", Shape.Name, Dimension);
    if ((UINT)Dimension == (UINT)Shape.Dimension && (Staging = MakeStaging(S.Device11, Resource, Shape)))
    {
        S.Context11->CopyResource(Staging, Resource);
        if (Shape.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
        {
            memset(&Layouts[0], 0, sizeof(Layouts[0]));
            Layouts[0].Footprint.Depth = Rows[0] = 1;
            RowBytes[0] = Shape.Width;
        }
        else
            Count = Footprints(S.Context.device, &Desc, Layouts, Rows, RowBytes, &Total);
        for (Index = 0; Index < Count; Index++)
        {
            check_hr(S.Context11->Map(Staging, Index, D3D11_MAP_READ, 0, &Mapped), S_OK, "%s: map subresource %u\n", Shape.Name, Index);
            if (!Mapped.pData)
                continue;
            for (Slice = 0; Slice < Layouts[Index].Footprint.Depth; Slice++)
                for (Row = 0; Row < Rows[Index]; Row++)
                {
                    const BYTE *Line = static_cast<const BYTE *>(Mapped.pData) + Slice * Mapped.DepthPitch + Row * Mapped.RowPitch;
                    UINT64 Start = Layouts[Index].Offset + (UINT64)(Slice * Rows[Index] + Row) * Layouts[Index].Footprint.RowPitch;
                    for (Byte = 0; Byte < RowBytes[Index]; Byte++)
                        Bad += !SameByte(Shape, Line, Byte, Start);
                }
            S.Context11->Unmap(Staging, Index);
        }
        ok(!Bad, "%s: %u bytes differ through Direct3D 11\n", Shape.Name, (UINT)Bad);
        Staging->Release();
    }
    Resource->Release();
}

static void TransferSamples(SHARED_SETUP &S, const SHAPE &Shape, ID3D12Resource *Original, ID3D12Resource *Opened)
{
    static const FLOAT Color[4] = { 0.2f, 0.4f, 0.6f, 0.8f };
    D3D12_CPU_DESCRIPTOR_HANDLE View = d3d12_test_rtv(&S.Context, 0);
    D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC Desc = Original->GetDesc();
    ID3D12Resource *Single = NULL;
    DWORD Texel = 0;

    Desc.SampleDesc.Count = 1;
    Desc.Alignment = 0;
    check_hr(S.Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_RESOLVE_DEST, NULL,
                                                       IID_PPV_ARGS(&Single)), S_OK, "%s: resolve target\n", Shape.Name);
    if (!Single)
        return;
    S.Context.device->CreateRenderTargetView(Original, NULL, View);
    d3d12_test_transition(S.Context.list, Original, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
    S.Context.list->ClearRenderTargetView(View, Color, 0, NULL);
    d3d12_test_transition(S.Context.list, Original, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
    ok(Run(S), "%s: the clear did not finish\n", Shape.Name);
    d3d12_test_transition(S.Context.list, Opened, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
    S.Context.list->ResolveSubresource(Single, 0, Opened, 0, Shape.Format);
    d3d12_test_transition(S.Context.list, Opened, D3D12_RESOURCE_STATE_RESOLVE_SOURCE, D3D12_RESOURCE_STATE_COMMON);
    ok(d3d12_test_execute(&S.Context, S.Context.list, D3D12_TEST_WAIT), "%s: the resolve did not finish\n", Shape.Name);
    ok(d3d12_test_read_texel(&S.Context, Single, D3D12_RESOURCE_STATE_RESOLVE_DEST, 31, 31, &Texel), "%s: no texel\n", Shape.Name);
    check_hr(S.Context.allocator->Reset(), S_OK, "allocator reset\n");
    check_hr(S.Context.list->Reset(S.Context.allocator, NULL), S_OK, "list reset\n");
    ok(Texel == 0xcc996633, "%s: texel %#lx through the opened resource\n", Shape.Name, Texel);
    Single->Release();
}

static void TestShape(SHARED_SETUP &S, const SHAPE &Shape)
{
    D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT }, GotHeap = {};
    ID3D12Resource *Original = NULL, *Opened = NULL;
    D3D12_HEAP_FLAGS HeapFlags = D3D12_HEAP_FLAG_NONE, WantedFlags = D3D12_HEAP_FLAG_NONE;
    D3D12_RESOURCE_DESC Desc = {}, Got;
    HANDLE Handle = NULL;

    Desc.Dimension = Shape.Dimension;
    Desc.Width = Shape.Width;
    Desc.Height = Shape.Height;
    Desc.DepthOrArraySize = Shape.Depth;
    Desc.MipLevels = Shape.Mips;
    Desc.Format = Shape.Format;
    Desc.SampleDesc.Count = Shape.Samples;
    Desc.Layout = Shape.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER ? D3D12_TEXTURE_LAYOUT_ROW_MAJOR : D3D12_TEXTURE_LAYOUT_UNKNOWN;
    Desc.Flags = Shape.Flags;
    check_hr(S.Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_SHARED, &Desc, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                       IID_PPV_ARGS(&Original)), S_OK, "%s: create\n", Shape.Name);
    if (!Original)
        return;
    check_hr(S.Context.device->CreateSharedHandle(Original, NULL, GENERIC_ALL, NULL, &Handle), S_OK, "%s: share\n", Shape.Name);
    if (Handle)
    {
        check_hr(S.Context.device->OpenSharedHandle(Handle, IID_PPV_ARGS(&Opened)), S_OK, "%s: open\n", Shape.Name);
        if (Opened)
        {
            Desc = Original->GetDesc();
            Got = Opened->GetDesc();
            ok(Got.Dimension == Desc.Dimension && Got.Width == Desc.Width && Got.Height == Desc.Height && Got.DepthOrArraySize == Desc.DepthOrArraySize,
               "%s: opened dimension %u, %ux%ux%u\n", Shape.Name, Got.Dimension, (UINT)Got.Width, Got.Height, Got.DepthOrArraySize);
            ok(Got.MipLevels == Desc.MipLevels && Got.Format == Desc.Format && Got.SampleDesc.Count == Desc.SampleDesc.Count,
               "%s: opened mips %u format %u samples %u\n", Shape.Name, Got.MipLevels, Got.Format, Got.SampleDesc.Count);
            ok(Got.Flags == Desc.Flags, "%s: opened flags %#x, expected %#x\n", Shape.Name, Got.Flags, Desc.Flags);
            ok(Got.Layout == Desc.Layout && Got.Alignment == Desc.Alignment, "%s: opened layout %u alignment %u, expected %u and %u\n",
               Shape.Name, Got.Layout, (UINT)Got.Alignment, Desc.Layout, (UINT)Desc.Alignment);
            check_hr(Original->GetHeapProperties(&Heap, &WantedFlags), S_OK, "%s: heap properties\n", Shape.Name);
            check_hr(Opened->GetHeapProperties(&GotHeap, &HeapFlags), S_OK, "%s: opened heap properties\n", Shape.Name);
            ok(!memcmp(&GotHeap, &Heap, sizeof(Heap)), "%s: opened heap type %u nodes %u %u, expected %u, %u %u\n", Shape.Name, GotHeap.Type,
               GotHeap.CreationNodeMask, GotHeap.VisibleNodeMask, Heap.Type, Heap.CreationNodeMask, Heap.VisibleNodeMask);
            ok(HeapFlags == WantedFlags, "%s: opened heap flags %#x, expected %#x\n", Shape.Name, HeapFlags, WantedFlags);
            if (Shape.Samples > 1)
                TransferSamples(S, Shape, Original, Opened);
            else if (Shape.Format != DXGI_FORMAT_NV12)
                TransferD3D12(S, Shape, Original, Opened);
        }
        check_hr(S.Context.device->GetDeviceRemovedReason(), S_OK, "%s: device after the copies\n", Shape.Name);
        CheckD3D11(S, Shape, Desc, Handle);
        CloseHandle(Handle);
    }
    DROP(Opened);
    DROP(Original);
}

static void TestHeap(SHARED_SETUP &S)
{
    static const UINT64 Offset = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
    D3D12_RESOURCE_DESC Buffer = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, 5000, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 },
                                   D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
    ID3D12Resource *First = NULL, *Second = NULL, *Wrong = NULL;
    ID3D12Heap *Heap = NULL, *Opened = NULL;
    D3D12_HEAP_DESC Desc = {}, Got;
    HANDLE Handle = NULL;

    Desc.SizeInBytes = 4 * Offset;
    Desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
    Desc.Flags = D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    check_hr(S.Context.device->CreateHeap(&Desc, IID_PPV_ARGS(&Heap)), S_OK, "shared heap\n");
    if (!Heap)
        return;
    check_hr(S.Context.device->CreateSharedHandle(Heap, NULL, GENERIC_ALL, NULL, &Handle), S_OK, "share a heap\n");
    if (Handle)
    {
        check_hr(S.Context.device->OpenSharedHandle(Handle, IID_PPV_ARGS(&Wrong)), E_NOINTERFACE, "open a heap as a resource\n");
        check_hr(S.Context.device->OpenSharedHandle(Handle, IID_PPV_ARGS(&Opened)), S_OK, "open a heap\n");
        CloseHandle(Handle);
    }
    if (Opened)
    {
        Desc = Heap->GetDesc();
        Got = Opened->GetDesc();
        ok(Got.SizeInBytes == Desc.SizeInBytes && Got.Alignment == Desc.Alignment && Got.Flags == Desc.Flags &&
           Got.Properties.Type == Desc.Properties.Type, "opened heap of %u bytes, alignment %u, flags %#x, type %u\n",
           (UINT)Got.SizeInBytes, (UINT)Got.Alignment, Got.Flags, Got.Properties.Type);
        check_hr(S.Context.device->CreatePlacedResource(Heap, Offset, &Buffer, D3D12_RESOURCE_STATE_COPY_DEST, NULL, IID_PPV_ARGS(&First)), S_OK,
                 "placed buffer\n");
        check_hr(S.Context.device->CreatePlacedResource(Opened, Offset, &Buffer, D3D12_RESOURCE_STATE_COMMON, NULL, IID_PPV_ARGS(&Second)), S_OK,
                 "placed buffer in the opened heap\n");
        if (First && Second)
        {
            SHAPE Shape = { "buffer in a shared heap", D3D12_RESOURCE_DIMENSION_BUFFER, 5000, 1, 1, 1, DXGI_FORMAT_UNKNOWN, 1, Plain, S_OK };
            TransferD3D12(S, Shape, First, Second);
        }
    }
    DROP(Wrong);
    DROP(First);
    DROP(Second);
    DROP(Opened);
    DROP(Heap);
}

static void TestRules(SHARED_SETUP &S)
{
    static const struct
    {
        const char *Name;
        D3D12_HEAP_PROPERTIES Heap;
        HRESULT Expected;
    } Cases[] =
    {
        { "default", { D3D12_HEAP_TYPE_DEFAULT }, S_OK },
        { "upload", { D3D12_HEAP_TYPE_UPLOAD }, E_INVALIDARG },
        { "readback", { D3D12_HEAP_TYPE_READBACK }, E_INVALIDARG },
        { "custom hidden", { D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_NOT_AVAILABLE, D3D12_MEMORY_POOL_L0 }, S_OK },
        { "custom write back", { D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_BACK, D3D12_MEMORY_POOL_L0 }, E_INVALIDARG },
        { "custom write combined", { D3D12_HEAP_TYPE_CUSTOM, D3D12_CPU_PAGE_PROPERTY_WRITE_COMBINE, D3D12_MEMORY_POOL_L0 }, E_INVALIDARG },
    };
    D3D12_HEAP_PROPERTIES Heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC Buffer = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, 5000, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 },
                                   D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
    ID3D12Resource *Resource = NULL, *Opened = NULL;
    D3D12_HEAP_DESC HeapDesc = {};
    ID3D12Heap *Object = NULL;
    D3D12_RESOURCE_STATES State;
    HANDLE Handle;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        State = Cases[Index].Heap.Type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST;
        check_hr(S.Context.device->CreateCommittedResource(&Cases[Index].Heap, D3D12_HEAP_FLAG_SHARED, &Buffer, State, NULL, IID_PPV_ARGS(&Resource)),
                 Cases[Index].Expected, "%s: shared buffer\n", Cases[Index].Name);
        Handle = NULL;
        if (Resource)
            check_hr(S.Context.device->CreateSharedHandle(Resource, NULL, GENERIC_ALL, NULL, &Handle), S_OK, "%s: share\n", Cases[Index].Name);
        if (Handle)
        {
            check_hr(S.Context.device->OpenSharedHandle(Handle, IID_PPV_ARGS(&Opened)), S_OK, "%s: open\n", Cases[Index].Name);
            CloseHandle(Handle);
        }
        DROP(Opened);
        DROP(Resource);
        HeapDesc.SizeInBytes = D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT;
        HeapDesc.Properties = Cases[Index].Heap;
        HeapDesc.Flags = D3D12_HEAP_FLAG_SHARED | D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
        check_hr(S.Context.device->CreateHeap(&HeapDesc, IID_PPV_ARGS(&Object)), Cases[Index].Expected, "%s: shared heap\n", Cases[Index].Name);
        DROP(Object);
    }
    check_hr(S.Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Buffer, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
                                                       IID_PPV_ARGS(&Resource)), S_OK, "private buffer\n");
    Handle = NULL;
    if (Resource)
        check_hr(S.Context.device->CreateSharedHandle(Resource, NULL, GENERIC_ALL, NULL, &Handle), E_INVALIDARG, "share a private buffer\n");
    DROP(Resource);
    HeapDesc.Properties = Heap;
    HeapDesc.Flags = D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
    check_hr(S.Context.device->CreateHeap(&HeapDesc, IID_PPV_ARGS(&Object)), S_OK, "private heap\n");
    if (Object)
        check_hr(S.Context.device->CreateSharedHandle(Object, NULL, GENERIC_ALL, NULL, &Handle), E_INVALIDARG, "share a private heap\n");
    DROP(Object);
}

/* The families a named handle cannot share: 96 and 64 bits in two or three channels, packed depth, shared exponent,
 * subsampled colour, 16-bit packed colour and the block formats after BC3. */
static BOOL NamedSharing(UINT Format)
{
    return !((Format >= 5 && Format <= 8) || (Format >= 15 && Format <= 22) || (Format >= 44 && Format <= 47) ||
             (Format >= 67 && Format <= 69) || (Format >= 79 && Format <= 86) || (Format >= 94 && Format <= 99) || Format == 115);
}

static void TestOneBitTextures(SHARED_SETUP &S)
{
    static const struct
    {
        D3D11_USAGE Usage;
        UINT Bind;
        UINT Access;
    } Kinds[] = { { D3D11_USAGE_DEFAULT, 0, 0 }, { D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0 },
                  { D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ } };
    ID3D11Texture1D *Texture1D = NULL;
    ID3D11Texture2D *Texture2D = NULL;
    ID3D11Texture3D *Texture3D = NULL;
    UINT Kind;

    if (!S.Device11)
        return;
    for (Kind = 0; Kind < ARRAYSIZE(Kinds); Kind++)
    {
        D3D11_TEXTURE1D_DESC Desc1 = { 64, 1, 1, DXGI_FORMAT_R1_UNORM, Kinds[Kind].Usage, Kinds[Kind].Bind, Kinds[Kind].Access, 0 };
        D3D11_TEXTURE2D_DESC Desc2 = { 64, 64, 1, 1, DXGI_FORMAT_R1_UNORM, { 1, 0 }, Kinds[Kind].Usage, Kinds[Kind].Bind, Kinds[Kind].Access, 0 };
        D3D11_TEXTURE3D_DESC Desc3 = { 64, 64, 4, 1, DXGI_FORMAT_R1_UNORM, Kinds[Kind].Usage, Kinds[Kind].Bind, Kinds[Kind].Access, 0 };

        check_hr(S.Device11->CreateTexture1D(&Desc1, NULL, &Texture1D), E_INVALIDARG, "one bit 1D texture, kind %u\n", Kind);
        check_hr(S.Device11->CreateTexture2D(&Desc2, NULL, &Texture2D), E_INVALIDARG, "one bit 2D texture, kind %u\n", Kind);
        check_hr(S.Device11->CreateTexture3D(&Desc3, NULL, &Texture3D), E_INVALIDARG, "one bit 3D texture, kind %u\n", Kind);
        DROP(Texture1D);
        DROP(Texture2D);
        DROP(Texture3D);
    }
}

static void TestSharedFormats(SHARED_SETUP &S)
{
    D3D11_TEXTURE2D_DESC Desc = { 64, 64, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    ID3D11Texture2D *Texture = NULL;
    HRESULT Private, Global, Named;
    UINT Format;

    if (!S.Device11)
        return;
    for (Format = 1; Format < 191; Format++)
    {
        Desc.Format = (DXGI_FORMAT)Format;
        Desc.MiscFlags = 0;
        Private = S.Device11->CreateTexture2D(&Desc, NULL, &Texture);
        DROP(Texture);
        if (FAILED(Private))
            continue;
        Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        Global = S.Device11->CreateTexture2D(&Desc, NULL, &Texture);
        DROP(Texture);
        Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
        Named = S.Device11->CreateTexture2D(&Desc, NULL, &Texture);
        DROP(Texture);
        ok(Global == S_OK, "format %u: shared %#lx\n", Format, Global);
        ok(Named == (NamedSharing(Format) ? S_OK : E_INVALIDARG), "format %u: shared with a handle %#lx\n", Format, Named);
    }
}

static void PixelsFromD3D11(SHARED_SETUP &S, const char *Name, ID3D11Texture2D *Texture, ID3D12Resource *Opened)
{
    D3D12_RESOURCE_DESC Desc = Opened->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT Layouts[16];
    UINT64 RowBytes[16], Total = 0, Index;
    ID3D11Texture2D *Staging = NULL;
    D3D11_MAPPED_SUBRESOURCE Mapped;
    D3D11_TEXTURE2D_DESC Copy;
    ID3D12Resource *Readback;
    UINT Rows[16], Count;
    BYTE *Data;

    Count = Footprints(S.Context.device, &Desc, Layouts, Rows, RowBytes, &Total);
    Texture->GetDesc(&Copy);
    Copy.Usage = D3D11_USAGE_STAGING;
    Copy.BindFlags = Copy.MiscFlags = 0;
    Copy.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check_hr(S.Device11->CreateTexture2D(&Copy, NULL, &Staging), S_OK, "%s: staging texture\n", Name);
    Readback = MakeBuffer(S.Context.device, D3D12_HEAP_TYPE_READBACK, Total);
    Data = (BYTE *)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Total);
    if (Staging && Readback && Data)
    {
        for (Index = 0; Index < Total; Index++)
            Data[Index] = Pattern(Index);
        for (Index = 0; Index < Count; Index++)
            S.Context11->UpdateSubresource(Texture, (UINT)Index, NULL, Data + Layouts[Index].Offset, Layouts[Index].Footprint.RowPitch,
                                           Layouts[Index].Footprint.RowPitch * Rows[Index]);
        S.Context11->CopyResource(Staging, Texture);
        check_hr(S.Context11->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped), S_OK, "%s: wait for the upload\n", Name);
        S.Context11->Unmap(Staging, 0);
        d3d12_test_transition(S.Context.list, Opened, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
        CopyAll(S.Context.list, Opened, Readback, Layouts, Count, FALSE);
        d3d12_test_transition(S.Context.list, Opened, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
        ok(Run(S), "%s: the readback did not finish\n", Name);
        HeapFree(GetProcessHeap(), 0, Data);
        Data = NULL;
        check_hr(Readback->Map(0, NULL, (void **)&Data), S_OK, "%s: map the readback\n", Name);
        if (Data)
        {
            const UINT64 Bad = Mismatches(Data, Layouts, Rows, RowBytes, Count);
            ok(!Bad, "%s: %u bytes differ through the opened resource\n", Name, (UINT)Bad);
            Readback->Unmap(0, NULL);
        }
        Data = NULL;
    }
    if (Data)
        HeapFree(GetProcessHeap(), 0, Data);
    DROP(Staging);
    DROP(Readback);
}

static void TestFromD3D11(SHARED_SETUP &S)
{
    static const struct
    {
        const char *Name;
        D3D11_TEXTURE2D_DESC Desc;
        HRESULT Create;
        UINT Flags;
    } Cases[] =
    {
        { "11 target", { 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, S_OK, 0x21 },
        { "11 wide", { 70, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, S_OK, 0x21 },
        { "11 plain", { 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x8, 0, 0x802 }, S_OK, 0x20 },
        { "11 unbound", { 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x20, 0, 0x802 }, S_OK, 0x21 },
        { "11 unordered", { 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0xa8, 0, 0x802 }, S_OK, 0x25 },
        { "11 mips", { 60, 36, 4, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, S_OK, 0x21 },
        { "11 array", { 60, 36, 1, 3, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, S_OK, 0x21 },
        { "11 integer", { 60, 36, 1, 1, DXGI_FORMAT_R32_UINT, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, S_OK, 0x21 },
        { "11 typeless", { 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_TYPELESS, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, S_OK, 0x21 },
        { "11 compressed", { 64, 64, 1, 1, DXGI_FORMAT_BC1_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x8, 0, 0x802 }, S_OK, 0x20 },
        { "11 planar", { 60, 36, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x8, 0, 0x802 }, S_OK, 0x20 },
        { "11 planar target", { 60, 36, 1, 1, DXGI_FORMAT_NV12, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, S_OK, 0x21 },
        { "11 shared exponent", { 64, 64, 1, 1, DXGI_FORMAT_R9G9B9E5_SHAREDEXP, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x8, 0, 0x802 }, E_INVALIDARG, 0 },
        { "11 depth", { 60, 36, 1, 1, DXGI_FORMAT_D32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x40, 0, 0x802 }, S_OK, 0xa },
        { "11 cube", { 60, 60, 1, 6, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x806 }, E_INVALIDARG, 0 },
        { "11 clamp", { 60, 36, 4, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x882 }, E_INVALIDARG, 0 },
        { "11 multisample", { 60, 36, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 4, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x802 }, E_INVALIDARG, 0 },
        { "11 generated mips", { 60, 36, 4, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, 0x28, 0, 0x803 }, S_OK, 0x21 },
    };
    ID3D11Texture2D *Texture = NULL;
    IDXGIResource1 *Share = NULL;
    ID3D12Resource *Opened = NULL;
    D3D12_HEAP_PROPERTIES Heap;
    D3D12_RESOURCE_DESC Got;
    D3D12_HEAP_FLAGS HeapFlags;
    HANDLE Handle;
    UINT Index;

    if (!S.Device11)
        return;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const D3D11_TEXTURE2D_DESC &Desc = Cases[Index].Desc;

        check_hr(S.Device11->CreateTexture2D(&Desc, NULL, &Texture), Cases[Index].Create, "%s: create\n", Cases[Index].Name);
        if (!Texture)
            continue;
        Handle = NULL;
        check_hr(Texture->QueryInterface(IID_PPV_ARGS(&Share)), S_OK, "%s: IDXGIResource1\n", Cases[Index].Name);
        if (Share)
            check_hr(Share->CreateSharedHandle(NULL, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, NULL, &Handle), S_OK, "%s: share\n",
                     Cases[Index].Name);
        if (Handle)
        {
            check_hr(S.Context.device->OpenSharedHandle(Handle, IID_PPV_ARGS(&Opened)), S_OK, "%s: open\n", Cases[Index].Name);
            CloseHandle(Handle);
        }
        if (Opened)
        {
            Got = Opened->GetDesc();
            ok(Got.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && Got.Width == Desc.Width && Got.Height == Desc.Height &&
               Got.DepthOrArraySize == Desc.ArraySize && Got.MipLevels == Desc.MipLevels && Got.Format == Desc.Format && Got.SampleDesc.Count == 1,
               "%s: opened as %u %ux%ux%u mips %u format %u\n", Cases[Index].Name, Got.Dimension, (UINT)Got.Width, Got.Height, Got.DepthOrArraySize,
               Got.MipLevels, Got.Format);
            ok((UINT)Got.Flags == Cases[Index].Flags, "%s: opened flags %#x, expected %#x\n", Cases[Index].Name, Got.Flags, Cases[Index].Flags);
            ok(Got.Alignment == 65536 && Got.Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN, "%s: opened alignment %u layout %u\n", Cases[Index].Name,
               (UINT)Got.Alignment, Got.Layout);
            memset(&Heap, 0, sizeof(Heap));
            HeapFlags = D3D12_HEAP_FLAG_NONE;
            check_hr(Opened->GetHeapProperties(&Heap, &HeapFlags), S_OK, "%s: heap properties\n", Cases[Index].Name);
            ok(Heap.Type == D3D12_HEAP_TYPE_DEFAULT && Heap.CreationNodeMask == 1 && Heap.VisibleNodeMask == 1, "%s: heap type %u nodes %u %u\n",
               Cases[Index].Name, Heap.Type, Heap.CreationNodeMask, Heap.VisibleNodeMask);
            ok(HeapFlags == D3D12_HEAP_FLAG_SHARED, "%s: heap flags %#x\n", Cases[Index].Name, HeapFlags);
            if (Desc.Format != DXGI_FORMAT_NV12 && !(Desc.BindFlags & D3D11_BIND_DEPTH_STENCIL))
                PixelsFromD3D11(S, Cases[Index].Name, Texture, Opened);
        }
        DROP(Opened);
        DROP(Share);
        DROP(Texture);
    }
}

static void OpenD3D11(SHARED_SETUP &S)
{
    PFN_D3D11_CREATE_DEVICE Create;
    ID3D11Device *Device = NULL;
    IDXGIFactory4 *Factory = NULL;
    IDXGIAdapter *Adapter = NULL;

    Create = (PFN_D3D11_CREATE_DEVICE)GetProcAddress(LoadLibraryW(L"d3d11.dll"), "D3D11CreateDevice");
    check_hr(CreateDXGIFactory1(IID_PPV_ARGS(&Factory)), S_OK, "factory\n");
    if (Factory)
        check_hr(Factory->EnumAdapterByLuid(S.Context.device->GetAdapterLuid(), IID_PPV_ARGS(&Adapter)), S_OK, "adapter\n");
    if (Create && Adapter)
        check_hr(Create(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &S.Context11), S_OK,
                 "Direct3D 11 device\n");
    if (Device)
        check_hr(Device->QueryInterface(IID_PPV_ARGS(&S.Device11)), S_OK, "ID3D11Device1\n");
    DROP(Device);
    DROP(Adapter);
    DROP(Factory);
}

static void TestSwapChainSharing(SHARED_SETUP &S, IDXGISwapChain1 *SwapChain, const char *Kind, UINT Count)
{
    D3D12_HEAP_PROPERTIES Heap = {}, GotHeap = {};
    D3D12_HEAP_FLAGS HeapFlags = D3D12_HEAP_FLAG_NONE, GotFlags = D3D12_HEAP_FLAG_NONE;
    UINT Index;

    for (Index = 0; Index < Count; Index++)
    {
        ID3D12Resource *Buffer = NULL, *Opened = NULL;
        D3D12_RESOURCE_DESC Desc, Got;
        HANDLE Handle = NULL;

        check_hr(SwapChain->GetBuffer(Index, IID_PPV_ARGS(&Buffer)), S_OK, "%s swap chain: buffer %u\n", Kind, Index);
        if (!Buffer)
            continue;
        check_hr(S.Context.device->CreateSharedHandle(Buffer, NULL, GENERIC_ALL, NULL, &Handle), S_OK,
                 "%s swap chain: share buffer %u\n", Kind, Index);
        if (Handle)
        {
            check_hr(S.Context.device->OpenSharedHandle(Handle, IID_PPV_ARGS(&Opened)), S_OK,
                     "%s swap chain: open buffer %u\n", Kind, Index);
            if (Opened)
            {
                Desc = Buffer->GetDesc();
                Got = Opened->GetDesc();
                ok(Got.Dimension == Desc.Dimension && Got.Width == Desc.Width && Got.Height == Desc.Height
                   && Got.Format == Desc.Format && Got.Flags == Desc.Flags,
                   "%s swap chain: opened buffer %u dimension %u, %ux%u, format %u, flags %#x\n", Kind, Index,
                   Got.Dimension, (UINT)Got.Width, Got.Height, Got.Format, Got.Flags);
                check_hr(Buffer->GetHeapProperties(&Heap, &HeapFlags), S_OK, "%s swap chain: buffer %u heap\n", Kind, Index);
                check_hr(Opened->GetHeapProperties(&GotHeap, &GotFlags), S_OK,
                         "%s swap chain: opened buffer %u heap\n", Kind, Index);
                ok(GotHeap.Type == Heap.Type && GotFlags == HeapFlags,
                   "%s swap chain: opened buffer %u heap type %u flags %#x, expected %u and %#x\n",
                   Kind, Index, GotHeap.Type, GotFlags, Heap.Type, HeapFlags);
            }
            CloseHandle(Handle);
        }
        DROP(Opened);
        DROP(Buffer);
    }
}

static void TestSwapChainBuffers(SHARED_SETUP &S)
{
    typedef HRESULT (WINAPI *IS_ENABLED)(BOOL *);
    DXGI_SWAP_CHAIN_DESC1 Chain = {};
    IDXGISwapChain1 *SwapChain = NULL;
    IDXGIFactory2 *Factory = NULL;
    HMODULE Dwm = LoadLibraryW(L"dwmapi.dll");
    IS_ENABLED IsEnabled = Dwm ? reinterpret_cast<IS_ENABLED>(GetProcAddress(Dwm, "DwmIsCompositionEnabled")) : NULL;
    BOOL Enabled = FALSE;
    HWND Window;

    if (!IsEnabled || FAILED(IsEnabled(&Enabled)) || !Enabled)
    {
        skip("Flip swap chains need desktop composition\n");
        if (Dwm) FreeLibrary(Dwm);
        return;
    }
    FreeLibrary(Dwm);
    check_hr(CreateDXGIFactory2(0, IID_PPV_ARGS(&Factory)), S_OK, "swap chain: factory\n");
    if (!Factory)
        return;
    Chain.Width = 64;
    Chain.Height = 48;
    Chain.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Chain.SampleDesc.Count = 1;
    Chain.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Chain.BufferCount = 3;
    Chain.Scaling = DXGI_SCALING_STRETCH;
    Chain.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    check_hr(Factory->CreateSwapChainForComposition(S.Context.queue, &Chain, NULL, &SwapChain), S_OK,
             "composition swap chain: create\n");
    if (SwapChain)
        TestSwapChainSharing(S, SwapChain, "composition", Chain.BufferCount);
    DROP(SwapChain);

    Window = CreateWindowExW(0, L"STATIC", L"shared_shapes", WS_POPUP | WS_VISIBLE, 0, 0, 64, 48, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "swap chain: window %lu\n", GetLastError());
    if (Window)
    {
        check_hr(Factory->CreateSwapChainForHwnd(S.Context.queue, Window, &Chain, NULL, NULL, &SwapChain), S_OK,
                 "window swap chain: create\n");
        if (SwapChain)
            TestSwapChainSharing(S, SwapChain, "window", Chain.BufferCount);
        DROP(SwapChain);
        DestroyWindow(Window);
    }
    DROP(Factory);
}

static void SharedShapes(void *Argument)
{
    SHARED_SETUP S;
    UINT Index;

    (void)Argument;
    for (Index = 0; Index < ARRAYSIZE(Shapes) + 1; Index++)
    {
        memset(&S, 0, sizeof(S));
        if (!d3d12_test_init(&S.Context))
            return;
        OpenD3D11(S);
        if (Index < ARRAYSIZE(Shapes))
            TestShape(S, Shapes[Index]);
        else
        {
            TestHeap(S);
            TestRules(S);
            TestFromD3D11(S);
            TestSharedFormats(S);
            TestOneBitTextures(S);
            TestSwapChainBuffers(S);
        }
        check_hr(S.Context.device->GetDeviceRemovedReason(), S_OK, "%s: device\n", Index < ARRAYSIZE(Shapes) ? Shapes[Index].Name : "heap");
        DROP(S.Device11);
        DROP(S.Context11);
        d3d12_test_destroy(&S.Context);
    }
}

START_TEST(shared_shapes)
{
    d3d12_test_bounded("shared_shapes", SharedShapes, NULL, D3D12_TEST_BUDGET);
}
