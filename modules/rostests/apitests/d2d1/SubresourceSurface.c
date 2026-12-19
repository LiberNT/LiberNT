/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests Direct2D on one subresource of a texture and on a single-threaded device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>

#define SIDE 8
#define SLICES 3
#define MIPS 2
#define BACKGROUND 0xff102030

static ID3D11Device *Device;
static ID3D11DeviceContext *Context;
static ID2D1DeviceContext *Draw;

static BOOL CreateDevices(UINT Flags)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_0 };
    ID2D1Factory1 *Factory;
    ID2D1Device *D2dDevice;
    IDXGIDevice *Dxgi;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, Flags | D3D11_CREATE_DEVICE_BGRA_SUPPORT, Levels, 1,
                           D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(hr == S_OK, "D3D11CreateDevice returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Factory);
    ok(hr == S_OK, "D2D1CreateFactory returned 0x%08lx\n", hr);
    ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    hr = ID2D1Factory1_CreateDevice(Factory, Dxgi, &D2dDevice);
    ok(hr == S_OK, "CreateDevice returned 0x%08lx\n", hr);
    Draw = NULL;
    hr = ID2D1Device_CreateDeviceContext(D2dDevice, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Draw);
    ok(hr == S_OK, "CreateDeviceContext returned 0x%08lx for the device flags %x\n", hr, Flags);
    ID2D1Device_Release(D2dDevice);
    IDXGIDevice_Release(Dxgi);
    ID2D1Factory1_Release(Factory);
    if (FAILED(hr))
    {
        ID3D11DeviceContext_Release(Context);
        ID3D11Device_Release(Device);
    }
    return SUCCEEDED(hr);
}

static void ReleaseDevices(void)
{
    ID2D1DeviceContext_Release(Draw);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}

static ID3D11Texture2D *CreateTexture(UINT Mips, UINT Slices, UINT Bind)
{
    D3D11_TEXTURE2D_DESC Desc = { SIDE, SIDE, Mips, Slices, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, Bind, 0, 0 };
    ID3D11Texture2D *Texture = NULL;
    UINT Pixels[SIDE * SIDE], i;
    HRESULT hr;

    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Texture);
    ok(hr == S_OK, "CreateTexture2D returned 0x%08lx\n", hr);
    for (i = 0; i < ARRAYSIZE(Pixels); i++)
        Pixels[i] = BACKGROUND;
    for (i = 0; i < Mips * Slices; i++)
        ID3D11DeviceContext_UpdateSubresource(Context, (ID3D11Resource *)Texture, i, NULL, Pixels, SIDE * 4, 0);
    return Texture;
}

static UINT ReadPixel(ID3D11Texture2D *Texture, UINT Subresource, UINT x, UINT y)
{
    D3D11_MAPPED_SUBRESOURCE Mapped;
    D3D11_TEXTURE2D_DESC Desc;
    ID3D11Texture2D *Staging;
    UINT Pixel = 0;
    HRESULT hr;

    ID3D11Texture2D_GetDesc(Texture, &Desc);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Staging);
    ok(hr == S_OK, "CreateTexture2D returned 0x%08lx\n", hr);
    ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)Staging, (ID3D11Resource *)Texture);
    hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, Subresource, D3D11_MAP_READ, 0, &Mapped);
    ok(hr == S_OK, "Map returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Pixel = *(UINT *)((BYTE *)Mapped.pData + y * Mapped.RowPitch + x * 4);
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, Subresource);
    }
    ID3D11Texture2D_Release(Staging);
    return Pixel;
}

static IDXGISurface2 *GetSurface(ID3D11Texture2D *Texture, UINT Subresource)
{
    IDXGISurface2 *Surface = NULL;
    IDXGIResource1 *Resource;
    HRESULT hr;

    hr = ID3D11Texture2D_QueryInterface(Texture, &IID_IDXGIResource1, (void **)&Resource);
    ok(hr == S_OK, "QueryInterface returned 0x%08lx\n", hr);
    hr = IDXGIResource1_CreateSubresourceSurface(Resource, Subresource, &Surface);
    ok(hr == S_OK, "CreateSubresourceSurface returned 0x%08lx for %u\n", hr, Subresource);
    IDXGIResource1_Release(Resource);
    return Surface;
}

