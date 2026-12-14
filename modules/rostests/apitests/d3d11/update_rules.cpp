/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for updates, copies, maps and discards of parts of a resource
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11_1.h>
#include <wine/test.h>

#define BYTES 240u
#define SIZE 16u
#define check_hr(Call, Expected, ...) do { HRESULT Hr_ = (Call); ok(Hr_ == (Expected), __VA_ARGS__); \
    if (Hr_ != (Expected)) trace("  returned %#lx\n", Hr_); } while (0)
#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define NOOVER D3D11_COPY_NO_OVERWRITE
#define DISCARD D3D11_COPY_DISCARD

struct RULES_SETUP
{
    D3D_FEATURE_LEVEL Level;
    BOOL Deferred, Emulated;
    ID3D11Device1 *Device;
    ID3D11DeviceContext1 *Immediate, *Context;
};

enum BUFFER_KIND { Constant, Vertex, Structured };
enum RESULT_KIND { Nothing, Region, Everything };

static void Submit(RULES_SETUP &S, const char *What, UINT Index, HRESULT Wanted = S_OK)
{
    ID3D11CommandList *List = NULL;

    if (!S.Deferred)
        return;
    check_hr(S.Context->FinishCommandList(FALSE, &List), Wanted, "level %#x: list of %s %u\n", S.Level, What, Index);
    if (List)
        S.Immediate->ExecuteCommandList(List, FALSE);
    DROP(List);
}

static ID3D11Buffer *CreateBuffer(RULES_SETUP &S, D3D11_USAGE Usage, UINT Bind, UINT Misc, UINT Stride)
{
    D3D11_BUFFER_DESC Desc = { BYTES, Usage, Bind, 0, Misc, Stride };
    D3D11_SUBRESOURCE_DATA Initial = {};
    ID3D11Buffer *Buffer = NULL;
    BYTE Data[BYTES];
    UINT Index;

    for (Index = 0; Index < BYTES; Index++)
        Data[Index] = (BYTE)Index;
    Initial.pSysMem = Data;
    Desc.CPUAccessFlags = Usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : Usage == D3D11_USAGE_STAGING ? D3D11_CPU_ACCESS_READ : 0;
    check_hr(S.Device->CreateBuffer(&Desc, &Initial, &Buffer), S_OK, "level %#x: usage %u, bind %#x, misc %#x\n", S.Level, Usage, Bind, Misc);
    return Buffer;
}

static BOOL ReadBuffer(RULES_SETUP &S, ID3D11Buffer *Buffer, BYTE *Data)
{
    D3D11_MAPPED_SUBRESOURCE Map = {};
    ID3D11Buffer *Staging = CreateBuffer(S, D3D11_USAGE_STAGING, 0, 0, 0);

    if (!Staging)
        return FALSE;
    S.Immediate->CopyResource(Staging, Buffer);
    check_hr(S.Immediate->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "map\n");
    if (Map.pData)
    {
        memcpy(Data, Map.pData, BYTES);
        S.Immediate->Unmap(Staging, 0);
    }
    Staging->Release();
    return Map.pData != NULL;
}

static UINT Wrong(const BYTE *Data, const BYTE *Wanted, UINT First, UINT Last)
{
    UINT Count = 0;

    for (; First < Last; First++)
        Count += Data[First] != Wanted[First];
    return Count;
}

