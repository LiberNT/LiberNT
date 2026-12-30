/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Measures what ID2D1DeviceContext::DrawBitmap costs per scaled image draw
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>
#include <d2d1_1.h>

#define COST_TARGET_WIDTH  1410
#define COST_TARGET_HEIGHT 870
#define COST_IMAGE_WIDTH   702
#define COST_IMAGE_HEIGHT  440
#define COST_DRAWS         2000

typedef struct _COST_TEST
{
    ID2D1Factory1 *Factory;
    ID2D1DeviceContext *Context;
    ID2D1Bitmap1 *Target;
    ID2D1Bitmap1 *Staging;
    ID2D1Bitmap1 *Image;
} COST_TEST;

static DWORD
CostImagePixel(UINT X, UINT Y)
{
    return 0xff000000 | (0x80 << 16) | ((Y & 0xff) << 8) | (X & 0xff);
}

static BOOL
CostCreate(COST_TEST *Test, ID3D11Device *Device)
{
    static const D2D1_BITMAP_PROPERTIES1 TargetProps = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED},
                                                        96.0f, 96.0f, D2D1_BITMAP_OPTIONS_TARGET, NULL};
    static const D2D1_BITMAP_PROPERTIES1 StagingProps = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED},
                                                         96.0f, 96.0f,
                                                         D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                                                         NULL};
    static const D2D1_BITMAP_PROPERTIES1 ImageProps = {{DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED},
                                                       96.0f, 96.0f, D2D1_BITMAP_OPTIONS_NONE, NULL};
    D2D1_SIZE_U TargetSize = {COST_TARGET_WIDTH, COST_TARGET_HEIGHT};
    D2D1_SIZE_U ImageSize = {COST_IMAGE_WIDTH, COST_IMAGE_HEIGHT};
    ID2D1Device *D2dDevice = NULL;
    IDXGIDevice *Dxgi = NULL;
    DWORD *Pixels;
    UINT X, Y;
    HRESULT hr;

    hr = ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void **)&Dxgi);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory1, NULL, (void **)&Test->Factory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory1_CreateDevice(Test->Factory, Dxgi, &D2dDevice);
    if (SUCCEEDED(hr))
        hr = ID2D1Device_CreateDeviceContext(D2dDevice, D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &Test->Context);
    ok_hr(hr, S_OK);
    if (D2dDevice)
        ID2D1Device_Release(D2dDevice);
    IDXGIDevice_Release(Dxgi);
    if (FAILED(hr))
        return FALSE;

    Pixels = HeapAlloc(GetProcessHeap(), 0, COST_IMAGE_WIDTH * COST_IMAGE_HEIGHT * sizeof(*Pixels));
    if (!Pixels)
        return FALSE;
    for (Y = 0; Y < COST_IMAGE_HEIGHT; ++Y)
    {
        for (X = 0; X < COST_IMAGE_WIDTH; ++X)
            Pixels[Y * COST_IMAGE_WIDTH + X] = CostImagePixel(X, Y);
    }
    hr = ID2D1DeviceContext_CreateBitmap(Test->Context, TargetSize, NULL, 0, &TargetProps, &Test->Target);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateBitmap(Test->Context, TargetSize, NULL, 0, &StagingProps, &Test->Staging);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = ID2D1DeviceContext_CreateBitmap(Test->Context, ImageSize, Pixels, COST_IMAGE_WIDTH * sizeof(*Pixels),
                                             &ImageProps, &Test->Image);
    ok_hr(hr, S_OK);
    HeapFree(GetProcessHeap(), 0, Pixels);
    return SUCCEEDED(hr);
}

static void
CostDestroy(COST_TEST *Test)
{
    if (Test->Image)
        ID2D1Bitmap1_Release(Test->Image);
    if (Test->Staging)
        ID2D1Bitmap1_Release(Test->Staging);
    if (Test->Target)
        ID2D1Bitmap1_Release(Test->Target);
    if (Test->Context)
        ID2D1DeviceContext_Release(Test->Context);
    if (Test->Factory)
        ID2D1Factory1_Release(Test->Factory);
}

