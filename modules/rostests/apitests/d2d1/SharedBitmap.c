/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests bitmaps shared with a WIC bitmap lock or with another bitmap
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define WIDL_C_INLINE_WRAPPERS
#include <apitest.h>
#include <initguid.h>
#include <d2d1.h>
#include <wincodec.h>

#define SIDE 4

static const UINT32 SourcePixels[SIDE * SIDE] =
{
    0xff0000ff, 0xff00ff00, 0xffff0000, 0xff808080,
    0xff102030, 0xff405060, 0xff708090, 0xffa0b0c0,
    0x80000080, 0x80008000, 0x80800000, 0x80404040,
    0xffffffff, 0xff000000, 0xff123456, 0xff654321,
};

static IWICBitmap *CreateWicBitmap(IWICImagingFactory *Wic, const UINT32 *Pixels)
{
    IWICBitmap *Bitmap = NULL;
    HRESULT hr;

    hr = IWICImagingFactory_CreateBitmapFromMemory(Wic, SIDE, SIDE, &GUID_WICPixelFormat32bppPBGRA, SIDE * 4,
                                                   sizeof(SourcePixels), (BYTE *)Pixels, &Bitmap);
    ok(hr == S_OK, "CreateBitmapFromMemory returned 0x%08lx\n", hr);
    return Bitmap;
}

static ID2D1RenderTarget *CreateTarget(ID2D1Factory *Factory, IWICBitmap *Bitmap)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = { D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                            { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
                                            0.0f, 0.0f, D2D1_RENDER_TARGET_USAGE_NONE,
                                            D2D1_FEATURE_LEVEL_DEFAULT };
    ID2D1RenderTarget *Target = NULL;
    HRESULT hr;

    hr = ID2D1Factory_CreateWicBitmapRenderTarget(Factory, Bitmap, &Props, &Target);
    ok(hr == S_OK, "CreateWicBitmapRenderTarget returned 0x%08lx\n", hr);
    return Target;
}

