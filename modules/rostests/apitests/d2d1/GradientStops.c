/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests ID2D1GradientStopCollection1 on collections created by a render target
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d2d1_1.h>
#include <wincodec.h>
#include <math.h>

static const D2D1_GRADIENT_STOP Stops[] =
{
    { 0.0f, { 0.5f, 0.25f, 1.0f, 0.5f } },
    { 1.0f, { 0.2f, 0.8f, 0.0f, 1.0f } },
};

static float SrgbToLinear(float Value)
{
    if (Value <= 0.04045f)
        return Value / 12.92f;
    return powf((Value + 0.055f) / 1.055f, 2.4f);
}

static BOOL Near(float Left, float Right)
{
    return fabsf(Left - Right) < 0.001f;
}

static void TestStops1(ID2D1GradientStopCollection1 *Collection, D2D1_GAMMA Gamma)
{
    D2D1_GRADIENT_STOP Out[ARRAYSIZE(Stops) + 1];
    D2D1_GRADIENT_STOP Expected;
    static const BYTE Zero[sizeof(D2D1_GRADIENT_STOP)];
    UINT32 Index;

    memset(Out, 0xcc, sizeof(Out));
    ID2D1GradientStopCollection1_GetGradientStops1(Collection, Out, ARRAYSIZE(Out));
    for (Index = 0; Index < ARRAYSIZE(Stops); Index++)
    {
        Expected = Stops[Index];
        if (Gamma == D2D1_GAMMA_1_0)
        {
            Expected.color.r = SrgbToLinear(Expected.color.r);
            Expected.color.g = SrgbToLinear(Expected.color.g);
            Expected.color.b = SrgbToLinear(Expected.color.b);
        }
        ok(Out[Index].position == Expected.position, "gamma %d stop %u: position %f\n", Gamma, Index,
           Out[Index].position);
        ok(Near(Out[Index].color.r, Expected.color.r) && Near(Out[Index].color.g, Expected.color.g) &&
           Near(Out[Index].color.b, Expected.color.b) && Out[Index].color.a == Expected.color.a,
           "gamma %d stop %u: color %f %f %f %f, expected %f %f %f %f\n", Gamma, Index, Out[Index].color.r,
           Out[Index].color.g, Out[Index].color.b, Out[Index].color.a, Expected.color.r, Expected.color.g,
           Expected.color.b, Expected.color.a);
    }
    ok(!memcmp(&Out[ARRAYSIZE(Stops)], Zero, sizeof(Zero)), "gamma %d: the stop past the collection was not cleared\n",
       Gamma);
}

static void TestCollection(ID2D1RenderTarget *Target, D2D1_GAMMA Gamma)
{
    ID2D1GradientStopCollection1 *Collection1 = NULL;
    ID2D1GradientStopCollection *Collection = NULL;
    D2D1_COLOR_INTERPOLATION_MODE Mode;
    HRESULT hr;

    hr = ID2D1RenderTarget_CreateGradientStopCollection(Target, Stops, ARRAYSIZE(Stops), Gamma,
                                                        D2D1_EXTEND_MODE_MIRROR, &Collection);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    hr = ID2D1GradientStopCollection_QueryInterface(Collection, &IID_ID2D1GradientStopCollection1, (void **)&Collection1);
    ok(hr == S_OK, "gamma %d: ID2D1GradientStopCollection1 returned %#lx\n", Gamma, hr);
    if (SUCCEEDED(hr))
    {
        ok(ID2D1GradientStopCollection1_GetGradientStopCount(Collection1) == ARRAYSIZE(Stops), "gamma %d: wrong count\n",
           Gamma);
        ok(ID2D1GradientStopCollection1_GetColorInterpolationGamma(Collection1) == Gamma, "gamma %d: wrong gamma\n",
           Gamma);
        ok(ID2D1GradientStopCollection1_GetExtendMode(Collection1) == D2D1_EXTEND_MODE_MIRROR,
           "gamma %d: wrong extend mode\n", Gamma);
        ok(ID2D1GradientStopCollection1_GetPreInterpolationSpace(Collection1) ==
               (Gamma == D2D1_GAMMA_1_0 ? D2D1_COLOR_SPACE_SCRGB : D2D1_COLOR_SPACE_SRGB),
           "gamma %d: pre-interpolation space %d\n", Gamma,
           ID2D1GradientStopCollection1_GetPreInterpolationSpace(Collection1));
        ok(ID2D1GradientStopCollection1_GetPostInterpolationSpace(Collection1) == D2D1_COLOR_SPACE_SRGB,
           "gamma %d: post-interpolation space %d\n", Gamma,
           ID2D1GradientStopCollection1_GetPostInterpolationSpace(Collection1));
        ok(ID2D1GradientStopCollection1_GetBufferPrecision(Collection1) == D2D1_BUFFER_PRECISION_8BPC_UNORM,
           "gamma %d: buffer precision %d\n", Gamma, ID2D1GradientStopCollection1_GetBufferPrecision(Collection1));
        Mode = ID2D1GradientStopCollection1_GetColorInterpolationMode(Collection1);
        ok(Mode == D2D1_COLOR_INTERPOLATION_MODE_STRAIGHT || Mode == D2D1_COLOR_INTERPOLATION_MODE_PREMULTIPLIED,
           "gamma %d: interpolation mode %d\n", Gamma, Mode);
        TestStops1(Collection1, Gamma);
        ID2D1GradientStopCollection1_Release(Collection1);
    }
    ID2D1GradientStopCollection_Release(Collection);
}

START_TEST(GradientStops)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = { D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                            { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
                                            0.0f, 0.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT };
    ID2D1RenderTarget *Target = NULL;
    IWICImagingFactory *Wic = NULL;
    ID2D1Factory *Factory = NULL;
    IWICBitmap *Bitmap = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                              (void **)&Wic);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateBitmap(Wic, 16, 16, &GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad,
                                             &Bitmap);
    if (SUCCEEDED(hr))
        hr = ID2D1Factory_CreateWicBitmapRenderTarget(Factory, Bitmap, &Props, &Target);
    if (FAILED(hr))
    {
        skip("No render target, hr %#lx\n", hr);
    }
    else
    {
        TestCollection(Target, D2D1_GAMMA_2_2);
        TestCollection(Target, D2D1_GAMMA_1_0);
    }

    if (Target)
        ID2D1RenderTarget_Release(Target);
    if (Bitmap)
        IWICBitmap_Release(Bitmap);
    if (Wic)
        IWICImagingFactory_Release(Wic);
    if (Factory)
        ID2D1Factory_Release(Factory);
    CoUninitialize();
}
