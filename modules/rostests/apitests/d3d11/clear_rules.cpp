/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ID3D11DeviceContext1::ClearView on every kind of view
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11_1.h>
#include <math.h>
#include <wine/test.h>
#include "software_adapter.h"

#define SIZE 16u
#define check_hr(Call, Expected, ...) do { HRESULT Hr_ = (Call); ok(Hr_ == (Expected), __VA_ARGS__); \
    if (Hr_ != (Expected)) trace("  returned %#lx\n", Hr_); } while (0)
#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)

struct CLEAR_SETUP
{
    ID3D11Device *Device;
    ID3D11DeviceContext1 *Immediate, *Context;
    BOOL Deferred, Depth;
};

struct CLEAR_VALUE
{
    DXGI_FORMAT Format;
    UINT Bytes;
    BOOL Unordered;
    FLOAT Color[4];
    DWORD Wanted[4];
};

static const FLOAT NotNumber = __builtin_nanf("");

static const CLEAR_VALUE Values[] =
{
    { DXGI_FORMAT_R8G8B8A8_UNORM, 4, TRUE, { 0.2f, 0.4f, 0.6f, 1.0f }, { 0xff996633 } },
    { DXGI_FORMAT_R8G8B8A8_UNORM, 4, TRUE, { -1.0f, 2.0f, 1.0f, 0.0f }, { 0x00ffff00 } },
    { DXGI_FORMAT_R8G8B8A8_SNORM, 4, TRUE, { -1.0f, 1.0f, -5.0f, 0.0f }, { 0x00817f81 } },
    { DXGI_FORMAT_R8G8B8A8_UINT, 4, TRUE, { 1.0f, 2.75f, 255.0f, 300.0f }, { 0xffff0201 } },
    { DXGI_FORMAT_R8G8B8A8_UINT, 4, TRUE, { -3.0f, 0.9f, 1.0e20f, 7.0f }, { 0x07ff0000 } },
    { DXGI_FORMAT_R8G8B8A8_SINT, 4, TRUE, { 1.0f, -2.75f, 500.0f, -500.0f }, { 0x807ffe01 } },
    { DXGI_FORMAT_R16G16B16A16_UINT, 8, TRUE, { 1.0f, 65535.0f, 70000.0f, 4096.5f }, { 0xffff0001, 0x1000ffff } },
    { DXGI_FORMAT_R16G16B16A16_SINT, 8, TRUE, { -1.0f, -40000.0f, 40000.0f, 5.0f }, { 0x8000ffff, 0x00057fff } },
    { DXGI_FORMAT_R16G16B16A16_FLOAT, 8, TRUE, { 1.0f, -2.0f, 0.5f, 100.0f }, { 0xc0003c00, 0x56403800 } },
    { DXGI_FORMAT_R32_UINT, 4, TRUE, { 4294967040.0f, 0.0f, 0.0f, 0.0f }, { 0xffffff00 } },
    { DXGI_FORMAT_R32_UINT, 4, TRUE, { -1.0f, 0.0f, 0.0f, 0.0f }, { 0x00000000 } },
    { DXGI_FORMAT_R32_UINT, 4, TRUE, { 1.0e12f, 0.0f, 0.0f, 0.0f }, { 0xffffffff } },
    { DXGI_FORMAT_R32_UINT, 4, TRUE, { NotNumber, 0.0f, 0.0f, 0.0f }, { 0x00000000 } },
    { DXGI_FORMAT_R32_SINT, 4, TRUE, { -123.9f, 0.0f, 0.0f, 0.0f }, { 0xffffff85 } },
    { DXGI_FORMAT_R32_SINT, 4, TRUE, { 1.0e12f, 0.0f, 0.0f, 0.0f }, { 0x7fffffff } },
    { DXGI_FORMAT_R32_SINT, 4, TRUE, { -1.0e12f, 0.0f, 0.0f, 0.0f }, { 0x80000000 } },
    { DXGI_FORMAT_R32_FLOAT, 4, TRUE, { 1234.5f, 0.0f, 0.0f, 0.0f }, { 0x449a5000 } },
    { DXGI_FORMAT_R32G32B32A32_FLOAT, 16, TRUE, { 1.0f, -2.0f, 3.0f, 0.25f }, { 0x3f800000, 0xc0000000, 0x40400000, 0x3e800000 } },
    { DXGI_FORMAT_R32G32B32A32_UINT, 16, TRUE, { 1.0f, 2.0f, 3.5f, 16777216.0f }, { 1, 2, 3, 0x01000000 } },
    { DXGI_FORMAT_R32G32B32A32_SINT, 16, TRUE, { -1.0f, 2.0f, -3.5f, 16777216.0f }, { 0xffffffff, 2, 0xfffffffd, 0x01000000 } },
    { DXGI_FORMAT_R10G10B10A2_UINT, 4, TRUE, { 1.0f, 1023.0f, 5000.0f, 9.0f }, { 0xfffffc01 } },
    { DXGI_FORMAT_R10G10B10A2_UNORM, 4, TRUE, { 0.0f, 1.0f, 0.0f, 1.0f }, { 0xc00ffc00 } },
    { DXGI_FORMAT_B8G8R8A8_UNORM, 4, FALSE, { 1.0f, 0.0f, 0.2f, 1.0f }, { 0xffff0033 } },
    { DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 4, FALSE, { 0.0f, 1.0f, 0.2122308f, 0.2f }, { 0x337fff00 } },
};