static void TestUpdates(RULES_SETUP &S)
{
    static const struct { BUFFER_KIND Kind; BOOL Method1; UINT Flags; BOOL Box; UINT Left, Right; RESULT_KIND Result; } Cases[] =
    {
        { Constant, FALSE, 0, FALSE, 0, 0, Everything },
        { Constant, FALSE, 0, TRUE, 16, 48, Nothing },
        { Constant, FALSE, 0, TRUE, 0, BYTES, Nothing },
        { Constant, TRUE, 0, FALSE, 0, 0, Everything },
        { Constant, TRUE, 0, TRUE, 16, 48, Nothing },
        { Constant, TRUE, NOOVER, FALSE, 0, 0, Everything },
        { Constant, TRUE, NOOVER, TRUE, 16, 48, Region },
        { Constant, TRUE, NOOVER, TRUE, 224, 240, Region },
        { Constant, TRUE, NOOVER, TRUE, 4, 20, Nothing },
        { Constant, TRUE, NOOVER, TRUE, 16, 40, Nothing },
        { Constant, TRUE, NOOVER, TRUE, 8, 32, Nothing },
        { Constant, TRUE, NOOVER, TRUE, 32, 32, Nothing },
        { Constant, TRUE, NOOVER, TRUE, 48, 32, Nothing },
        { Constant, TRUE, DISCARD, FALSE, 0, 0, Everything },
        { Constant, TRUE, DISCARD, TRUE, 16, 48, Region },
        { Constant, TRUE, DISCARD, TRUE, 4, 20, Nothing },
        { Constant, TRUE, NOOVER | DISCARD, FALSE, 0, 0, Nothing },
        { Constant, TRUE, 4, FALSE, 0, 0, Nothing },
        { Constant, TRUE, 8, FALSE, 0, 0, Nothing },
        { Vertex, FALSE, 0, FALSE, 0, 0, Everything },
        { Vertex, FALSE, 0, TRUE, 5, 22, Region },
        { Vertex, TRUE, 0, TRUE, 5, 22, Region },
        { Vertex, TRUE, NOOVER, TRUE, 5, 22, Region },
        { Vertex, TRUE, DISCARD, TRUE, 5, 22, Region },
        { Vertex, TRUE, DISCARD, FALSE, 0, 0, Everything },
        { Vertex, TRUE, NOOVER | DISCARD, TRUE, 5, 22, Nothing },
        { Vertex, TRUE, 4, TRUE, 5, 22, Nothing },
        { Structured, FALSE, 0, TRUE, 12, 36, Region },
        { Structured, FALSE, 0, TRUE, 4, 24, Nothing },
        { Structured, FALSE, 0, TRUE, 12, 16, Nothing },
        { Structured, TRUE, NOOVER, TRUE, 12, 36, Region },
        { Structured, TRUE, NOOVER, TRUE, 8, 24, Nothing },
    };
    BYTE Source[BYTES * 2], Before[BYTES], After[BYTES], Data[BYTES];
    UINT Index, Byte;

    for (Byte = 0; Byte < BYTES * 2; Byte++)
        Source[Byte] = (BYTE)(255 - Byte / 2);
    for (Byte = 0; Byte < BYTES; Byte++)
        Before[Byte] = (BYTE)Byte;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const D3D11_BOX Box = { Cases[Index].Left, 0, 0, Cases[Index].Right, 1, 1 };
        const BOOL Discards = Cases[Index].Flags == DISCARD && Cases[Index].Result == Region;
        const UINT First = Cases[Index].Result == Region ? Cases[Index].Left : 0;
        const UINT Last = Cases[Index].Result == Region ? Cases[Index].Right : BYTES;
        /* A command list the runtime emulates reads the data of UpdateSubresource at the offset of the box. */
        const UINT Skip = S.Deferred && S.Emulated && !Cases[Index].Method1 ? First : 0;
        ID3D11Buffer *Buffer;

        if ((Cases[Index].Kind == Structured && S.Level < D3D_FEATURE_LEVEL_11_0) || (S.Deferred && Cases[Index].Left > Cases[Index].Right))
            continue;
        Buffer = CreateBuffer(S, D3D11_USAGE_DEFAULT, Cases[Index].Kind == Constant ? D3D11_BIND_CONSTANT_BUFFER : Cases[Index].Kind == Vertex
                              ? D3D11_BIND_VERTEX_BUFFER : D3D11_BIND_SHADER_RESOURCE,
                              Cases[Index].Kind == Structured ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : 0, Cases[Index].Kind == Structured ? 12 : 0);
        if (!Buffer)
            continue;
        memcpy(After, Before, BYTES);
        if (Cases[Index].Result != Nothing)
            memcpy(After + First, Source + Skip, Last - First);
        if (Cases[Index].Method1)
            S.Context->UpdateSubresource1(Buffer, 0, Cases[Index].Box ? &Box : NULL, Source, 0, 0, Cases[Index].Flags);
        else
            S.Context->UpdateSubresource(Buffer, 0, Cases[Index].Box ? &Box : NULL, Source, 0, 0);
        Submit(S, "update", Index);
        if (ReadBuffer(S, Buffer, Data))
        {
            ok(!Wrong(Data, After, First, Last), "level %#x, deferred %d, update %u: %u of %u bytes differ, first %#x\n", S.Level, S.Deferred, Index,
               Wrong(Data, After, First, Last), Last - First, Data[First]);
            if (!Discards)
                ok(!Wrong(Data, After, 0, BYTES), "level %#x, deferred %d, update %u: %u bytes differ\n", S.Level, S.Deferred, Index,
                   Wrong(Data, After, 0, BYTES));
        }
        DROP(Buffer);
    }
}

