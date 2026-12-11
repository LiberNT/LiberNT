/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Drawing lands on the target and layer of the device context that issues it
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <float.h>
#include <stdio.h>

#define SIZE 32

typedef struct _CONTEXT_TARGET
{
    ID2D1DeviceContext *Context;
    ID2D1Bitmap1 *Target;
    ID2D1Bitmap1 *Staging;
    ID2D1SolidColorBrush *Base;
    ID2D1SolidColorBrush *Mark;
} CONTEXT_TARGET;

static BOOL CreateTargetMode(ID2D1Device *Device, CONTEXT_TARGET *Target, const D2D1_COLOR_F *Base,
                             D2D1_ALPHA_MODE Mode)
{
    D2D1_BITMAP_PROPERTIES1 target_props = {{DXGI_FORMAT_B8G8R8A8_UNORM, Mode}, 96.0f, 96.0f,
                                            D2D1_BITMAP_OPTIONS_TARGET, NULL};
    static const D2D1_BITMAP_PROPERTIES1 staging_props = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED},
                                                          96.0f, 96.0f,
                                                          D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                          NULL};
    static const D2D1_COLOR_F green = {0.0f, 1.0f, 0.0f, 1.0f};
    D2D1_SIZE_U size = {SIZE, SIZE};
    HRESULT hr;

    hr = ID2D1Device_CreateDeviceContext(Device, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Target->Context);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateBitmap(Target->Context, size, NULL, 0, &target_props, &Target->Target);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateBitmap(Target->Context, size, NULL, 0, &staging_props, &Target->Staging);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateSolidColorBrush(Target->Context, Base, NULL, &Target->Base);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateSolidColorBrush(Target->Context, &green, NULL, &Target->Mark);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    ID2D1DeviceContext_SetTarget(Target->Context, (ID2D1Image *)Target->Target);
    return TRUE;
}

static BOOL CreateTarget(ID2D1Device *Device, CONTEXT_TARGET *Target, const D2D1_COLOR_F *Base)
{
    return CreateTargetMode(Device, Target, Base, D2D1_ALPHA_MODE_PREMULTIPLIED);
}

static void DestroyTarget(CONTEXT_TARGET *Target)
{
    if (Target->Mark)
        ID2D1SolidColorBrush_Release(Target->Mark);
    if (Target->Base)
        ID2D1SolidColorBrush_Release(Target->Base);
    if (Target->Staging)
        ID2D1Bitmap1_Release(Target->Staging);
    if (Target->Target)
        ID2D1Bitmap1_Release(Target->Target);
    if (Target->Context)
        ID2D1DeviceContext_Release(Target->Context);
}

static void Fill(CONTEXT_TARGET *Target, FLOAT Left, FLOAT Top, FLOAT Right, FLOAT Bottom, BOOL Mark)
{
    D2D1_RECT_F rect = {Left, Top, Right, Bottom};

    ID2D1DeviceContext_FillRectangle(Target->Context, &rect,
                                     (ID2D1Brush *)(Mark ? Target->Mark : Target->Base));
}

