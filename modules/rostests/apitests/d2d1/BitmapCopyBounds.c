/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests Direct2D bitmap copies that reach past the source or the destination
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <d3d11.h>
#include <d2d1_1.h>

#define SIDE 8
#define KEPT 0xff102030

enum COPY_KIND { FromBitmap, FromMemory };

static const struct
{
    const char *Name;
    enum COPY_KIND Kind;
    BOOL HasPoint, HasRect;
    D2D1_POINT_2U Point;
    D2D1_RECT_U Rect;
} Cases[] =
{
    { "whole bitmap", FromBitmap, FALSE, FALSE, { 0, 0 }, { 0, 0, 0, 0 } },
    { "whole bitmap moved", FromBitmap, TRUE, FALSE, { 3, 2 }, { 0, 0, 0, 0 } },
    { "whole bitmap outside", FromBitmap, TRUE, FALSE, { SIDE, 0 }, { 0, 0, 0, 0 } },
    { "whole bitmap far outside", FromBitmap, TRUE, FALSE, { 100, 100 }, { 0, 0, 0, 0 } },
    { "rectangle inside", FromBitmap, TRUE, TRUE, { 1, 2 }, { 2, 3, 6, 7 } },
    { "rectangle past the destination", FromBitmap, TRUE, TRUE, { 6, 5 }, { 0, 0, 4, 4 } },
    { "rectangle past the source", FromBitmap, FALSE, TRUE, { 0, 0 }, { 5, 6, 12, 12 } },
    { "rectangle past both", FromBitmap, TRUE, TRUE, { 6, 6 }, { 5, 5, 12, 12 } },
    { "rectangle outside the source", FromBitmap, FALSE, TRUE, { 0, 0 }, { SIDE, 0, 12, 4 } },
    { "empty rectangle", FromBitmap, FALSE, TRUE, { 0, 0 }, { 3, 3, 3, 5 } },
    { "whole memory", FromMemory, FALSE, FALSE, { 0, 0 }, { 0, 0, 0, 0 } },
    { "memory inside", FromMemory, FALSE, TRUE, { 0, 0 }, { 2, 3, 6, 7 } },
    { "memory past the destination", FromMemory, FALSE, TRUE, { 0, 0 }, { 5, 6, 12, 12 } },
    { "memory outside", FromMemory, FALSE, TRUE, { 0, 0 }, { SIDE, 0, 12, 4 } },
};

static UINT Pixel(UINT X, UINT Y)
{
    return 0xff800000 | (Y << 8) | X;
}