static void
CostDraw(COST_TEST *Test, UINT Draw)
{
    D2D1_RECT_F Rect;
    FLOAT Scale = 0.25f + (Draw % 7) * 0.125f;

    Rect.left = (FLOAT)((Draw * 37) % (COST_TARGET_WIDTH / 2));
    Rect.top = (FLOAT)((Draw * 53) % (COST_TARGET_HEIGHT / 2));
    Rect.right = Rect.left + COST_IMAGE_WIDTH * Scale;
    Rect.bottom = Rect.top + COST_IMAGE_HEIGHT * Scale;
    ID2D1DeviceContext_DrawBitmap(Test->Context, (ID2D1Bitmap *)Test->Image, &Rect, 1.0f,
                                  D2D1_INTERPOLATION_MODE_LINEAR, NULL, NULL);
}

static void
CostCheck(COST_TEST *Test, const char *Name)
{
    static const UINT Points[][2] = {{10, 20}, {300, 200}, {701, 439}};
    D2D1_MAPPED_RECT Mapped;
    D2D1_RECT_F Rect = {0, 0, COST_IMAGE_WIDTH, COST_IMAGE_HEIGHT};
    UINT Index;
    HRESULT hr;

    ID2D1DeviceContext_BeginDraw(Test->Context);
    ID2D1DeviceContext_DrawBitmap(Test->Context, (ID2D1Bitmap *)Test->Image, &Rect, 1.0f,
                                  D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, NULL, NULL);
    hr = ID2D1DeviceContext_EndDraw(Test->Context, NULL, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_CopyFromBitmap(Test->Staging, NULL, (ID2D1Bitmap *)Test->Target, NULL);
    ok_hr(hr, S_OK);
    hr = ID2D1Bitmap1_Map(Test->Staging, D2D1_MAP_OPTIONS_READ, &Mapped);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    for (Index = 0; Index < ARRAYSIZE(Points); ++Index)
    {
        DWORD Pixel = *(const DWORD *)(Mapped.bits + Points[Index][1] * Mapped.pitch + Points[Index][0] * 4);

        ok(Pixel == CostImagePixel(Points[Index][0], Points[Index][1]), "%s: pixel (%u,%u) is %#lx, expected %#lx\n",
           Name, Points[Index][0], Points[Index][1], Pixel, CostImagePixel(Points[Index][0], Points[Index][1]));
    }
    ID2D1Bitmap1_Unmap(Test->Staging);
}

static void
CostRun(COST_TEST *Test, const char *Name, UINT DrawsPerEnd)
{
    static const D2D1_COLOR_F Black = {0.0f, 0.0f, 0.0f, 1.0f};
    LARGE_INTEGER Frequency, Start, End;
    UINT Draw, Failed = 0;
    HRESULT hr;

    ID2D1DeviceContext_SetTarget(Test->Context, (ID2D1Image *)Test->Target);
    ID2D1DeviceContext_BeginDraw(Test->Context);
    ID2D1DeviceContext_Clear(Test->Context, &Black);
    ok_hr(ID2D1DeviceContext_EndDraw(Test->Context, NULL, NULL), S_OK);

    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Start);
    for (Draw = 0; Draw < COST_DRAWS; ++Draw)
    {
        if (Draw % DrawsPerEnd == 0)
            ID2D1DeviceContext_BeginDraw(Test->Context);
        CostDraw(Test, Draw);
        if (Draw % DrawsPerEnd == DrawsPerEnd - 1 || Draw == COST_DRAWS - 1)
        {
            hr = ID2D1DeviceContext_EndDraw(Test->Context, NULL, NULL);
            if (FAILED(hr))
                ++Failed;
        }
    }
    CostCheck(Test, Name);
    QueryPerformanceCounter(&End);
    ok(Failed == 0, "%s: %u EndDraw calls failed\n", Name, Failed);
    trace("%s: %u draws in %I64u us, %I64u ns per draw\n", Name, COST_DRAWS,
          (End.QuadPart - Start.QuadPart) * 1000000 / Frequency.QuadPart,
          (End.QuadPart - Start.QuadPart) * 1000000000 / Frequency.QuadPart / COST_DRAWS);
    /* TODO: the cost per draw needs a non-timing check */
}

START_TEST(BitmapCost)
{
    ID3D11Device *Device = NULL;
    COST_TEST Test = {0};
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0,
                           D3D11_SDK_VERSION, &Device, NULL, NULL);
    if (FAILED(hr))
    {
        skip("No Direct3D 11 device, hr 0x%lx\n", hr);
        return;
    }
    if (CostCreate(&Test, Device))
    {
        CostRun(&Test, "batched", COST_DRAWS);
        CostRun(&Test, "one draw per EndDraw", 1);
    }
    CostDestroy(&Test);
    ID3D11Device_Release(Device);
}