static void CheckPixels(IWICBitmap *Bitmap, UINT32 Alpha, const char *Name)
{
    WICRect Rect = { 0, 0, SIDE, SIDE };
    IWICBitmapLock *Lock;
    UINT Stride, Size, X, Y;
    BYTE *Data;
    HRESULT hr;

    hr = IWICBitmap_Lock(Bitmap, &Rect, WICBitmapLockRead, &Lock);
    ok(hr == S_OK, "Lock returned 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IWICBitmapLock_GetStride(Lock, &Stride);
    ok(hr == S_OK, "GetStride returned 0x%08lx\n", hr);
    hr = IWICBitmapLock_GetDataPointer(Lock, &Size, &Data);
    ok(hr == S_OK, "GetDataPointer returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        for (Y = 0; Y < SIDE; Y++)
        {
            for (X = 0; X < SIDE; X++)
            {
                UINT32 Pixel = *(const UINT32 *)(Data + Y * Stride + X * 4);

                ok(Pixel == (SourcePixels[Y * SIDE + X] | Alpha), "%s: pixel (%u,%u) is 0x%08x, expected 0x%08x\n", Name,
                   X, Y, Pixel, SourcePixels[Y * SIDE + X] | Alpha);
            }
        }
    }
    IWICBitmapLock_Release(Lock);
}

static void TestShareLock(ID2D1Factory *Factory, IWICImagingFactory *Wic)
{
    static const UINT32 Black[SIDE * SIDE];
    D2D1_BITMAP_PROPERTIES OtherFormat = { { DXGI_FORMAT_R8G8B8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 0.0f, 0.0f };
    D2D1_BITMAP_PROPERTIES OtherAlpha = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE }, 0.0f, 0.0f };
    D2D1_COLOR_F Clear = { 0.0f, 0.0f, 0.0f, 0.0f };
    WICRect Rect = { 0, 0, SIDE, SIDE };
    IWICBitmap *Source, *Destination;
    ID2D1RenderTarget *Target = NULL;
    D2D1_PIXEL_FORMAT Format;
    IWICBitmapLock *Lock;
    ID2D1Bitmap *Bitmap;
    BOOL Drawn = FALSE;
    D2D1_SIZE_U Size;
    HRESULT hr;

    Source = CreateWicBitmap(Wic, SourcePixels);
    Destination = CreateWicBitmap(Wic, Black);
    if (!Source || !Destination)
        goto Cleanup;
    Target = CreateTarget(Factory, Destination);
    if (!Target)
        goto Cleanup;

    hr = IWICBitmap_Lock(Source, &Rect, WICBitmapLockRead, &Lock);
    ok(hr == S_OK, "Lock returned 0x%08lx\n", hr);
    if (FAILED(hr))
        goto Cleanup;

    Bitmap = NULL;
    hr = ID2D1RenderTarget_CreateSharedBitmap(Target, &IID_IWICBitmapLock, Lock, &OtherFormat, &Bitmap);
    ok(FAILED(hr), "another format: CreateSharedBitmap returned 0x%08lx\n", hr);
    if (Bitmap)
        ID2D1Bitmap_Release(Bitmap);

    Bitmap = NULL;
    hr = ID2D1RenderTarget_CreateSharedBitmap(Target, &IID_IWICBitmapLock, Lock, &OtherAlpha, &Bitmap);
    ok(hr == S_OK, "another alpha mode: CreateSharedBitmap returned 0x%08lx\n", hr);
    if (Bitmap)
    {
        Format = ID2D1Bitmap_GetPixelFormat(Bitmap);
        ok(Format.alphaMode == D2D1_ALPHA_MODE_IGNORE, "alpha mode is %u\n", Format.alphaMode);
        ID2D1Bitmap_Release(Bitmap);
    }

    Bitmap = NULL;
    hr = ID2D1RenderTarget_CreateSharedBitmap(Target, &IID_IWICBitmapLock, Lock, NULL, &Bitmap);
    ok(hr == S_OK, "CreateSharedBitmap returned 0x%08lx\n", hr);
    if (Bitmap)
    {
        Size = ID2D1Bitmap_GetPixelSize(Bitmap);
        ok(Size.width == SIDE && Size.height == SIDE, "size is %ux%u\n", Size.width, Size.height);
        Format = ID2D1Bitmap_GetPixelFormat(Bitmap);
        ok(Format.format == DXGI_FORMAT_B8G8R8A8_UNORM, "format is %u\n", Format.format);
        ok(Format.alphaMode == D2D1_ALPHA_MODE_PREMULTIPLIED, "alpha mode is %u\n", Format.alphaMode);

        ID2D1RenderTarget_BeginDraw(Target);
        ID2D1RenderTarget_Clear(Target, &Clear);
        ID2D1RenderTarget_DrawBitmap(Target, Bitmap, NULL, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR,
                                     NULL);
        hr = ID2D1RenderTarget_EndDraw(Target, NULL, NULL);
        ok(hr == S_OK, "EndDraw returned 0x%08lx\n", hr);
        Drawn = SUCCEEDED(hr);
        ID2D1Bitmap_Release(Bitmap);
    }
    IWICBitmapLock_Release(Lock);
    if (Drawn)
        CheckPixels(Destination, 0, "lock");

Cleanup:
    if (Target)
        ID2D1RenderTarget_Release(Target);
    if (Destination)
        IWICBitmap_Release(Destination);
    if (Source)
        IWICBitmap_Release(Source);
}

static void DrawShared(ID2D1RenderTarget *Target, IWICBitmap *Destination, ID2D1Bitmap *Source,
                       const D2D1_BITMAP_PROPERTIES *Properties, UINT32 Alpha, const char *Name)
{
    D2D1_COLOR_F Clear = { 0.0f, 0.0f, 0.0f, 0.0f };
    D2D1_PIXEL_FORMAT Format;
    ID2D1Bitmap *Bitmap = NULL;
    HRESULT hr;

    hr = ID2D1RenderTarget_CreateSharedBitmap(Target, &IID_ID2D1Bitmap, Source, Properties, &Bitmap);
    ok(hr == S_OK, "%s: CreateSharedBitmap returned 0x%08lx\n", Name, hr);
    if (!Bitmap)
        return;
    Format = ID2D1Bitmap_GetPixelFormat(Bitmap);
    ok(Format.alphaMode == (Alpha ? D2D1_ALPHA_MODE_IGNORE : D2D1_ALPHA_MODE_PREMULTIPLIED), "%s: alpha mode is %u\n",
       Name, Format.alphaMode);

    ID2D1RenderTarget_BeginDraw(Target);
    ID2D1RenderTarget_Clear(Target, &Clear);
    ID2D1RenderTarget_DrawBitmap(Target, Bitmap, NULL, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR, NULL);
    hr = ID2D1RenderTarget_EndDraw(Target, NULL, NULL);
    ok(hr == S_OK, "%s: EndDraw returned 0x%08lx\n", Name, hr);
    ID2D1Bitmap_Release(Bitmap);
    CheckPixels(Destination, Alpha, Name);
}

