/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the pitches a mapped resource reports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>

static const struct
{
    DXGI_FORMAT Format;
    UINT Block, Bytes;
} Formats[] = {
    { DXGI_FORMAT_R8_UNORM, 1, 1 }, { DXGI_FORMAT_R16_FLOAT, 1, 2 }, { DXGI_FORMAT_R8G8B8A8_UNORM, 1, 4 }, { DXGI_FORMAT_R16G16B16A16_FLOAT, 1, 8 }, { DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16 },
    { DXGI_FORMAT_BC1_UNORM, 4, 8 }, { DXGI_FORMAT_BC3_UNORM, 4, 16 },
};

static const UINT Sizes[][3] = { { 4, 4, 1 }, { 64, 64, 4 }, { 100, 20, 5 }, { 12, 36, 3 }, { 252, 8, 2 } };

static const UINT BufferSizes[] = { 1, 4, 16, 100, 1024, 65552 };

static UINT Part(UINT Size, UINT Level)
{
    return max(Size >> Level, 1u);
}

/* A deferred context of Windows reports no pitches for buffers and small textures, and a driver may leave a buffer's depth pitch at 0. */
static void CheckMap(ID3D11DeviceContext *Context, ID3D11Resource *Resource, UINT Subresource, D3D11_MAP Type, const char *Name, UINT RowBytes, UINT Rows, BOOL Buffer)
{
    D3D11_MAPPED_SUBRESOURCE Map = { NULL, 0xabab, 0xcdcd };
    const HRESULT hr = Context->Map(Resource, Subresource, Type, 0, &Map);

    ok(hr == S_OK, "%s: %#lx\n", Name, hr);
    if (FAILED(hr))
        return;
    ok((Map.RowPitch >= RowBytes && Map.DepthPitch >= Map.RowPitch * Rows && (!Buffer || Map.DepthPitch == Map.RowPitch)) || (Buffer && Map.RowPitch >= RowBytes && !Map.DepthPitch) ||
       (!is_reactos() && Context->GetType() == D3D11_DEVICE_CONTEXT_DEFERRED && !Map.RowPitch && !Map.DepthPitch),
       "%s, subresource %u: row pitch %u, depth pitch %u for %u rows of %u bytes\n", Name, Subresource, Map.RowPitch, Map.DepthPitch, Rows, RowBytes);
    Context->Unmap(Resource, Subresource);
}

static void TestBuffers(ID3D11Device *Device, ID3D11DeviceContext *Immediate, ID3D11DeviceContext *Deferred)
{
    static const UINT Binds[] = { D3D11_BIND_VERTEX_BUFFER, D3D11_BIND_INDEX_BUFFER, D3D11_BIND_CONSTANT_BUFFER, D3D11_BIND_SHADER_RESOURCE, 0 };

    for (UINT Bind = 0; Bind < ARRAYSIZE(Binds); Bind++)
    {
        for (UINT Size = 0; Size < ARRAYSIZE(BufferSizes); Size++)
        {
            const UINT Bytes = Binds[Bind] == D3D11_BIND_CONSTANT_BUFFER ? (BufferSizes[Size] + 15) & ~15u : BufferSizes[Size];
            const D3D11_BUFFER_DESC Desc = { Bytes, Binds[Bind] ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_STAGING, Binds[Bind], (UINT)(Binds[Bind] ? D3D11_CPU_ACCESS_WRITE :
                                             D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE) };
            ID3D11Buffer *Buffer = NULL;
            HRESULT hr = Device->CreateBuffer(&Desc, NULL, &Buffer);
            char Name[96];

            ok(hr == S_OK, "buffer: %#lx\n", hr);
            if (FAILED(hr))
                continue;
            for (UINT Type = Binds[Bind] ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_READ; Type <= (UINT)(Binds[Bind] ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_READ_WRITE); Type++)
            {
                sprintf(Name, "buffer bind %#x, %u bytes, type %u", Binds[Bind], Bytes, Type);
                CheckMap(Immediate, Buffer, 0, (D3D11_MAP)Type, Name, Bytes, 1, TRUE);
                if (Type == D3D11_MAP_WRITE_DISCARD)
                {
                    strcat(Name, ", deferred");
                    CheckMap(Deferred, Buffer, 0, (D3D11_MAP)Type, Name, Bytes, 1, TRUE);
                }
            }
            Buffer->Release();
        }
    }
}