static const D3D11_RECT Inside[] = { { 4, 2, 12, 10 } };
static const D3D11_RECT Several[] = { { 1, 1, 5, 5 }, { 3, 3, 9, 7 }, { 12, 12, 13, 13 } };
static const D3D11_RECT Outside[] = { { -4, -4, 2, 2 }, { 14, 14, 40, 40 }, { 20, 20, 30, 30 }, { -9, 5, -1, 9 } };
static const D3D11_RECT Empty[] = { { 6, 6, 6, 10 }, { 7, 3, 9, 3 } };
static const D3D11_RECT Inverted[] = { { 9, 9, 5, 12 } };
static const D3D11_RECT Mixed[] = { { 9, 9, 5, 12 }, { 1, 1, 3, 3 } };

static const struct RECT_SET
{
    const char *Name;
    const D3D11_RECT *Rects;
    UINT Count;
}
RectSets[] =
{
    { "whole view", NULL, 0 },
    { "one", Inside, ARRAYSIZE(Inside) },
    { "several", Several, ARRAYSIZE(Several) },
    { "partly outside", Outside, ARRAYSIZE(Outside) },
    { "empty", Empty, ARRAYSIZE(Empty) },
    { "inverted", Inverted, ARRAYSIZE(Inverted) },
    { "inverted and valid", Mixed, ARRAYSIZE(Mixed) },
};

static BOOL Covered(const RECT_SET &Set, UINT X, UINT Y)
{
    UINT Index;

    if (!Set.Rects)
        return TRUE;
    for (Index = 0; Index < Set.Count; Index++)
    {
        const D3D11_RECT &Rect = Set.Rects[Index];

        if ((LONG)X >= Rect.left && (LONG)X < Rect.right && (LONG)Y >= Rect.top && (LONG)Y < Rect.bottom)
            return TRUE;
    }
    return FALSE;
}

static void Submit(CLEAR_SETUP &S)
{
    ID3D11CommandList *List = NULL;

    if (!S.Deferred)
        return;
    check_hr(S.Context->FinishCommandList(FALSE, &List), S_OK, "command list\n");
    if (List)
        S.Immediate->ExecuteCommandList(List, FALSE);
    DROP(List);
}

static ID3D11Texture2D *CreateTexture(CLEAR_SETUP &S, DXGI_FORMAT Format, UINT Levels, UINT Slices, UINT Bind)
{
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, Levels, Slices, Format, { 1, 0 }, D3D11_USAGE_DEFAULT, Bind };
    ID3D11Texture2D *Texture = NULL;

    if (!Bind)
    {
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    }
    check_hr(S.Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "format %u: texture, bind %#x\n", Format, Bind);
    return Texture;
}

