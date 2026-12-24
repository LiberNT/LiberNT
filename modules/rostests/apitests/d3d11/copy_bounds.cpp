/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for texture copies and updates that do not fit the subresource
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <d3d11.h>
#include <wine/test.h>

#define EDGE 64u
#define LEVELS 7u
#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)

enum OPERATION { Copy, Update };

struct BOUNDS_CASE
{
    const char *Name;
    OPERATION Operation;
    DXGI_FORMAT Destination, Source;
    UINT DestinationLevel, SourceLevel, X, Y;
    BOOL HasBox;
    D3D11_BOX Box;
    BOOL Fits;
};

static UINT BlockSize(DXGI_FORMAT Format)
{
    return Format == DXGI_FORMAT_B8G8R8A8_UNORM ? 4 : 8;
}

static UINT BlockEdge(DXGI_FORMAT Format)
{
    return Format == DXGI_FORMAT_BC1_UNORM ? 4 : 1;
}

static ID3D11Texture2D *CreateTexture(ID3D11Device *Device, DXGI_FORMAT Format, BYTE Base, BOOL Staging)
{
    static BYTE Data[LEVELS][EDGE * EDGE * 8];
    D3D11_TEXTURE2D_DESC Desc = { EDGE, EDGE, LEVELS, 1, Format, { 1, 0 }, D3D11_USAGE_DEFAULT, 0, 0, 0 };
    D3D11_SUBRESOURCE_DATA Initial[LEVELS] = {};
    ID3D11Texture2D *Texture = NULL;
    HRESULT Result;
    UINT Level;

    for (Level = 0; Level < LEVELS; Level++)
    {
        memset(Data[Level], Base + Level, sizeof(Data[Level]));
        Initial[Level].pSysMem = Data[Level];
        Initial[Level].SysMemPitch = EDGE * 8;
    }
    if (Staging)
    {
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    }
    Result = Device->CreateTexture2D(&Desc, Initial, &Texture);
    ok(Result == S_OK, "format %u: texture %#lx\n", Format, Result);
    return Texture;
}

static UINT CountChanged(ID3D11DeviceContext *Context, ID3D11Texture2D *Staging, DXGI_FORMAT Format, UINT Level, BYTE Kept)
{
    UINT Edge = BlockEdge(Format), Extent = max(1u, EDGE >> Level), Blocks = (Extent + Edge - 1) / Edge;
    UINT Row, Column, Changed = 0;
    D3D11_MAPPED_SUBRESOURCE Map = {};
    HRESULT Result = Context->Map(Staging, Level, D3D11_MAP_READ, 0, &Map);

    ok(Result == S_OK, "level %u: map %#lx\n", Level, Result);
    if (Result != S_OK)
        return ~0u;
    for (Row = 0; Row < Blocks; Row++)
        for (Column = 0; Column < Blocks; Column++)
            Changed += ((const BYTE *)Map.pData)[Row * Map.RowPitch + Column * BlockSize(Format)] != Kept;
    Context->Unmap(Staging, Level);
    return Changed;
}

static void TestCase(const BOUNDS_CASE *Case)
{
    static BYTE Data[EDGE * 2 * EDGE * 2 * 8];
    ID3D11Texture2D *Destination = NULL, *Source = NULL, *Staging = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT Result, Expected = Case->Fits ? S_OK : DXGI_ERROR_DEVICE_REMOVED;
    UINT Level, Changed;

    Result = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Result == S_OK, "%s: device %#lx\n", Case->Name, Result);
    if (Result != S_OK)
        return;
    Destination = CreateTexture(Device, Case->Destination, 0x10, FALSE);
    Source = CreateTexture(Device, Case->Source, 0x80, FALSE);
    Staging = CreateTexture(Device, Case->Destination, 0x40, TRUE);
    if (Destination && Source && Staging)
    {
        memset(Data, 0xC0, sizeof(Data));
        if (Case->Operation == Copy)
            Context->CopySubresourceRegion(Destination, Case->DestinationLevel, Case->X, Case->Y, 0, Source, Case->SourceLevel,
                                           Case->HasBox ? &Case->Box : NULL);
        else
            Context->UpdateSubresource(Destination, Case->DestinationLevel, Case->HasBox ? &Case->Box : NULL, Data, EDGE * 2 * 8, 0);
        Result = Device->GetDeviceRemovedReason();
        ok(Result == Expected, "%s: removed reason %#lx, expected %#lx\n", Case->Name, Result, Expected);
        if (Result == S_OK)
        {
            Context->CopyResource(Staging, Destination);
            for (Level = 0; Level < LEVELS; Level++)
            {
                Changed = CountChanged(Context, Staging, Case->Destination, Level, (BYTE)(0x10 + Level));
                if (Level != Case->DestinationLevel)
                    ok(Changed == 0, "%s: level %u has %u changed blocks\n", Case->Name, Level, Changed);
                else if (Case->Fits)
                    ok(Changed != 0 && Changed != ~0u, "%s: level %u did not change\n", Case->Name, Level);
            }
        }
    }
    DROP(Staging);
    DROP(Source);
    DROP(Destination);
    DROP(Context);
    DROP(Device);
}