static void RunCase(UINT Index)
{
    const D2D1_POINT_2U *Point = Cases[Index].HasPoint ? &Cases[Index].Point : NULL;
    const D2D1_RECT_U *Rect = Cases[Index].HasRect ? &Cases[Index].Rect : NULL;
    const char *Name = Cases[Index].Name;
    D2D1_BITMAP_PROPERTIES1 Desc = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f, 0, NULL };
    UINT Pixels[16 * 16], Old[SIDE * SIDE], X, Y, Wrong = 0, FirstX = 0, FirstY = 0, FirstColor = 0;
    D2D1_SIZE_U Size = { SIDE, SIDE };
    ID2D1Bitmap1 *Source = NULL, *Target = NULL, *Readback = NULL;
    ID3D11DeviceContext *Context;
    ID2D1DeviceContext *Draw;
    D2D1_MAPPED_RECT Map;
    ID2D1Device *D2dDevice;
    ID2D1Factory1 *Factory;
    ID3D11Device *Device;
    IDXGIDevice *Dxgi;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(hr == S_OK, "%s: D3D11CreateDevice returned 0x%08lx\n", Name, hr);
    if (FAILED(hr))
        return;
    D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Factory);
    ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    ID2D1Factory1_CreateDevice(Factory, Dxgi, &D2dDevice);
    hr = ID2D1Device_CreateDeviceContext(D2dDevice, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Draw);
    ok(hr == S_OK, "%s: CreateDeviceContext returned 0x%08lx\n", Name, hr);

    for (Y = 0; Y < 16; Y++)
        for (X = 0; X < 16; X++)
            Pixels[Y * 16 + X] = Pixel(X, Y);
    for (X = 0; X < SIDE * SIDE; X++)
        Old[X] = KEPT;
    ID2D1DeviceContext_CreateBitmap(Draw, Size, Pixels, 16 * sizeof(UINT), &Desc, &Source);
    ID2D1DeviceContext_CreateBitmap(Draw, Size, Old, SIDE * sizeof(UINT), &Desc, &Target);
    Desc.bitmapOptions = D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
    ID2D1DeviceContext_CreateBitmap(Draw, Size, NULL, 0, &Desc, &Readback);
    ok(Source && Target && Readback, "%s: a bitmap is missing\n", Name);

    if (Source && Target && Readback)
    {
        if (Cases[Index].Kind == FromBitmap)
            hr = ID2D1Bitmap1_CopyFromBitmap(Target, Point, (ID2D1Bitmap *)Source, Rect);
        else
            hr = ID2D1Bitmap1_CopyFromMemory(Target, Rect, Pixels, 16 * sizeof(UINT));
        ok(hr == S_OK, "%s: the copy returned 0x%08lx\n", Name, hr);
        hr = ID3D11Device_GetDeviceRemovedReason(Device);
        ok(hr == S_OK, "%s: the device was removed with 0x%08lx\n", Name, hr);

        hr = ID2D1Bitmap1_CopyFromBitmap(Readback, NULL, (ID2D1Bitmap *)Target, NULL);
        ok(hr == S_OK, "%s: the readback returned 0x%08lx\n", Name, hr);
        hr = ID2D1Bitmap1_Map(Readback, D2D1_MAP_OPTIONS_READ, &Map);
        ok(hr == S_OK, "%s: Map returned 0x%08lx\n", Name, hr);
        if (hr == S_OK)
        {
            const BOOL Memory = Cases[Index].Kind == FromMemory;
            const UINT ToX = Memory ? (Rect ? Rect->left : 0) : (Point ? Point->x : 0);
            const UINT ToY = Memory ? (Rect ? Rect->top : 0) : (Point ? Point->y : 0);
            const UINT FromX = !Memory && Rect ? Rect->left : 0, FromY = !Memory && Rect ? Rect->top : 0;
            const UINT Width = Rect ? Rect->right - Rect->left : SIDE, Height = Rect ? Rect->bottom - Rect->top : SIDE;

            for (Y = 0; Y < SIDE; Y++)
            {
                for (X = 0; X < SIDE; X++)
                {
                    const UINT Color = ((const UINT *)(Map.bits + Y * Map.pitch))[X];
                    UINT Expected = KEPT;

                    if (X >= ToX && X - ToX < Width && Y >= ToY && Y - ToY < Height &&
                        (Memory || (FromX + X - ToX < SIDE && FromY + Y - ToY < SIDE)))
                    {
                        Expected = Pixel(FromX + X - ToX, FromY + Y - ToY);
                    }
                    if (Color != Expected && !Wrong++)
                    {
                        FirstX = X;
                        FirstY = Y;
                        FirstColor = Color;
                    }
                }
            }
            ok(Wrong == 0, "%s: %u wrong pixels, the first at %u,%u is 0x%08x\n", Name, Wrong, FirstX, FirstY, FirstColor);
            ID2D1Bitmap1_Unmap(Readback);
        }
    }

    if (Readback) ID2D1Bitmap1_Release(Readback);
    if (Target) ID2D1Bitmap1_Release(Target);
    if (Source) ID2D1Bitmap1_Release(Source);
    ID2D1DeviceContext_Release(Draw);
    ID2D1Device_Release(D2dDevice);
    IDXGIDevice_Release(Dxgi);
    ID2D1Factory1_Release(Factory);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}

START_TEST(BitmapCopyBounds)
{
    UINT Index;

    for (Index = 0; Index < _countof(Cases); Index++)
        RunCase(Index);
}