static void CheckTexture(CLEAR_SETUP &S, ID3D11Texture2D *Texture, DXGI_FORMAT Format, UINT Levels, UINT Slices, UINT Subresource,
                         UINT Bytes, const DWORD *Wanted, const DWORD *Before, const RECT_SET &Set, const char *What, UINT Case)
{
    const UINT Extent = SIZE >> (Subresource % Levels);
    UINT X, Y, WrongInside = 0, WrongOutside = 0;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    ID3D11Texture2D *Staging = CreateTexture(S, Format, Levels, Slices, 0);
    DWORD First[4] = {}, Value[4] = {};

    if (!Staging)
        return;
    S.Immediate->CopyResource(Staging, Texture);
    check_hr(S.Immediate->Map(Staging, Subresource, D3D11_MAP_READ, 0, &Map), S_OK, "format %u: map\n", Format);
    if (!Map.pData)
    {
        Staging->Release();
        return;
    }
    for (Y = 0; Y < Extent; Y++)
    {
        for (X = 0; X < Extent; X++)
        {
            const BYTE *Texel = (const BYTE *)Map.pData + Y * Map.RowPitch + X * Bytes;

            if (Covered(Set, X, Y))
            {
                if (memcmp(Texel, Wanted, Bytes) && !WrongInside++)
                    memcpy(First, Texel, Bytes);
            }
            else if (memcmp(Texel, Before, Bytes))
            {
                WrongOutside++;
            }
        }
    }
    S.Immediate->Unmap(Staging, Subresource);
    Staging->Release();
    memcpy(Value, Wanted, Bytes);
    ok(!WrongInside, "%s %u, format %u, %s, deferred %d, subresource %u: %u wrong texels, first %08lx %08lx %08lx %08lx, wanted %08lx %08lx %08lx %08lx\n",
       What, Case, Format, Set.Name, S.Deferred, Subresource, WrongInside, First[0], First[1], First[2], First[3],
       Value[0], Value[1], Value[2], Value[3]);
    ok(!WrongOutside, "%s %u, format %u, %s, deferred %d, subresource %u: %u texels changed outside\n", What, Case, Format,
       Set.Name, S.Deferred, Subresource, WrongOutside);
}

static void TestColorViews(CLEAR_SETUP &S, BOOL Unordered)
{
    static const DWORD Zero[4] = {};
    const char *What = Unordered ? "unordered view" : "target view";
    UINT Index, Rects;

    for (Index = 0; Index < ARRAYSIZE(Values); Index++)
    {
        const CLEAR_VALUE &Value = Values[Index];

        if (Unordered && !Value.Unordered)
            continue;
        /* Hardware drivers convert colours past 32 bits as their processor does. */
        if (!IsSoftwareDevice(S.Device) && (fabsf(Value.Color[0]) > 4294967296.0f || fabsf(Value.Color[2]) > 4294967296.0f))
            continue;
        for (Rects = 0; Rects < (Index % 6 ? 2u : (UINT)ARRAYSIZE(RectSets)); Rects++)
        {
            static const FLOAT Black[4] = {};
            static const UINT NoBits[4] = {};
            ID3D11Texture2D *Texture = CreateTexture(S, Value.Format, 1, 1, Unordered ? D3D11_BIND_UNORDERED_ACCESS : D3D11_BIND_RENDER_TARGET);
            ID3D11UnorderedAccessView *Access = NULL;
            ID3D11RenderTargetView *Target = NULL;

            if (!Texture)
                continue;
            if (Unordered)
            {
                check_hr(S.Device->CreateUnorderedAccessView(Texture, NULL, &Access), S_OK, "format %u: view\n", Value.Format);
                if (Access)
                    S.Immediate->ClearUnorderedAccessViewUint(Access, NoBits);
            }
            else
            {
                check_hr(S.Device->CreateRenderTargetView(Texture, NULL, &Target), S_OK, "format %u: view\n", Value.Format);
                if (Target)
                    S.Immediate->ClearRenderTargetView(Target, Black);
            }
            if (Access || Target)
            {
                S.Context->ClearView(Unordered ? (ID3D11View *)Access : (ID3D11View *)Target, Value.Color, RectSets[Rects].Rects, RectSets[Rects].Count);
                Submit(S);
                CheckTexture(S, Texture, Value.Format, 1, 1, 0, Value.Bytes, Value.Wanted, Zero, RectSets[Rects], What, Index);
            }
            DROP(Access);
            DROP(Target);
            Texture->Release();
        }
    }
}