static void TestBufferCopies(RULES_SETUP &S)
{
    static const struct { UINT Bind; BOOL Method1; UINT Flags, X, Left, Right; BOOL Copies; } Cases[] =
    {
        { D3D11_BIND_VERTEX_BUFFER, FALSE, 0, 32, 0, 128, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, FALSE, 0, 0, 32, 160, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, FALSE, 0, 1, 0, 239, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, FALSE, 0, 0, 1, 240, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, FALSE, 0, 160, 0, 64, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, FALSE, 0, 8, 8, 64, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, TRUE, 0, 32, 0, 128, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, TRUE, NOOVER, 32, 0, 128, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, TRUE, NOOVER | DISCARD, 32, 0, 128, FALSE },
        { D3D11_BIND_VERTEX_BUFFER, TRUE, 4, 32, 0, 128, TRUE },
        { D3D11_BIND_VERTEX_BUFFER, TRUE, 8, 32, 0, 128, FALSE },
        { D3D11_BIND_CONSTANT_BUFFER, FALSE, 0, 32, 0, 128, TRUE },
        { D3D11_BIND_CONSTANT_BUFFER, FALSE, 0, 4, 8, 28, TRUE },
        { D3D11_BIND_CONSTANT_BUFFER, TRUE, NOOVER, 4, 8, 28, TRUE },
    };
    BYTE Wanted[BYTES], Data[BYTES];
    UINT Index, Byte;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const D3D11_BOX Box = { Cases[Index].Left, 0, 0, Cases[Index].Right, 1, 1 };
        ID3D11Buffer *Buffer = CreateBuffer(S, D3D11_USAGE_DEFAULT, Cases[Index].Bind, 0, 0);

        if (!Buffer)
            continue;
        for (Byte = 0; Byte < BYTES; Byte++)
            Wanted[Byte] = (BYTE)Byte;
        for (Byte = Cases[Index].Left; Cases[Index].Copies && Byte < Cases[Index].Right; Byte++)
            Wanted[Cases[Index].X + Byte - Cases[Index].Left] = (BYTE)Byte;
        if (Cases[Index].Method1)
            S.Context->CopySubresourceRegion1(Buffer, 0, Cases[Index].X, 0, 0, Buffer, 0, &Box, Cases[Index].Flags);
        else
            S.Context->CopySubresourceRegion(Buffer, 0, Cases[Index].X, 0, 0, Buffer, 0, &Box);
        Submit(S, "buffer copy", Index);
        if (ReadBuffer(S, Buffer, Data))
            ok(!Wrong(Data, Wanted, 0, BYTES), "level %#x, deferred %d, buffer copy %u: %u bytes differ\n", S.Level, S.Deferred, Index,
               Wrong(Data, Wanted, 0, BYTES));
        DROP(Buffer);
    }
}

