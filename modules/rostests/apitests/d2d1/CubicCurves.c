/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the shape, the bounds and the segments of cubic curves
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <math.h>
#include <initguid.h>
#include <d2d1.h>
#include <wincodec.h>

#define SIDE 256
#define CENTER 128.0f
#define KAPPA 0.5522847498f

static ID2D1Factory *Factory;
static IWICImagingFactory *Wic;

static ID2D1PathGeometry *CreateCircle(float Radius)
{
    float k = KAPPA * Radius, r = Radius, c = CENTER;
    D2D1_BEZIER_SEGMENT Curves[4] =
    {
        { { c + r, c + k }, { c + k, c + r }, { c, c + r } },
        { { c - k, c + r }, { c - r, c + k }, { c - r, c } },
        { { c - r, c - k }, { c - k, c - r }, { c, c - r } },
        { { c + k, c - r }, { c + r, c - k }, { c + r, c } },
    };
    D2D1_POINT_2F Start = { c + r, c };
    ID2D1PathGeometry *Geometry = NULL;
    ID2D1GeometrySink *Sink;
    HRESULT hr;

    hr = ID2D1Factory_CreatePathGeometry(Factory, &Geometry);
    ok(hr == S_OK, "CreatePathGeometry returned 0x%08lx\n", hr);
    hr = ID2D1PathGeometry_Open(Geometry, &Sink);
    ok(hr == S_OK, "Open returned 0x%08lx\n", hr);
    ID2D1GeometrySink_BeginFigure(Sink, Start, D2D1_FIGURE_BEGIN_FILLED);
    ID2D1GeometrySink_AddBeziers(Sink, Curves, ARRAYSIZE(Curves));
    ID2D1GeometrySink_EndFigure(Sink, D2D1_FIGURE_END_CLOSED);
    hr = ID2D1GeometrySink_Close(Sink);
    ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
    ID2D1GeometrySink_Release(Sink);
    return Geometry;
}