START_TEST(copy_bounds)
{
    const DXGI_FORMAT Color = DXGI_FORMAT_B8G8R8A8_UNORM, Block = DXGI_FORMAT_BC1_UNORM, Wide = DXGI_FORMAT_R16G16B16A16_UINT;
    const BOUNDS_CASE Cases[] =
    {
        { "whole level", Copy, Color, Color, 1, 1, 0, 0, FALSE, {}, TRUE },
        { "region inside", Copy, Color, Color, 0, 0, 16, 16, TRUE, { 0, 0, 0, 32, 32, 1 }, TRUE },
        { "region up to the corner", Copy, Color, Color, 0, 0, 32, 32, TRUE, { 32, 32, 0, 64, 64, 1 }, TRUE },
        { "larger source level", Copy, Color, Color, 1, 0, 0, 0, FALSE, {}, FALSE },
        { "smaller source level", Copy, Color, Color, 0, 1, 0, 0, FALSE, {}, TRUE },
        { "destination past both edges", Copy, Color, Color, 0, 0, 48, 48, TRUE, { 0, 0, 0, 32, 32, 1 }, FALSE },
        { "destination past the right", Copy, Color, Color, 0, 0, 33, 0, TRUE, { 0, 0, 0, 32, 32, 1 }, FALSE },
        { "destination past the bottom", Copy, Color, Color, 0, 0, 0, 33, TRUE, { 0, 0, 0, 32, 32, 1 }, FALSE },
        { "destination outside", Copy, Color, Color, 0, 0, 80, 80, TRUE, { 0, 0, 0, 16, 16, 1 }, FALSE },
        { "source past both edges", Copy, Color, Color, 0, 0, 0, 0, TRUE, { 48, 48, 0, 80, 80, 1 }, FALSE },
        { "block level", Copy, Block, Block, 6, 6, 0, 0, FALSE, {}, TRUE },
        { "block box over a small level", Copy, Block, Block, 5, 0, 0, 0, TRUE, { 0, 0, 0, 4, 4, 1 }, TRUE },
        { "larger block level", Copy, Block, Block, 4, 3, 0, 0, FALSE, {}, FALSE },
        { "blocks to texels", Copy, Wide, Block, 2, 0, 0, 0, FALSE, {}, TRUE },
        { "blocks to too few texels", Copy, Wide, Block, 3, 0, 0, 0, FALSE, {}, FALSE },
        { "texels to blocks", Copy, Block, Wide, 0, 2, 0, 0, FALSE, {}, TRUE },
        { "whole level update", Update, Color, Color, 1, 0, 0, 0, FALSE, {}, TRUE },
        { "update inside", Update, Color, Color, 0, 0, 0, 0, TRUE, { 32, 32, 0, 64, 64, 1 }, TRUE },
        { "update past both edges", Update, Color, Color, 0, 0, 0, 0, TRUE, { 48, 48, 0, 80, 80, 1 }, FALSE },
        { "update of a small block level", Update, Block, Block, 6, 0, 0, 0, TRUE, { 0, 0, 0, 4, 4, 1 }, TRUE },
    };
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
        TestCase(&Cases[Index]);
}