static void TestShareBitmap(ID2D1Factory *Factory, IWICImagingFactory *Wic)
{
    static const UINT32 Black[SIDE * SIDE];
    D2D1_BITMAP_PROPERTIES Same = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED }, 96.0f, 96.0f };
    D2D1_BITMAP_PROPERTIES Opaque = { { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE }, 96.0f, 96.0f };
    D2D1_SIZE_U Size = { SIDE, SIDE };
    ID2D1BitmapRenderTarget *Compatible;
    ID2D1Bitmap *Source = NULL;
    ID2D1RenderTarget *Target;
    IWICBitmap *Destination;
    HRESULT hr;

    Destination = CreateWicBitmap(Wic, Black);
    if (!Destination)
        return;
    Target = CreateTarget(Factory, Destination);
    if (!Target)
    {
        IWICBitmap_Release(Destination);
        return;
    }

    hr = ID2D1RenderTarget_CreateBitmap(Target, Size, SourcePixels, SIDE * 4, &Same, &Source);
    ok(hr == S_OK, "CreateBitmap returned 0x%08lx\n", hr);
    if (Source)
    {
        DrawShared(Target, Destination, Source, NULL, 0, "bitmap, no properties");
        DrawShared(Target, Destination, Source, &Same, 0, "bitmap, same format");
        DrawShared(Target, Destination, Source, &Opaque, 0xff000000, "bitmap, ignored alpha");
    }

    hr = ID2D1RenderTarget_CreateCompatibleRenderTarget(Target, NULL, &Size, NULL,
                                                        D2D1_COMPATIBLE_RENDER_TARGET_OPTIONS_NONE, &Compatible);
    ok(hr == S_OK, "CreateCompatibleRenderTarget returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ID2D1Bitmap *Drawn = NULL;

        hr = ID2D1BitmapRenderTarget_GetBitmap(Compatible, &Drawn);
        ok(hr == S_OK, "GetBitmap returned 0x%08lx\n", hr);
        if (Drawn)
        {
            hr = ID2D1Bitmap_CopyFromMemory(Drawn, NULL, SourcePixels, SIDE * 4);
            ok(hr == S_OK, "CopyFromMemory returned 0x%08lx\n", hr);
            DrawShared(Target, Destination, Drawn, &Opaque, 0xff000000, "render target, ignored alpha");
        }
        if (Drawn)
            ID2D1Bitmap_Release(Drawn);
        ID2D1BitmapRenderTarget_Release(Compatible);
    }

    if (Source)
        ID2D1Bitmap_Release(Source);
    ID2D1RenderTarget_Release(Target);
    IWICBitmap_Release(Destination);
}

START_TEST(SharedBitmap)
{
    IWICImagingFactory *Wic = NULL;
    ID2D1Factory *Factory = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(hr == S_OK, "CoInitializeEx returned 0x%08lx\n", hr);
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&Wic);
    ok(hr == S_OK, "CoCreateInstance(WICImagingFactory) returned 0x%08lx\n", hr);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    ok(hr == S_OK, "D2D1CreateFactory returned 0x%08lx\n", hr);
    if (Wic && Factory)
    {
        TestShareLock(Factory, Wic);
        TestShareBitmap(Factory, Wic);
    }
    if (Factory)
        ID2D1Factory_Release(Factory);
    if (Wic)
        IWICImagingFactory_Release(Wic);
    CoUninitialize();
}