static void Test_Slices(void)
{
    static const D2D1_COLOR_F Red = { 1, 0, 0, 1 }, Green = { 0, 1, 0, 1 };
    static const D2D1_RECT_F Half = { 0, 0, 2, 2 };
    ID3D11Texture2D *Texture = CreateTexture(MIPS, SLICES, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    D2D1_BITMAP_PROPERTIES1 Properties = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96, 96,
                                           D2D1_BITMAP_OPTIONS_TARGET, NULL };
    ID2D1SolidColorBrush *Brush;
    UINT i, j, Expected, Pixel;
    IDXGISurface2 *Surface;
    ID2D1Bitmap1 *Bitmap;
    D2D1_SIZE_U Size;
    HRESULT hr;

    hr = ID2D1DeviceContext_CreateSolidColorBrush(Draw, &Green, NULL, &Brush);
    ok(hr == S_OK, "CreateSolidColorBrush returned 0x%08lx\n", hr);
    for (i = 0; i < MIPS * SLICES; i++)
    {
        winetest_push_context("subresource %u", i);
        Surface = GetSurface(Texture, i);
        Bitmap = NULL;
        hr = ID2D1DeviceContext_CreateBitmapFromDxgiSurface(Draw, (IDXGISurface *)Surface, i % 2 ? NULL : &Properties, &Bitmap);
        ok(hr == S_OK, "CreateBitmapFromDxgiSurface returned 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            Size = ID2D1Bitmap1_GetPixelSize(Bitmap);
            ok(Size.width == SIDE >> (i % MIPS) && Size.height == SIDE >> (i % MIPS), "%ux%u\n", Size.width, Size.height);
            ok(ID2D1Bitmap1_GetOptions(Bitmap) == D2D1_BITMAP_OPTIONS_TARGET, "options %x\n", ID2D1Bitmap1_GetOptions(Bitmap));
            ID2D1DeviceContext_SetTarget(Draw, (ID2D1Image *)Bitmap);
            ID2D1DeviceContext_BeginDraw(Draw);
            ID2D1DeviceContext_Clear(Draw, &Red);
            ID2D1DeviceContext_FillRectangle(Draw, &Half, (ID2D1Brush *)Brush);
            hr = ID2D1DeviceContext_EndDraw(Draw, NULL, NULL);
            ok(hr == S_OK, "EndDraw returned 0x%08lx\n", hr);
            ID2D1DeviceContext_SetTarget(Draw, NULL);
            ID2D1Bitmap1_Release(Bitmap);

            for (j = 0; j < MIPS * SLICES; j++)
            {
                Pixel = ReadPixel(Texture, j, 3, 3);
                Expected = j <= i ? 0xffff0000 : BACKGROUND;
                ok(Pixel == Expected, "subresource %u is %08x, expected %08x\n", j, Pixel, Expected);
                Pixel = ReadPixel(Texture, j, 1, 1);
                Expected = j <= i ? 0xff00ff00 : BACKGROUND;
                ok(Pixel == Expected, "corner of %u is %08x, expected %08x\n", j, Pixel, Expected);
            }
        }
        IDXGISurface2_Release(Surface);
        winetest_pop_context();
    }
    ID2D1SolidColorBrush_Release(Brush);
    ID3D11Texture2D_Release(Texture);
}