static void TestSubresources(CLEAR_SETUP &S)
{
    static const FLOAT Black[4] = {}, Color[4] = { 1.0f, 0.0f, 1.0f, 1.0f };
    static const DWORD Zero[4] = {}, Wanted[4] = { 0xffff00ff };
    static const D3D11_RECT Part[] = { { 1, 2, 6, 5 } };
    static const RECT_SET Whole = { "whole view", NULL, 0 }, Parts = { "part", Part, 1 }, None = { "none", Empty, 1 };
    UINT Unordered, Subresource, Index, Rects;

    for (Unordered = 0; Unordered < 2; Unordered++)
    {
        for (Rects = 0; Rects < 2; Rects++)
        {
            const RECT_SET &Set = Rects ? Parts : Whole;
            ID3D11Texture2D *Texture = CreateTexture(S, DXGI_FORMAT_R8G8B8A8_UNORM, 2, 4, D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS);
            D3D11_UNORDERED_ACCESS_VIEW_DESC AccessDesc = {};
            D3D11_RENDER_TARGET_VIEW_DESC TargetDesc = {};
            ID3D11UnorderedAccessView *Access = NULL;
            ID3D11RenderTargetView *Target = NULL;

            if (!Texture)
                continue;
            for (Index = 0; Index < 2; Index++)
            {
                TargetDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                TargetDesc.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY;
                TargetDesc.Texture2DArray.MipSlice = Index;
                TargetDesc.Texture2DArray.ArraySize = 4;
                check_hr(S.Device->CreateRenderTargetView(Texture, &TargetDesc, &Target), S_OK, "target view of level %u\n", Index);
                if (Target)
                    S.Immediate->ClearRenderTargetView(Target, Black);
                DROP(Target);
            }
            if (Unordered)
            {
                AccessDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
                AccessDesc.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
                AccessDesc.Texture2DArray.MipSlice = 1;
                AccessDesc.Texture2DArray.FirstArraySlice = 1;
                AccessDesc.Texture2DArray.ArraySize = 2;
                check_hr(S.Device->CreateUnorderedAccessView(Texture, &AccessDesc, &Access), S_OK, "unordered view of slices\n");
                if (Access)
                    S.Context->ClearView(Access, Color, Set.Rects, Set.Count);
            }
            else
            {
                TargetDesc.Texture2DArray.MipSlice = 1;
                TargetDesc.Texture2DArray.FirstArraySlice = 1;
                TargetDesc.Texture2DArray.ArraySize = 2;
                check_hr(S.Device->CreateRenderTargetView(Texture, &TargetDesc, &Target), S_OK, "target view of slices\n");
                if (Target)
                    S.Context->ClearView(Target, Color, Set.Rects, Set.Count);
            }
            Submit(S);
            for (Subresource = 0; Subresource < 8; Subresource++)
                CheckTexture(S, Texture, DXGI_FORMAT_R8G8B8A8_UNORM, 2, 4, Subresource, 4, Wanted, Zero,
                             Subresource == 3 || Subresource == 5 ? Set : None, "slices", Unordered);
            DROP(Access);
            DROP(Target);
            Texture->Release();
        }
    }
}