static void TestTextures(ID3D11Device *Device, ID3D11DeviceContext *Immediate, ID3D11DeviceContext *Deferred)
{
    for (UINT Dimension = 1; Dimension <= 3; Dimension++)
    {
        for (UINT Format = 0; Format < ARRAYSIZE(Formats); Format++)
        {
            for (UINT Size = 0; Size < ARRAYSIZE(Sizes); Size++)
            {
                for (UINT Dynamic = 0; Dynamic < 2; Dynamic++)
                {
                    const UINT Levels = Dynamic ? 1 : 3, *const Box = Sizes[Size], Access = Dynamic ? D3D11_CPU_ACCESS_WRITE : D3D11_CPU_ACCESS_READ;
                    const D3D11_USAGE Usage = Dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_STAGING;
                    const UINT Bind = Dynamic ? D3D11_BIND_SHADER_RESOURCE : 0;
                    const D3D11_TEXTURE1D_DESC Line = { Box[0], Levels, 1, Formats[Format].Format, Usage, Bind, Access };
                    const D3D11_TEXTURE2D_DESC Plane = { Box[0], Box[1], Levels, 1, Formats[Format].Format, { 1, 0 }, Usage, Bind, Access };
                    const D3D11_TEXTURE3D_DESC Volume = { Box[0], Box[1], Box[2], Levels, Formats[Format].Format, Usage, Bind, Access };
                    ID3D11Resource *Resource = NULL;
                    char Name[96];
                    HRESULT hr;

                    if (Dimension == 1 && Formats[Format].Block != 1)
                        continue;
                    hr = Dimension == 1 ? Device->CreateTexture1D(&Line, NULL, (ID3D11Texture1D **)&Resource) :
                         Dimension == 2 ? Device->CreateTexture2D(&Plane, NULL, (ID3D11Texture2D **)&Resource) : Device->CreateTexture3D(&Volume, NULL, (ID3D11Texture3D **)&Resource);
                    ok(hr == S_OK, "%uD, format %u, size %u: %#lx\n", Dimension, Formats[Format].Format, Size, hr);
                    if (FAILED(hr))
                        continue;
                    for (UINT Level = 0; Level < Levels; Level++)
                    {
                        const UINT Block = Formats[Format].Block, Bytes = (Part(Box[0], Level) + Block - 1) / Block * Formats[Format].Bytes;
                        const UINT Rows = Dimension == 1 ? 1 : (Part(Box[1], Level) + Block - 1) / Block;

                        sprintf(Name, "%uD %s, format %u, %ux%ux%u", Dimension, Dynamic ? "dynamic" : "staging", Formats[Format].Format, Box[0], Box[1], Box[2]);
                        CheckMap(Immediate, Resource, Level, Dynamic ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_READ, Name, Bytes, Rows, FALSE);
                        if (Dynamic)
                        {
                            strcat(Name, ", deferred");
                            CheckMap(Deferred, Resource, Level, D3D11_MAP_WRITE_DISCARD, Name, Bytes, Rows, FALSE);
                        }
                    }
                    Resource->Release();
                }
            }
        }
    }
}

START_TEST(map_pitches)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    ID3D11DeviceContext *Immediate = NULL, *Deferred = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Immediate);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Immediate);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return;
    }
    hr = Device->CreateDeferredContext(0, &Deferred);
    ok(hr == S_OK, "deferred context: %#lx\n", hr);
    if (Deferred)
    {
        TestBuffers(Device, Immediate, Deferred);
        TestTextures(Device, Immediate, Deferred);
        Deferred->Release();
    }
    Immediate->Release();
    Device->Release();
}
