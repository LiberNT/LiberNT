/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests Direct2D color contexts and the color context of a bitmap
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d2d1_3.h>
#include <wincodec.h>

#define PROFILE_SIZE 132

static void BuildProfile(BYTE *Profile, DWORD Model)
{
    ZeroMemory(Profile, PROFILE_SIZE);
    Profile[0] = 0;
    Profile[1] = 0;
    Profile[2] = 0;
    Profile[3] = PROFILE_SIZE;
    Profile[8] = 2;
    Profile[9] = 0x10;
    memcpy(Profile + 12, "mntr", 4);
    memcpy(Profile + 16, "RGB ", 4);
    memcpy(Profile + 20, "XYZ ", 4);
    memcpy(Profile + 36, "acsp", 4);
    Profile[52] = (BYTE)(Model >> 24);
    Profile[53] = (BYTE)(Model >> 16);
    Profile[54] = (BYTE)(Model >> 8);
    Profile[55] = (BYTE)Model;
}

static BOOL SameFactory(ID2D1ColorContext *Context, ID2D1Factory *Expected)
{
    ID2D1Factory *Factory = NULL;
    BOOL Same;

    ID2D1ColorContext_GetFactory(Context, &Factory);
    Same = Factory == Expected;
    if (Factory)
        ID2D1Factory_Release(Factory);
    return Same;
}

static BYTE *ReadProfile(ID2D1ColorContext *Context, int Label, UINT32 *Size)
{
    BYTE *Profile;
    HRESULT hr;

    *Size = ID2D1ColorContext_GetProfileSize(Context);
    ok(*Size > 128, "%d: profile size %u\n", Label, *Size);
    if (*Size <= 128 || !(Profile = calloc(1, *Size)))
        return NULL;
    hr = ID2D1ColorContext_GetProfile(Context, Profile, *Size);
    ok_hr(hr, S_OK);
    ok(((UINT32)Profile[0] << 24 | (UINT32)Profile[1] << 16 | (UINT32)Profile[2] << 8 | Profile[3]) == *Size,
       "%d: header size differs from %u\n", Label, *Size);
    ok(!memcmp(Profile + 16, "RGB ", 4), "%d: data color space %.4s\n", Label, (const char *)Profile + 16);
    ok(!memcmp(Profile + 36, "acsp", 4), "%d: signature %.4s\n", Label, (const char *)Profile + 36);
    return Profile;
}

static void TestStandardProfile(ID2D1DeviceContext *Dc, ID2D1ColorContext *Context, D2D1_COLOR_SPACE Space)
{
    ID2D1ColorContext *Second = NULL;
    BYTE *Profile, *Again;
    UINT32 Size, SecondSize;
    HRESULT hr;

    if (!(Profile = ReadProfile(Context, Space, &Size)))
        return;
    if (Space == D2D1_COLOR_SPACE_SRGB)
        ok(!memcmp(Profile + 52, "sRGB", 4), "sRGB profile model %.4s\n", (const char *)Profile + 52);

    hr = ID2D1DeviceContext_CreateColorContext(Dc, Space, NULL, 0, &Second);
    ok_hr(hr, S_OK);
    if (Second)
    {
        Again = ReadProfile(Second, Space, &SecondSize);
        ok(Again && SecondSize == Size && !memcmp(Profile, Again, Size),
           "space %d: a second context has another profile\n", Space);
        free(Again);
        ID2D1ColorContext_Release(Second);
    }
    free(Profile);
}

static void TestStandardSpace(ID2D1DeviceContext *Dc, ID2D1Factory *Factory, D2D1_COLOR_SPACE Space)
{
    ID2D1ColorContext *Context = NULL;
    ID2D1ColorContext1 *Context1 = NULL;
    ID2D1Resource *Resource = NULL;
    HRESULT hr;

    hr = ID2D1DeviceContext_CreateColorContext(Dc, Space, NULL, 0, &Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !Context)
        return;

    ok(ID2D1ColorContext_GetColorSpace(Context) == Space, "space %d: got %d\n",
       Space, ID2D1ColorContext_GetColorSpace(Context));
    ok(SameFactory(Context, Factory), "space %d: wrong factory\n", Space);
    hr = ID2D1ColorContext_QueryInterface(Context, &IID_ID2D1Resource, (void **)&Resource);
    ok_hr(hr, S_OK);
    if (Resource)
        ID2D1Resource_Release(Resource);

    hr = ID2D1ColorContext_QueryInterface(Context, &IID_ID2D1ColorContext1, (void **)&Context1);
    if (SUCCEEDED(hr) && Context1)
    {
        ok(ID2D1ColorContext1_GetColorContextType(Context1) == D2D1_COLOR_CONTEXT_TYPE_ICC,
           "space %d: type %d\n", Space, ID2D1ColorContext1_GetColorContextType(Context1));
        ok(ID2D1ColorContext1_GetDXGIColorSpace(Context1) == DXGI_COLOR_SPACE_CUSTOM,
           "space %d: DXGI space %d\n", Space, ID2D1ColorContext1_GetDXGIColorSpace(Context1));
        ID2D1ColorContext1_Release(Context1);
    }
    TestStandardProfile(Dc, Context, Space);
    ID2D1ColorContext_Release(Context);
}