static void TestBuffers(CLEAR_SETUP &S)
{
    static const D3D11_RECT Part[] = { { 2, 0, 6, 1 }, { 9, 0, 10, 1 } }, Tall[] = { { 3, 1, 5, 2 } }, Beyond[] = { { 10, 0, 100, 1 } };
    static const struct { DXGI_FORMAT Format; UINT First, Count, Flags; BOOL Structured; const D3D11_RECT *Rects; UINT RectCount; FLOAT Color; DWORD Wanted, Mask; } Cases[] =
    {
        { DXGI_FORMAT_R32_UINT, 0, 16, 0, FALSE, NULL, 0, 7.0f, 7, 0xffff },
        { DXGI_FORMAT_R32_UINT, 4, 8, 0, FALSE, NULL, 0, 7.0f, 7, 0x0ff0 },
        { DXGI_FORMAT_R32_FLOAT, 0, 16, 0, FALSE, Part, 2, 7.0f, 0x40e00000, 0x023c },
        { DXGI_FORMAT_R32_FLOAT, 4, 8, 0, FALSE, Part, 2, 7.0f, 0x40e00000, 0x03c0 },
        { DXGI_FORMAT_R32_SINT, 0, 16, 0, FALSE, Beyond, 1, -7.0f, 0xfffffff9, 0xfc00 },
        { DXGI_FORMAT_R32_UINT, 0, 16, 0, FALSE, Tall, 1, 7.0f, 7, 0 },
        { DXGI_FORMAT_R32_TYPELESS, 0, 16, D3D11_BUFFER_UAV_FLAG_RAW, FALSE, NULL, 0, 7.0f, 7, 0xffff },
        { DXGI_FORMAT_R32_TYPELESS, 0, 16, D3D11_BUFFER_UAV_FLAG_RAW, FALSE, Part, 2, 7.0f, 7, 0x023c },
        { DXGI_FORMAT_UNKNOWN, 0, 8, 0, TRUE, NULL, 0, 7.0f, 7, 0xffff },
        { DXGI_FORMAT_UNKNOWN, 0, 8, 0, TRUE, Part, 2, 7.0f, 7, 0x023c },
    };
    UINT Index, Element;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const FLOAT Color[4] = { Cases[Index].Color, Cases[Index].Color, Cases[Index].Color, Cases[Index].Color };
        D3D11_BUFFER_DESC Desc = { 64, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS };
        D3D11_UNORDERED_ACCESS_VIEW_DESC ViewDesc = {};
        D3D11_SUBRESOURCE_DATA Initial = {};
        D3D11_MAPPED_SUBRESOURCE Map = {};
        ID3D11Buffer *Buffer = NULL, *Staging = NULL;
        ID3D11UnorderedAccessView *View = NULL;
        DWORD Data[16] = {}, Mask = 0, First = 0;

        Initial.pSysMem = Data;
        if (Cases[Index].Structured)
        {
            Desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
            Desc.StructureByteStride = 8;
        }
        else if (Cases[Index].Flags)
        {
            Desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        }
        check_hr(S.Device->CreateBuffer(&Desc, &Initial, &Buffer), S_OK, "buffer %u\n", Index);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = Desc.MiscFlags = Desc.StructureByteStride = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check_hr(S.Device->CreateBuffer(&Desc, NULL, &Staging), S_OK, "staging buffer %u\n", Index);
        ViewDesc.Format = Cases[Index].Format;
        ViewDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        ViewDesc.Buffer.FirstElement = Cases[Index].First;
        ViewDesc.Buffer.NumElements = Cases[Index].Count;
        ViewDesc.Buffer.Flags = Cases[Index].Flags;
        if (Buffer)
            check_hr(S.Device->CreateUnorderedAccessView(Buffer, &ViewDesc, &View), S_OK, "buffer view %u\n", Index);
        if (View && Staging)
        {
            S.Context->ClearView(View, Color, Cases[Index].Rects, Cases[Index].RectCount);
            Submit(S);
            S.Immediate->CopyResource(Staging, Buffer);
            check_hr(S.Immediate->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "map\n");
            if (Map.pData)
            {
                memcpy(Data, Map.pData, sizeof(Data));
                S.Immediate->Unmap(Staging, 0);
                for (Element = 0; Element < 16; Element++)
                {
                    /* How a buffer without a format takes the colour is not specified: hardware may store the float. */
                    if (Data[Element] == Cases[Index].Wanted || (!IsSoftwareDevice(S.Device) && (Cases[Index].Flags || Cases[Index].Structured) && !memcmp(&Data[Element], &Cases[Index].Color, 4)))
                        Mask |= 1u << Element;
                    else if (Data[Element] && !First)
                        First = Data[Element];
                }
                /* Hardware may count the rectangles of a structured buffer in structures. */
                ok((Mask == Cases[Index].Mask || (Cases[Index].Structured && Cases[Index].Rects && Mask == 0x0ff0 && !IsSoftwareDevice(S.Device))) && !First, "buffer %u, deferred %d: elements %#lx hold the value, wanted %#lx, other value %#lx\n",
                   Index, S.Deferred, Mask, Cases[Index].Mask, First);
            }
        }
        DROP(View);
        DROP(Staging);
        DROP(Buffer);
    }
}