static void TestTextureCopies(RULES_SETUP &S)
{
    static const struct { UINT Source, X, Y; D3D11_BOX Box; } Cases[] =
    {
        { 0, 4, 4, { 0, 0, 0, 12, 12, 1 } }, { 0, 0, 0, { 4, 4, 0, 16, 16, 1 } }, { 0, 1, 0, { 0, 0, 0, 15, 16, 1 } },
        { 0, 0, 1, { 0, 0, 0, 16, 15, 1 } }, { 0, 0, 0, { 0, 1, 0, 16, 16, 1 } }, { 0, 4, 0, { 0, 4, 0, 12, 16, 1 } },
        { 0, 8, 8, { 0, 0, 0, 8, 8, 1 } }, { 1, 2, 3, { 0, 0, 0, 8, 8, 1 } },
    };
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 2, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE };
    D3D11_TEXTURE2D_DESC StagingDesc = { SIZE, SIZE, 2, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1 }, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    UINT First[SIZE * SIZE], Second[SIZE * SIZE / 4], Wanted[SIZE * SIZE], Index, X, Y;
    D3D11_SUBRESOURCE_DATA Initial[2] = { { First, SIZE * 4 }, { Second, SIZE * 2 } };

    for (Index = 0; Index < SIZE * SIZE; Index++)
        First[Index] = 0x01000000 + Index;
    for (Index = 0; Index < SIZE * SIZE / 4; Index++)
        Second[Index] = 0x02000000 + Index;
    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const D3D11_BOX &Box = Cases[Index].Box;
        ID3D11Texture2D *Texture = NULL, *Staging = NULL;
        D3D11_MAPPED_SUBRESOURCE Map = {};
        UINT Differ = 0;

        check_hr(S.Device->CreateTexture2D(&Desc, Initial, &Texture), S_OK, "texture\n");
        check_hr(S.Device->CreateTexture2D(&StagingDesc, NULL, &Staging), S_OK, "staging texture\n");
        if (Texture && Staging)
        {
            memcpy(Wanted, First, sizeof(Wanted));
            for (Y = Box.top; Y < Box.bottom; Y++)
                for (X = Box.left; X < Box.right; X++)
                    Wanted[(Cases[Index].Y + Y - Box.top) * SIZE + Cases[Index].X + X - Box.left] =
                        Cases[Index].Source ? Second[Y * SIZE / 2 + X] : First[Y * SIZE + X];
            S.Context->CopySubresourceRegion(Texture, 0, Cases[Index].X, Cases[Index].Y, 0, Texture, Cases[Index].Source, &Box);
            Submit(S, "texture copy", Index);
            S.Immediate->CopyResource(Staging, Texture);
            check_hr(S.Immediate->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "map\n");
            if (Map.pData)
            {
                for (Y = 0; Y < SIZE; Y++)
                    for (X = 0; X < SIZE; X++)
                        Differ += ((const UINT *)((const BYTE *)Map.pData + Y * Map.RowPitch))[X] != Wanted[Y * SIZE + X];
                S.Immediate->Unmap(Staging, 0);
                ok(!Differ, "level %#x, deferred %d, texture copy %u: %u pixels differ\n", S.Level, S.Deferred, Index, Differ);
            }
        }
        DROP(Staging);
        DROP(Texture);
    }
}