static void TestCustom(ID2D1DeviceContext *Dc)
{
    ID2D1ColorContext *Context;
    BYTE Profile[PROFILE_SIZE];
    BYTE Read[PROFILE_SIZE + 8];
    HRESULT hr;
    ULONG Index;
    BOOL Zeroed;

    Context = NULL;
    hr = ID2D1DeviceContext_CreateColorContext(Dc, D2D1_COLOR_SPACE_CUSTOM, NULL, 0, &Context);
    ok_hr(hr, E_INVALIDARG);
    if (SUCCEEDED(hr) && Context)
        ID2D1ColorContext_Release(Context);

    Context = NULL;
    hr = ID2D1DeviceContext_CreateColorContext(Dc, (D2D1_COLOR_SPACE)3, NULL, 0, &Context);
    ok_hr(hr, E_INVALIDARG);
    if (SUCCEEDED(hr) && Context)
        ID2D1ColorContext_Release(Context);

    BuildProfile(Profile, 0x73524742);
    Context = NULL;
    hr = ID2D1DeviceContext_CreateColorContext(Dc, D2D1_COLOR_SPACE_CUSTOM, Profile, sizeof(Profile), &Context);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && Context)
    {
        ok(ID2D1ColorContext_GetColorSpace(Context) == D2D1_COLOR_SPACE_SRGB, "sRGB model: space %d\n",
           ID2D1ColorContext_GetColorSpace(Context));
        ID2D1ColorContext_Release(Context);
    }

    BuildProfile(Profile, 0x74657374);
    Context = NULL;
    hr = ID2D1DeviceContext_CreateColorContext(Dc, D2D1_COLOR_SPACE_CUSTOM, Profile, sizeof(Profile), &Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !Context)
        return;

    ok(ID2D1ColorContext_GetColorSpace(Context) == D2D1_COLOR_SPACE_CUSTOM, "other model: space %d\n",
       ID2D1ColorContext_GetColorSpace(Context));
    ok(ID2D1ColorContext_GetProfileSize(Context) == sizeof(Profile), "profile size %u\n",
       ID2D1ColorContext_GetProfileSize(Context));

    memset(Read, 0xcc, sizeof(Read));
    hr = ID2D1ColorContext_GetProfile(Context, Read, sizeof(Read));
    ok_hr(hr, S_OK);
    ok(!memcmp(Read, Profile, sizeof(Profile)), "profile bytes differ\n");

    memset(Read, 0xcc, sizeof(Read));
    hr = ID2D1ColorContext_GetProfile(Context, Read, sizeof(Profile) - 1);
    ok_hr(hr, D2DERR_INSUFFICIENT_BUFFER);
    Zeroed = TRUE;
    for (Index = 0; Index < sizeof(Profile) - 1; Index++)
    {
        if (Read[Index])
            Zeroed = FALSE;
    }
    ok(Zeroed, "a short buffer is not zeroed\n");
    ok(Read[sizeof(Profile) - 1] == 0xcc, "byte past the buffer written\n");
    ID2D1ColorContext_Release(Context);
}

static void TestBitmap(ID2D1DeviceContext *Dc)
{
    D2D1_BITMAP_PROPERTIES1 Props = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f,
                                      D2D1_BITMAP_OPTIONS_NONE, NULL };
    D2D1_SIZE_U Size = { 4, 4 };
    ID2D1ColorContext *Context = NULL;
    ID2D1ColorContext *Got;
    ID2D1Bitmap1 *Bitmap = NULL;
    HRESULT hr;

    hr = ID2D1DeviceContext_CreateBitmap(Dc, Size, NULL, 0, &Props, &Bitmap);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && Bitmap)
    {
        Got = (ID2D1ColorContext *)(ULONG_PTR)1;
        ID2D1Bitmap1_GetColorContext(Bitmap, &Got);
        ok(Got == NULL, "default bitmap color context %p\n", Got);
        ID2D1Bitmap1_Release(Bitmap);
    }

    hr = ID2D1DeviceContext_CreateColorContext(Dc, D2D1_COLOR_SPACE_SRGB, NULL, 0, &Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr) || !Context)
        return;

    Props.colorContext = Context;
    Bitmap = NULL;
    hr = ID2D1DeviceContext_CreateBitmap(Dc, Size, NULL, 0, &Props, &Bitmap);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && Bitmap)
    {
        Got = NULL;
        ID2D1Bitmap1_GetColorContext(Bitmap, &Got);
        ok(Got != NULL, "bitmap has no color context\n");
        if (Got)
        {
            ok(ID2D1ColorContext_GetColorSpace(Got) == D2D1_COLOR_SPACE_SRGB, "bitmap color space %d\n",
               ID2D1ColorContext_GetColorSpace(Got));
            ID2D1ColorContext_Release(Got);
        }
        ID2D1Bitmap1_Release(Bitmap);
    }
    ID2D1ColorContext_Release(Context);
}