static void TestDepthViews(CLEAR_SETUP &S)
{
    static const struct { DXGI_FORMAT Format; UINT Bytes; FLOAT Color, Second; DWORD Before[2], Wanted[2]; } Cases[] =
    {
        { DXGI_FORMAT_D16_UNORM, 2, 0.5f, 0.75f, { 0x4000 }, { 0x8000 } },
        { DXGI_FORMAT_D16_UNORM, 2, 2.0f, 0.75f, { 0x4000 }, { 0xffff } },
        { DXGI_FORMAT_D16_UNORM, 2, -1.0f, 0.75f, { 0x4000 }, { 0x0000 } },
        { DXGI_FORMAT_D32_FLOAT, 4, 0.5f, 0.75f, { 0x3e800000 }, { 0x3f000000 } },
        { DXGI_FORMAT_D32_FLOAT, 4, 2.0f, 0.75f, { 0x3e800000 }, { 0x40000000 } },
        { DXGI_FORMAT_D32_FLOAT, 4, -1.0f, 0.75f, { 0x3e800000 }, { 0xbf800000 } },
        { DXGI_FORMAT_D24_UNORM_S8_UINT, 4, 0.5f, 3.0f, { 0x55400000 }, { 0x03800000 } },
        { DXGI_FORMAT_D24_UNORM_S8_UINT, 4, 2.0f, 2.25f, { 0x55400000 }, { 0x02ffffff } },
        { DXGI_FORMAT_D24_UNORM_S8_UINT, 4, 0.5f, 300.0f, { 0x55400000 }, { 0xff800000 } },
        { DXGI_FORMAT_D24_UNORM_S8_UINT, 4, 0.5f, -4.0f, { 0x55400000 }, { 0x00800000 } },
        { DXGI_FORMAT_D32_FLOAT_S8X24_UINT, 8, 2.0f, 3.0f, { 0x3e800000, 0x55 }, { 0x40000000, 0x03 } },
    };
    UINT Index, Rects;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const FLOAT Color[4] = { Cases[Index].Color, Cases[Index].Second, 0.75f, 0.75f };

        for (Rects = 0; Rects < ARRAYSIZE(RectSets); Rects++)
        {
            ID3D11Texture2D *Texture = CreateTexture(S, Cases[Index].Format, 1, 1, D3D11_BIND_DEPTH_STENCIL);
            ID3D11DepthStencilView *View = NULL;

            if (!Texture)
                continue;
            check_hr(S.Device->CreateDepthStencilView(Texture, NULL, &View), S_OK, "format %u: depth view\n", Cases[Index].Format);
            if (View)
            {
                S.Immediate->ClearDepthStencilView(View, D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 0.25f, 0x55);
                S.Context->ClearView(View, Color, RectSets[Rects].Rects, RectSets[Rects].Count);
                Submit(S);
                CheckTexture(S, Texture, Cases[Index].Format, 1, 1, 0, Cases[Index].Bytes,
                             S.Depth ? Cases[Index].Wanted : Cases[Index].Before, Cases[Index].Before, RectSets[Rects], "depth view", Index);
                View->Release();
            }
            Texture->Release();
        }
    }
}