static void TestMaps(RULES_SETUP &S)
{
    static const UINT Binds[] = { D3D11_BIND_CONSTANT_BUFFER, D3D11_BIND_VERTEX_BUFFER, D3D11_BIND_SHADER_RESOURCE,
                                  D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_VERTEX_BUFFER };
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1 }, D3D11_USAGE_DYNAMIC, D3D11_BIND_SHADER_RESOURCE,
                                  D3D11_CPU_ACCESS_WRITE };
    ID3D11Texture2D *Texture = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    BYTE Wanted[BYTES], Data[BYTES];
    UINT Index, Byte;

    for (Index = 0; Index < ARRAYSIZE(Binds); Index++)
    {
        ID3D11Buffer *Buffer;

        if ((Binds[Index] & D3D11_BIND_SHADER_RESOURCE) && S.Level < D3D_FEATURE_LEVEL_10_0)
            continue;
        if (!(Buffer = CreateBuffer(S, D3D11_USAGE_DYNAMIC, Binds[Index], 0, 0)))
            continue;
        for (Byte = 0; Byte < BYTES; Byte++)
            Wanted[Byte] = (BYTE)Byte;
        Map.pData = NULL;
        check_hr(S.Context->Map(Buffer, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &Map), S.Deferred ? D3D11_ERROR_DEFERRED_CONTEXT_MAP_WITHOUT_INITIAL_DISCARD
                 : S_OK, "level %#x, deferred %d, bind %#x: first map\n", S.Level, S.Deferred, Binds[Index]);
        if (Map.pData)
        {
            memset((BYTE *)Map.pData + 32, 0xa1, 16);
            memset(Wanted + 32, 0xa1, 16);
            S.Context->Unmap(Buffer, 0);
        }
        Map.pData = NULL;
        check_hr(S.Context->Map(Buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &Map), S_OK, "level %#x, deferred %d, bind %#x: discard\n", S.Level, S.Deferred,
                 Binds[Index]);
        if (Map.pData)
        {
            memset(Map.pData, 0xb2, BYTES);
            memset(Wanted, 0xb2, BYTES);
            S.Context->Unmap(Buffer, 0);
        }
        Map.pData = NULL;
        check_hr(S.Context->Map(Buffer, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &Map), S_OK, "level %#x, deferred %d, bind %#x: later map\n", S.Level,
                 S.Deferred, Binds[Index]);
        if (Map.pData)
        {
            memset((BYTE *)Map.pData + 64, 0xc3, 20);
            memset(Wanted + 64, 0xc3, 20);
            S.Context->Unmap(Buffer, 0);
        }
        Submit(S, "map", Index);
        if (ReadBuffer(S, Buffer, Data))
            ok(!Wrong(Data, Wanted, 0, BYTES), "level %#x, deferred %d, bind %#x: %u bytes differ\n", S.Level, S.Deferred, Binds[Index],
               Wrong(Data, Wanted, 0, BYTES));
        DROP(Buffer);
    }
    check_hr(S.Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "dynamic texture\n");
    if (Texture)
    {
        check_hr(S.Context->Map(Texture, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &Map), S.Deferred ? D3D11_ERROR_DEFERRED_CONTEXT_MAP_WITHOUT_INITIAL_DISCARD
                 : E_INVALIDARG, "level %#x, deferred %d: texture\n", S.Level, S.Deferred);
        Map.pData = NULL;
        check_hr(S.Context->Map(Texture, 0, D3D11_MAP_WRITE_DISCARD, 0, &Map), S_OK, "level %#x, deferred %d: discard texture\n", S.Level, S.Deferred);
        if (Map.pData)
            S.Context->Unmap(Texture, 0);
        check_hr(S.Context->Map(Texture, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &Map), S.Deferred ? D3D11_ERROR_DEFERRED_CONTEXT_MAP_WITHOUT_INITIAL_DISCARD
                 : E_INVALIDARG, "level %#x, deferred %d: texture again\n", S.Level, S.Deferred);
        Submit(S, "texture map", 0);
    }
    DROP(Texture);
}

static void TestTextureUpdates(RULES_SETUP &S)
{
    static const struct { DXGI_FORMAT Format; UINT Edge, Block; D3D11_BOX Box; } Cases[] =
    {
        { DXGI_FORMAT_R8G8B8A8_UNORM, 1, 4, { 0, 0, 0, SIZE, SIZE, 1 } }, { DXGI_FORMAT_R8G8B8A8_UNORM, 1, 4, { 3, 2, 0, 9, 7, 1 } },
        { DXGI_FORMAT_R16_UNORM, 1, 2, { 1, 0, 0, 4, 3, 1 } }, { DXGI_FORMAT_BC1_UNORM, 4, 8, { 4, 8, 0, 12, 16, 1 } },
    };
    const UINT Pitch = 80;
    static BYTE Source[80 * 80];
    UINT Index, Method, X, Y;

    for (Index = 0; Index < sizeof(Source); Index++)
        Source[Index] = (BYTE)(Index * 7 + Index / 251);
    for (Index = 0; Index < ARRAYSIZE(Cases) * 2; Index++)
    {
        const UINT Edge = Cases[Index / 2].Edge, Block = Cases[Index / 2].Block;
        const D3D11_BOX &Box = Cases[Index / 2].Box;
        D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, Cases[Index / 2].Format, { 1 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE };
        ID3D11Texture2D *Texture = NULL, *Staging = NULL;
        D3D11_MAPPED_SUBRESOURCE Map = {};
        static const BYTE Zero[SIZE * SIZE * 4] = {};
        D3D11_SUBRESOURCE_DATA Initial = { Zero, SIZE * 4 };
        UINT Differ = 0, Skip = 0;

        Method = Index & 1;
        if (S.Level < D3D_FEATURE_LEVEL_10_0 && Desc.Format == DXGI_FORMAT_R16_UNORM)
            continue;
        if (S.Deferred && S.Emulated && !Method)
            Skip = Box.top / Edge * Pitch + Box.left / Edge * Block;
        check_hr(S.Device->CreateTexture2D(&Desc, &Initial, &Texture), S_OK, "level %#x: format %u\n", S.Level, Desc.Format);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check_hr(S.Device->CreateTexture2D(&Desc, NULL, &Staging), S_OK, "level %#x: staging format %u\n", S.Level, Desc.Format);
        if (Texture && Staging)
        {
            if (Method)
                S.Context->UpdateSubresource1(Texture, 0, &Box, Source, Pitch, 0, 0);
            else
                S.Context->UpdateSubresource(Texture, 0, &Box, Source, Pitch, 0);
            Submit(S, "texture update", Index);
            S.Immediate->CopyResource(Staging, Texture);
            check_hr(S.Immediate->Map(Staging, 0, D3D11_MAP_READ, 0, &Map), S_OK, "map\n");
        }
        if (Map.pData)
        {
            for (Y = 0; Y < SIZE / Edge; Y++)
            {
                for (X = 0; X < SIZE / Edge * Block; X++)
                {
                    const BOOL Inside = Y >= Box.top / Edge && Y < Box.bottom / Edge && X >= Box.left / Edge * Block && X < Box.right / Edge * Block;
                    const UINT From = Inside ? Skip + (Y - Box.top / Edge) * Pitch + X - Box.left / Edge * Block : 0;

                    Differ += ((const BYTE *)Map.pData)[Y * Map.RowPitch + X] != (Inside ? Source[From] : 0);
                }
            }
            S.Immediate->Unmap(Staging, 0);
            ok(!Differ, "level %#x, deferred %d, texture update %u: %u bytes differ\n", S.Level, S.Deferred, Index, Differ);
        }
        DROP(Staging);
        DROP(Texture);
    }
}