static void Test_Copies(void)
{
    static const D2D1_POINT_2U Point = { 4, 4 };
    static const D2D1_RECT_U Source = { 0, 0, 4, 4 };
    ID3D11Texture2D *Texture = CreateTexture(1, SLICES, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE);
    ID2D1Bitmap1 *Bitmaps[SLICES];
    UINT Pixels[SIDE * SIDE], i, Pixel;
    IDXGISurface2 *Surface;
    HRESULT hr = S_OK;

    for (i = 0; i < ARRAYSIZE(Pixels); i++)
        Pixels[i] = 0xff000000 | i;
    for (i = 0; i < SLICES && SUCCEEDED(hr); i++)
    {
        Surface = GetSurface(Texture, i);
        hr = ID2D1DeviceContext_CreateBitmapFromDxgiSurface(Draw, (IDXGISurface *)Surface, NULL, &Bitmaps[i]);
        ok(hr == S_OK, "CreateBitmapFromDxgiSurface returned 0x%08lx\n", hr);
        IDXGISurface2_Release(Surface);
    }
    if (SUCCEEDED(hr))
    {
        hr = ID2D1Bitmap1_CopyFromMemory(Bitmaps[1], NULL, Pixels, SIDE * 4);
        ok(hr == S_OK, "CopyFromMemory returned 0x%08lx\n", hr);
        hr = ID2D1Bitmap1_CopyFromBitmap(Bitmaps[2], &Point, (ID2D1Bitmap *)Bitmaps[1], &Source);
        ok(hr == S_OK, "CopyFromBitmap returned 0x%08lx\n", hr);
        Pixel = ReadPixel(Texture, 0, 5, 5);
        ok(Pixel == BACKGROUND, "got %08x\n", Pixel);
        Pixel = ReadPixel(Texture, 1, 5, 2);
        ok(Pixel == (0xff000000 | (2 * SIDE + 5)), "got %08x\n", Pixel);
        Pixel = ReadPixel(Texture, 2, 5, 6);
        ok(Pixel == (0xff000000 | (2 * SIDE + 1)), "got %08x\n", Pixel);
        Pixel = ReadPixel(Texture, 2, 3, 3);
        ok(Pixel == BACKGROUND, "got %08x\n", Pixel);
    }
    while (i--)
        ID2D1Bitmap1_Release(Bitmaps[i]);
    ID3D11Texture2D_Release(Texture);
}

static void Test_Options(void)
{
    static const struct { UINT Bind, Options; HRESULT Result; } Tests[] =
    {
        { D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, D2D1_BITMAP_OPTIONS_TARGET, S_OK },
        { D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, S_OK },
        { D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE, D2D1_BITMAP_OPTIONS_NONE, S_OK },
        { D3D11_BIND_RENDER_TARGET, D2D1_BITMAP_OPTIONS_TARGET, E_INVALIDARG },
        { D3D11_BIND_RENDER_TARGET, D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, S_OK },
        { D3D11_BIND_SHADER_RESOURCE, D2D1_BITMAP_OPTIONS_TARGET, E_INVALIDARG },
        { D3D11_BIND_SHADER_RESOURCE, D2D1_BITMAP_OPTIONS_NONE, S_OK },
    };
    D2D1_BITMAP_PROPERTIES1 Properties = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96, 96, 0, NULL };
    ID3D11Texture2D *Texture;
    IDXGISurface2 *Surface;
    ID2D1Bitmap1 *Bitmap;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Texture = CreateTexture(1, SLICES, Tests[i].Bind);
        Surface = GetSurface(Texture, 1);
        Properties.bitmapOptions = Tests[i].Options;
        hr = ID2D1DeviceContext_CreateBitmapFromDxgiSurface(Draw, (IDXGISurface *)Surface, &Properties, &Bitmap);
        ok(hr == Tests[i].Result, "%u: got 0x%08lx, expected 0x%08lx\n", i, hr, Tests[i].Result);
        if (SUCCEEDED(hr))
            ID2D1Bitmap1_Release(Bitmap);
        IDXGISurface2_Release(Surface);
        ID3D11Texture2D_Release(Texture);
    }
}

START_TEST(SubresourceSurface)
{
    static const UINT Flags[] = { 0, D3D11_CREATE_DEVICE_SINGLETHREADED };
    UINT i;

    CoInitialize(NULL);
    for (i = 0; i < ARRAYSIZE(Flags); i++)
    {
        winetest_push_context("flags %x", Flags[i]);
        if (CreateDevices(Flags[i]))
        {
            Test_Slices();
            Test_Copies();
            Test_Options();
            ReleaseDevices();
        }
        winetest_pop_context();
    }
    CoUninitialize();
}