static void TestSmallColors(CLEAR_SETUP &S)
{
    static const char *const Names[] = { "ClearView of a target", "ClearView of an unordered view", "ClearRenderTargetView", "ClearUnorderedAccessViewFloat" };
    static const DWORD Small[4] = { 0x000116c2, 0x800116c2, 0x007fffff, 0x00800000 }, Wanted[4] = { 0, 0x80000000, 0, 0x00800000 };
    static const DWORD Before[4] = { 0x3f800000, 0x3f800000, 0x3f800000, 0x3f800000 };
    static const FLOAT One[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    FLOAT Color[4];
    UINT Way;

    memcpy(Color, Small, sizeof(Color));
    for (Way = 0; Way < ARRAYSIZE(Names); Way++)
    {
        ID3D11Texture2D *Texture = CreateTexture(S, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 1, D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS);
        ID3D11UnorderedAccessView *Access = NULL;
        ID3D11RenderTargetView *Target = NULL;

        if (!Texture)
            continue;
        check_hr(S.Device->CreateRenderTargetView(Texture, NULL, &Target), S_OK, "target view\n");
        check_hr(S.Device->CreateUnorderedAccessView(Texture, NULL, &Access), S_OK, "unordered view\n");
        if (Target && Access)
        {
            S.Immediate->ClearRenderTargetView(Target, One);
            if (Way == 0)
                S.Context->ClearView(Target, Color, NULL, 0);
            else if (Way == 1)
                S.Context->ClearView(Access, Color, NULL, 0);
            else if (Way == 2)
                S.Context->ClearRenderTargetView(Target, Color);
            else
                S.Context->ClearUnorderedAccessViewFloat(Access, Color);
            Submit(S);
            CheckTexture(S, Texture, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 1, 0, 16, Wanted, Before, RectSets[0], Names[Way], Way);
        }
        DROP(Access);
        DROP(Target);
        Texture->Release();
    }
}

START_TEST(clear_rules)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
    D3D11_FEATURE_DATA_D3D11_OPTIONS1 Options1 = {};
    D3D11_FEATURE_DATA_D3D11_OPTIONS Options = {};
    ID3D11DeviceContext *Context = NULL, *Deferred = NULL;
    ID3D11DeviceContext1 *Deferred1 = NULL;
    CLEAR_SETUP S = {};
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION, &S.Device, NULL, &Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION, &S.Device, NULL, &Context);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    Context->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&S.Immediate);
    S.Device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &Options, sizeof(Options));
    S.Device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS1, &Options1, sizeof(Options1));
    S.Device->CreateDeferredContext(0, &Deferred);
    if (Deferred)
        Deferred->QueryInterface(__uuidof(ID3D11DeviceContext1), (void **)&Deferred1);
    if (!S.Immediate || !Deferred1 || !Options.ClearView)
    {
        skip("the device does not offer ClearView\n");
    }
    else
    {
        /* A driver may report a higher tier without the bit of tier 1, which stands for this capability. */
        ok(!Options1.ClearViewAlsoSupportsDepthOnlyFormats || Options1.TiledResourcesTier != D3D11_TILED_RESOURCES_NOT_SUPPORTED,
           "ClearView on depth formats %d with tiled resources tier %d\n", Options1.ClearViewAlsoSupportsDepthOnlyFormats, Options1.TiledResourcesTier);
        S.Depth = Options1.ClearViewAlsoSupportsDepthOnlyFormats;
        for (S.Deferred = FALSE; S.Deferred <= TRUE; S.Deferred++)
        {
            S.Context = S.Deferred ? Deferred1 : S.Immediate;
            TestColorViews(S, FALSE);
            TestColorViews(S, TRUE);
            TestSubresources(S);
            TestBuffers(S);
            TestDepthViews(S);
            TestSmallColors(S);
        }
        ok(S.Device->GetDeviceRemovedReason() == S_OK, "device removed\n");
    }
    DROP(Deferred1);
    DROP(Deferred);
    DROP(S.Immediate);
    DROP(Context);
    DROP(S.Device);
}