static UINT ReadPixel(RULES_SETUP &S, ID3D11Texture2D *Texture, UINT Mip, UINT X, UINT Y)
{
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 2, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1 }, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    D3D11_MAPPED_SUBRESOURCE Map = {};
    ID3D11Texture2D *Staging = NULL;
    UINT Pixel = 0xdeadbeef;

    check_hr(S.Device->CreateTexture2D(&Desc, NULL, &Staging), S_OK, "staging texture\n");
    if (!Staging)
        return Pixel;
    S.Immediate->CopyResource(Staging, Texture);
    check_hr(S.Immediate->Map(Staging, Mip, D3D11_MAP_READ, 0, &Map), S_OK, "map\n");
    if (Map.pData)
    {
        Pixel = ((const UINT *)((const BYTE *)Map.pData + Y * Map.RowPitch))[X];
        S.Immediate->Unmap(Staging, Mip);
    }
    Staging->Release();
    return Pixel;
}

static void TestDiscards(RULES_SETUP &S)
{
    static const FLOAT Red[4] = { 1, 0, 0, 1 }, Green[4] = { 0, 1, 0, 1 };
    const UINT RedPixel = 0xff0000ff, GreenPixel = 0xff00ff00;
    const D3D11_RECT Rect = { 4, 4, 8, 8 };
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 2, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1 }, D3D11_USAGE_DEFAULT,
                                  D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE };
    D3D11_RENDER_TARGET_VIEW_DESC ViewDesc = { DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_RTV_DIMENSION_TEXTURE2D };
    ID3D11RenderTargetView *Views[2] = {};
    ID3D11ShaderResourceView *Resource = NULL;
    ID3D11Texture2D *Texture = NULL;
    ID3D11Buffer *Buffer;
    BYTE Wanted[BYTES], Data[BYTES];
    UINT Index;

    if (S.Level < D3D_FEATURE_LEVEL_10_0)
        return;
    check_hr(S.Device->CreateTexture2D(&Desc, NULL, &Texture), S_OK, "target\n");
    if (!Texture)
        return;
    for (Index = 0; Index < 2; Index++)
    {
        ViewDesc.Texture2D.MipSlice = Index;
        check_hr(S.Device->CreateRenderTargetView(Texture, &ViewDesc, &Views[Index]), S_OK, "target view %u\n", Index);
    }
    check_hr(S.Device->CreateShaderResourceView(Texture, NULL, &Resource), S_OK, "resource view\n");
    if (Views[0] && Views[1] && Resource)
    {
        S.Context->ClearRenderTargetView(Views[0], Red);
        S.Context->ClearRenderTargetView(Views[1], Green);
        S.Context->DiscardView(NULL);
        S.Context->DiscardView1(Views[0], NULL, 1);
        S.Context->DiscardView1(Resource, &Rect, 1);
        Submit(S, "discard", 0);
        ok(ReadPixel(S, Texture, 0, 5, 5) == RedPixel, "level %#x, deferred %d: an invalid discard was taken\n", S.Level, S.Deferred);
        S.Context->DiscardView1(Views[0], &Rect, 1);
        Submit(S, "discard", 1);
        ok(ReadPixel(S, Texture, 0, 3, 4) == RedPixel && ReadPixel(S, Texture, 0, 8, 7) == RedPixel && ReadPixel(S, Texture, 1, 5, 5) == GreenPixel,
           "level %#x, deferred %d: a discard reached past its rectangle\n", S.Level, S.Deferred);
        S.Context->DiscardView(Views[0]);
        Submit(S, "discard", 2);
        ok(ReadPixel(S, Texture, 1, 5, 5) == GreenPixel, "level %#x, deferred %d: a discard reached another mip\n", S.Level, S.Deferred);
        S.Context->DiscardResource(Texture);
        S.Context->ClearRenderTargetView(Views[0], Green);
        S.Context->ClearRenderTargetView(Views[1], Red);
        Submit(S, "discard", 3);
        ok(ReadPixel(S, Texture, 0, 5, 5) == GreenPixel && ReadPixel(S, Texture, 1, 5, 5) == RedPixel,
           "level %#x, deferred %d: clears after a discard are lost\n", S.Level, S.Deferred);
    }
    DROP(Resource);
    DROP(Views[1]);
    DROP(Views[0]);
    DROP(Texture);

    for (Index = 0; Index < BYTES; Index++)
        Wanted[Index] = (BYTE)Index;
    if ((Buffer = CreateBuffer(S, D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0)))
    {
        S.Context->DiscardResource(Buffer);
        Submit(S, "discard", 4);
        if (ReadBuffer(S, Buffer, Data))
            ok(!Wrong(Data, Wanted, 0, BYTES), "level %#x, deferred %d: an immutable buffer was discarded\n", S.Level, S.Deferred);
        DROP(Buffer);
    }
}