static void CheckPixel(CONTEXT_TARGET *Target, const char *Name, UINT X, UINT Y, DWORD Expected)
{
    D2D1_MAPPED_RECT mapped;
    DWORD pixel;
    HRESULT hr;

    hr = ID2D1Bitmap1_CopyFromBitmap(Target->Staging, NULL, (ID2D1Bitmap *)Target->Target, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_Map(Target->Staging, D2D1_MAP_OPTIONS_READ, &mapped);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    pixel = *(const DWORD *)(mapped.bits + Y * mapped.pitch + X * 4);
    ok(pixel == Expected, "%s: pixel (%u,%u) is 0x%08lx, expected 0x%08lx\n", Name, X, Y, pixel, Expected);
    ID2D1Bitmap1_Unmap(Target->Staging);
}

static void TestInterleavedDraws(ID2D1Device *Device)
{
    static const D2D1_COLOR_F red = {1.0f, 0.0f, 0.0f, 1.0f}, blue = {0.0f, 0.0f, 1.0f, 1.0f};
    CONTEXT_TARGET first = {0}, second = {0};
    HRESULT hr;

    if (!CreateTarget(Device, &first, &red) || !CreateTarget(Device, &second, &blue))
    {
        DestroyTarget(&second);
        DestroyTarget(&first);
        return;
    }

    ID2D1DeviceContext_BeginDraw(first.Context);
    ID2D1DeviceContext_BeginDraw(second.Context);
    Fill(&first, 0, 0, SIZE, SIZE, FALSE);
    Fill(&second, 0, 0, SIZE, SIZE, FALSE);
    Fill(&first, 0, 0, 8, 8, TRUE);
    hr = ID2D1DeviceContext_Flush(first.Context, NULL, NULL);
    ok_hr(hr, S_OK);
    Fill(&second, 8, 8, 16, 16, TRUE);
    hr = ID2D1DeviceContext_EndDraw(first.Context, NULL, NULL);
    ok_hr(hr, S_OK);
    Fill(&second, 16, 16, 24, 24, TRUE);
    hr = ID2D1DeviceContext_EndDraw(second.Context, NULL, NULL);
    ok_hr(hr, S_OK);

    CheckPixel(&first, "first after drawing over the second", 4, 4, 0xff00ff00);
    CheckPixel(&first, "first under the second's flushed draw", 12, 12, 0xffff0000);
    CheckPixel(&first, "first under the second's last draw", 20, 20, 0xffff0000);
    CheckPixel(&second, "second under the first's draw", 4, 4, 0xff0000ff);
    CheckPixel(&second, "second after the first flushed", 12, 12, 0xff00ff00);
    CheckPixel(&second, "second after the first ended", 20, 20, 0xff00ff00);
    CheckPixel(&second, "second background", 28, 28, 0xff0000ff);

    DestroyTarget(&second);
    DestroyTarget(&first);
}

static void TestTargetInLayer(ID2D1Device *Device, D2D1_ALPHA_MODE Mode, D2D1_LAYER_OPTIONS1 Options)
{
    static const D2D1_COLOR_F red = {1.0f, 0.0f, 0.0f, 1.0f}, blue = {0.0f, 0.0f, 1.0f, 1.0f};
    D2D1_LAYER_PARAMETERS1 params = {{-FLT_MAX, -FLT_MAX, FLT_MAX, FLT_MAX}, NULL, D2D1_ANTIALIAS_MODE_ALIASED,
                                     {{{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f}}}, 1.0f, NULL, Options};
    D2D1_RECT_F mask_rect = {0, 0, 16, 16};
    ID2D1RectangleGeometry *mask = NULL;
    ID2D1SolidColorBrush *after = NULL;
    ID2D1CommandList *list = NULL;
    CONTEXT_TARGET target = {0};
    ID2D1Factory *factory;
    D2D1_RECT_F rect = {24, 24, 28, 28};
    char name[64];
    HRESULT hr;

    if (!CreateTargetMode(Device, &target, &red, Mode))
    {
        DestroyTarget(&target);
        return;
    }
    ID2D1DeviceContext_GetFactory(target.Context, &factory);
    hr = ID2D1Factory_CreateRectangleGeometry(factory, &mask_rect, &mask);
    ok_hr(hr, S_OK);
    ID2D1Factory_Release(factory);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateCommandList(target.Context, &list);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateSolidColorBrush(target.Context, &blue, NULL, &after);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        if (list)
            ID2D1CommandList_Release(list);
        if (mask)
            ID2D1RectangleGeometry_Release(mask);
        DestroyTarget(&target);
        return;
    }

    params.geometricMask = (ID2D1Geometry *)mask;
    ID2D1DeviceContext_BeginDraw(target.Context);
    Fill(&target, 0, 0, SIZE, SIZE, FALSE);
    ID2D1DeviceContext_PushLayer(target.Context, &params, NULL);
    ID2D1DeviceContext_SetTarget(target.Context, (ID2D1Image *)list);
    ID2D1DeviceContext_SetTarget(target.Context, (ID2D1Image *)target.Target);
    Fill(&target, 0, 0, SIZE, SIZE, TRUE);
    ID2D1DeviceContext_PopLayer(target.Context);
    ID2D1DeviceContext_FillRectangle(target.Context, &rect, (ID2D1Brush *)after);
    hr = ID2D1DeviceContext_EndDraw(target.Context, NULL, NULL);
    ok_hr(hr, S_OK);

    sprintf(name, "layer mode %u options %#x inside the mask", Mode, Options);
    CheckPixel(&target, name, 4, 4, 0xff00ff00);
    sprintf(name, "layer mode %u options %#x outside the mask", Mode, Options);
    CheckPixel(&target, name, 20, 20, 0xffff0000);
    sprintf(name, "layer mode %u options %#x after the layer", Mode, Options);
    CheckPixel(&target, name, 26, 26, 0xff0000ff);

    ID2D1SolidColorBrush_Release(after);
    ID2D1CommandList_Release(list);
    ID2D1RectangleGeometry_Release(mask);
    DestroyTarget(&target);
}

START_TEST(DrawTargets)
{
    ID2D1Factory1 *factory = NULL;
    ID3D11Device *d3d_device = NULL;
    ID2D1Device *device = NULL;
    IDXGIDevice *dxgi = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &d3d_device, NULL, NULL);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                               D3D11_SDK_VERSION, &d3d_device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("No Direct3D 11 device, hr 0x%lx\n", hr);
        return;
    }

    hr = ID3D11Device_QueryInterface(d3d_device, &IID_IDXGIDevice, (void **)&dxgi);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&factory);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateDevice(factory, dxgi, &device);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        TestInterleavedDraws(device);
        TestTargetInLayer(device, D2D1_ALPHA_MODE_PREMULTIPLIED, D2D1_LAYER_OPTIONS1_NONE);
        TestTargetInLayer(device, D2D1_ALPHA_MODE_IGNORE,
                          D2D1_LAYER_OPTIONS1_INITIALIZE_FROM_BACKGROUND | D2D1_LAYER_OPTIONS1_IGNORE_ALPHA);
    }

    if (device)
        ID2D1Device_Release(device);
    if (factory)
        ID2D1Factory1_Release(factory);
    if (dxgi)
        IDXGIDevice_Release(dxgi);
    ID3D11Device_Release(d3d_device);
}