static void Test_Circle(float Radius)
{
    D2D1_RENDER_TARGET_PROPERTIES Properties = { D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                                 { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 0, 0,
                                                 D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT };
    static const D2D1_COLOR_F Black = { 0, 0, 0, 1 }, White = { 1, 1, 1, 1 };
    ID2D1PathGeometry *Geometry = CreateCircle(Radius);
    WICRect Area = { 0, 0, SIDE, SIDE };
    UINT Degrees, Stride, Size, Count;
    ID2D1SolidColorBrush *Brush;
    ID2D1RenderTarget *Target;
    IWICBitmapLock *Lock;
    IWICBitmap *Bitmap;
    double Sum, Angle;
    D2D1_RECT_F Bounds;
    BYTE *Data;
    INT x, y, i;
    HRESULT hr;

    hr = ID2D1PathGeometry_GetSegmentCount(Geometry, &Count);
    ok(hr == S_OK && Count == 5, "got 0x%08lx, %u segments\n", hr, Count);
    hr = ID2D1PathGeometry_GetBounds(Geometry, NULL, &Bounds);
    ok(hr == S_OK, "GetBounds returned 0x%08lx\n", hr);
    ok(fabsf(Bounds.left - (CENTER - Radius)) < 0.001f && fabsf(Bounds.top - (CENTER - Radius)) < 0.001f
       && fabsf(Bounds.right - (CENTER + Radius)) < 0.001f && fabsf(Bounds.bottom - (CENTER + Radius)) < 0.001f,
       "bounds {%f, %f, %f, %f}\n", Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);

    hr = IWICImagingFactory_CreateBitmap(Wic, SIDE, SIDE, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &Bitmap);
    ok(hr == S_OK, "CreateBitmap returned 0x%08lx\n", hr);
    hr = ID2D1Factory_CreateWicBitmapRenderTarget(Factory, Bitmap, &Properties, &Target);
    ok(hr == S_OK, "CreateWicBitmapRenderTarget returned 0x%08lx\n", hr);
    hr = ID2D1RenderTarget_CreateSolidColorBrush(Target, &White, NULL, &Brush);
    ok(hr == S_OK, "CreateSolidColorBrush returned 0x%08lx\n", hr);
    ID2D1RenderTarget_BeginDraw(Target);
    ID2D1RenderTarget_Clear(Target, &Black);
    ID2D1RenderTarget_FillGeometry(Target, (ID2D1Geometry *)Geometry, (ID2D1Brush *)Brush, NULL);
    hr = ID2D1RenderTarget_EndDraw(Target, NULL, NULL);
    ok(hr == S_OK, "EndDraw returned 0x%08lx\n", hr);
    ID2D1SolidColorBrush_Release(Brush);
    ID2D1RenderTarget_Release(Target);

    hr = IWICBitmap_Lock(Bitmap, &Area, WICBitmapLockRead, &Lock);
    ok(hr == S_OK, "Lock returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        IWICBitmapLock_GetStride(Lock, &Stride);
        IWICBitmapLock_GetDataPointer(Lock, &Size, &Data);
        for (Degrees = 0; Degrees < 360; Degrees += 5)
        {
            Angle = Degrees * 3.14159265358979 / 180;
            x = (INT)floor(CENTER + (Radius - 1.6) * cos(Angle));
            y = (INT)floor(CENTER + (Radius - 1.6) * sin(Angle));
            ok(Data[y * Stride + x * 4] == 0xff, "radius %g, %u degrees: %02x at %d,%d inside\n", Radius, Degrees,
               Data[y * Stride + x * 4], x, y);
            x = (INT)floor(CENTER + (Radius + 1.6) * cos(Angle));
            y = (INT)floor(CENTER + (Radius + 1.6) * sin(Angle));
            ok(Data[y * Stride + x * 4] == 0, "radius %g, %u degrees: %02x at %d,%d outside\n", Radius, Degrees,
               Data[y * Stride + x * 4], x, y);
        }
        for (Sum = 0, i = 0; i < SIDE * SIDE; i++)
            Sum += Data[i / SIDE * Stride + i % SIDE * 4] / 255.0;
        ok(fabs(Sum - 3.14159265358979 * Radius * Radius) < Radius * 0.6, "radius %g: the area is %f, expected %f\n", Radius,
           Sum, 3.14159265358979 * Radius * Radius);
        IWICBitmapLock_Release(Lock);
    }
    IWICBitmap_Release(Bitmap);
    ID2D1PathGeometry_Release(Geometry);
}

static void Test_Bounds(void)
{
    static const struct { D2D1_POINT_2F Start; D2D1_BEZIER_SEGMENT Curve; D2D1_RECT_F Bounds; } Tests[] =
    {
        { { 0, 0 }, { { 0, 100 }, { 100, 100 }, { 100, 0 } }, { 0, 0, 100, 75 } },
        { { 0, 0 }, { { 100, 100 }, { 0, 100 }, { 100, 0 } }, { 0, 0, 100, 75 } },
        { { 0, 0 }, { { 200, 100 }, { -100, 100 }, { 100, 0 } }, { 0, 0, 100, 75 } },
        { { 0, 0 }, { { 0, 100 }, { 0, -100 }, { 0, 0 } }, { 0, -28.867513f, 0, 28.867513f } },
        { { 0, 0 }, { { 300, 0 }, { 300, 100 }, { 0, 100 } }, { 0, 0, 225, 100 } },
        { { 10, 20 }, { { 20, 30 }, { 30, 40 }, { 40, 50 } }, { 10, 20, 40, 50 } },
    };
    static const D2D1_MATRIX_3X2_F Transform = { { { 2, 0, 0, 3, 5, 7 } } };
    const D2D1_RECT_F *Expected;
    ID2D1PathGeometry *Geometry;
    ID2D1GeometrySink *Sink;
    D2D1_RECT_F Bounds;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Expected = &Tests[i].Bounds;
        hr = ID2D1Factory_CreatePathGeometry(Factory, &Geometry);
        ok(hr == S_OK, "CreatePathGeometry returned 0x%08lx\n", hr);
        ID2D1PathGeometry_Open(Geometry, &Sink);
        ID2D1GeometrySink_BeginFigure(Sink, Tests[i].Start, D2D1_FIGURE_BEGIN_FILLED);
        ID2D1GeometrySink_AddBezier(Sink, &Tests[i].Curve);
        ID2D1GeometrySink_EndFigure(Sink, D2D1_FIGURE_END_OPEN);
        hr = ID2D1GeometrySink_Close(Sink);
        ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
        ID2D1GeometrySink_Release(Sink);

        hr = ID2D1PathGeometry_GetBounds(Geometry, NULL, &Bounds);
        ok(hr == S_OK, "GetBounds returned 0x%08lx\n", hr);
        ok(fabsf(Bounds.left - Expected->left) < 0.01f && fabsf(Bounds.top - Expected->top) < 0.01f
           && fabsf(Bounds.right - Expected->right) < 0.01f && fabsf(Bounds.bottom - Expected->bottom) < 0.01f,
           "%u: bounds {%f, %f, %f, %f}\n", i, Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);
        hr = ID2D1PathGeometry_GetBounds(Geometry, &Transform, &Bounds);
        ok(hr == S_OK, "GetBounds returned 0x%08lx\n", hr);
        ok(fabsf(Bounds.left - (Expected->left * 2 + 5)) < 0.02f && fabsf(Bounds.top - (Expected->top * 3 + 7)) < 0.02f
           && fabsf(Bounds.right - (Expected->right * 2 + 5)) < 0.02f
           && fabsf(Bounds.bottom - (Expected->bottom * 3 + 7)) < 0.02f,
           "%u: transformed bounds {%f, %f, %f, %f}\n", i, Bounds.left, Bounds.top, Bounds.right, Bounds.bottom);
        ID2D1PathGeometry_Release(Geometry);
    }
}

START_TEST(CubicCurves)
{
    HRESULT hr;

    CoInitialize(NULL);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    ok(hr == S_OK, "D2D1CreateFactory returned 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&Wic);
    ok(hr == S_OK, "CoCreateInstance returned 0x%08lx\n", hr);
    Test_Circle(20);
    Test_Circle(60);
    Test_Circle(120);
    Test_Bounds();
    IWICImagingFactory_Release(Wic);
    ID2D1Factory_Release(Factory);
    CoUninitialize();
}