static void TestWicExif(ID2D1DeviceContext *Dc, IWICImagingFactory *Wic, UINT Exif, D2D1_COLOR_SPACE Space)
{
    IWICColorContext *WicContext = NULL;
    ID2D1ColorContext1 *Context1 = NULL;
    ID2D1ColorContext *Context = NULL;
    BYTE *Profile;
    UINT32 Size;
    HRESULT hr;

    hr = IWICImagingFactory_CreateColorContext(Wic, &WicContext);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = IWICColorContext_InitializeFromExifColorSpace(WicContext, Exif);
    ok_hr(hr, S_OK);
    hr = ID2D1DeviceContext_CreateColorContextFromWicColorContext(Dc, WicContext, &Context);
    ok(hr == S_OK, "EXIF %u: CreateColorContextFromWicColorContext returned %#lx\n", Exif, hr);
    IWICColorContext_Release(WicContext);
    if (FAILED(hr) || !Context)
        return;

    ok(ID2D1ColorContext_GetColorSpace(Context) == Space, "EXIF %u: space %d\n", Exif,
       ID2D1ColorContext_GetColorSpace(Context));
    hr = ID2D1ColorContext_QueryInterface(Context, &IID_ID2D1ColorContext1, (void **)&Context1);
    ok_hr(hr, S_OK);
    if (Context1)
    {
        ok(ID2D1ColorContext1_GetColorContextType(Context1) == D2D1_COLOR_CONTEXT_TYPE_ICC, "EXIF %u: type %d\n",
           Exif, ID2D1ColorContext1_GetColorContextType(Context1));
        ID2D1ColorContext1_Release(Context1);
    }

    Profile = ReadProfile(Context, Exif, &Size);
    free(Profile);
    ID2D1ColorContext_Release(Context);
}

static void TestDxgiSpace(ID2D1DeviceContext *Dc)
{
    ID2D1DeviceContext5 *Dc5 = NULL;
    ID2D1ColorContext1 *Context = NULL;
    HRESULT hr;

    hr = ID2D1DeviceContext_QueryInterface(Dc, &IID_ID2D1DeviceContext5, (void **)&Dc5);
    if (FAILED(hr) || !Dc5)
    {
        skip("No ID2D1DeviceContext5\n");
        return;
    }

    hr = ID2D1DeviceContext5_CreateColorContextFromDxgiColorSpace(Dc5, DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709, &Context);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && Context)
    {
        ok(ID2D1ColorContext1_GetColorContextType(Context) == D2D1_COLOR_CONTEXT_TYPE_DXGI, "type %d\n",
           ID2D1ColorContext1_GetColorContextType(Context));
        ok(ID2D1ColorContext1_GetDXGIColorSpace(Context) == DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709,
           "DXGI space %d\n", ID2D1ColorContext1_GetDXGIColorSpace(Context));
        ID2D1ColorContext1_Release(Context);
    }
    ID2D1DeviceContext5_Release(Dc5);
}

START_TEST(ColorContext)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = { D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                            { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
                                            0.0f, 0.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT };
    ID2D1DeviceContext *Dc = NULL;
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
    if (SUCCEEDED(hr))
        hr = ID2D1RenderTarget_QueryInterface(Target, &IID_ID2D1DeviceContext, (void **)&Dc);
    if (FAILED(hr) || !Dc)
    {
        skip("No device context, hr %#lx\n", hr);
    }
    else
    {
        TestStandardSpace(Dc, Factory, D2D1_COLOR_SPACE_SRGB);
        TestStandardSpace(Dc, Factory, D2D1_COLOR_SPACE_SCRGB);
        TestCustom(Dc);
        TestBitmap(Dc);
        TestDxgiSpace(Dc);
        TestWicExif(Dc, Wic, 1, D2D1_COLOR_SPACE_SRGB);
        TestWicExif(Dc, Wic, 2, D2D1_COLOR_SPACE_CUSTOM);
        ID2D1DeviceContext_Release(Dc);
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