START_TEST(update_rules)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_1 };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Levels); Index++)
    {
        RULES_SETUP S = { Levels[Index] };
        D3D11_FEATURE_DATA_THREADING Threading = {};
        ID3D11DeviceContext1 *Deferred = NULL;
        ID3D11DeviceContext *Context = NULL;
        ID3D11Device *Device = NULL;

        check_hr(D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Levels[Index], 1, D3D11_SDK_VERSION, &Device, NULL, &Context), S_OK,
                 "level %#x\n", Levels[Index]);
        if (!Device)
            continue;
        check_hr(Device->QueryInterface(IID_PPV_ARGS(&S.Device)), S_OK, "ID3D11Device1\n");
        check_hr(Context->QueryInterface(IID_PPV_ARGS(&S.Immediate)), S_OK, "ID3D11DeviceContext1\n");
        check_hr(Device->CheckFeatureSupport(D3D11_FEATURE_THREADING, &Threading, sizeof(Threading)), S_OK, "threading\n");
        S.Emulated = !Threading.DriverCommandLists;
        if (S.Device)
            check_hr(S.Device->CreateDeferredContext1(0, &Deferred), S_OK, "deferred context\n");
        for (S.Deferred = FALSE; S.Device && S.Immediate && Deferred && S.Deferred <= TRUE; S.Deferred++)
        {
            S.Context = S.Deferred ? Deferred : S.Immediate;
            TestUpdates(S);
            TestTextureUpdates(S);
            TestBufferCopies(S);
            TestTextureCopies(S);
            TestMaps(S);
            TestDiscards(S);
        }
        DROP(Deferred);
        DROP(S.Immediate);
        DROP(S.Device);
        DROP(Context);
        DROP(Device);
    }
}
