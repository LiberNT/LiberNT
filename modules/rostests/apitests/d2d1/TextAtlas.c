/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the memory and rendering of cached text in Direct2D render targets
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <psapi.h>

#define TARGET_COUNT 10
#define TARGET_WIDTH 256
#define TARGET_HEIGHT 64
#define COMMIT_LIMIT (24 * 1024 * 1024)
#define FILLER_RUNS 200

typedef struct _TEXT_TARGET
{
    IWICBitmap *Bitmap;
    ID2D1RenderTarget *Target;
} TEXT_TARGET;

static BOOL CreateTextTarget(ID2D1Factory *Factory, IWICImagingFactory *Wic, TEXT_TARGET *Text)
{
    D2D1_RENDER_TARGET_PROPERTIES Props = { D2D1_RENDER_TARGET_TYPE_SOFTWARE,
                                            { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED },
                                            0.0f, 0.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT };
    HRESULT hr;

    ZeroMemory(Text, sizeof(*Text));
    hr = IWICImagingFactory_CreateBitmap(Wic, TARGET_WIDTH, TARGET_HEIGHT, &GUID_WICPixelFormat32bppPBGRA,
                                         WICBitmapCacheOnLoad, &Text->Bitmap);
    if (FAILED(hr))
        return FALSE;
    hr = ID2D1Factory_CreateWicBitmapRenderTarget(Factory, Text->Bitmap, &Props, &Text->Target);
    return SUCCEEDED(hr);
}

static void DestroyTextTarget(TEXT_TARGET *Text)
{
    if (Text->Target)
        ID2D1RenderTarget_Release(Text->Target);
    if (Text->Bitmap)
        IWICBitmap_Release(Text->Bitmap);
}

static HRESULT DrawRun(TEXT_TARGET *Text, IDWriteTextFormat *Format, ID2D1Brush *Brush, PCWSTR String, float Y)
{
    D2D1_COLOR_F White = { 1.0f, 1.0f, 1.0f, 1.0f };
    D2D1_RECT_F Rect = { 0.0f, Y, (float)TARGET_WIDTH, Y + 48.0f };

    ID2D1RenderTarget_BeginDraw(Text->Target);
    ID2D1RenderTarget_Clear(Text->Target, &White);
    ID2D1RenderTarget_DrawText(Text->Target, String, (UINT32)wcslen(String), Format, &Rect, Brush,
                               D2D1_DRAW_TEXT_OPTIONS_NONE, DWRITE_MEASURING_MODE_NATURAL);
    return ID2D1RenderTarget_EndDraw(Text->Target, NULL, NULL);
}

static BOOL CopyPixels(IWICBitmap *Bitmap, BYTE *Pixels)
{
    WICRect Rect = { 0, 0, TARGET_WIDTH, TARGET_HEIGHT };

    return SUCCEEDED(IWICBitmap_CopyPixels(Bitmap, &Rect, TARGET_WIDTH * 4, TARGET_WIDTH * TARGET_HEIGHT * 4, Pixels));
}

static ULONG CountInk(const BYTE *Pixels)
{
    ULONG Index;
    ULONG Ink = 0;

    for (Index = 0; Index < TARGET_WIDTH * TARGET_HEIGHT * 4; Index += 4)
    {
        if (Pixels[Index] < 0x80)
            Ink++;
    }
    return Ink;
}

static SIZE_T GetCommit(void)
{
    PROCESS_MEMORY_COUNTERS Counters;

    ZeroMemory(&Counters, sizeof(Counters));
    Counters.cb = sizeof(Counters);
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &Counters, sizeof(Counters)))
        return 0;
    return Counters.PagefileUsage;
}

static void TestCommit(ID2D1Factory *Factory, IWICImagingFactory *Wic, IDWriteTextFormat *Format)
{
    D2D1_COLOR_F Black = { 0.0f, 0.0f, 0.0f, 1.0f };
    TEXT_TARGET Targets[TARGET_COUNT + 1];
    ID2D1SolidColorBrush *Brush;
    SIZE_T Before = 0;
    SIZE_T After;
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index <= TARGET_COUNT; Index++)
    {
        if (Index == 1)
            Before = GetCommit();
        if (!CreateTextTarget(Factory, Wic, &Targets[Index]))
        {
            skip("Cannot create render target %lu\n", Index);
            DestroyTextTarget(&Targets[Index]);
            while (Index--)
                DestroyTextTarget(&Targets[Index]);
            return;
        }
        Brush = NULL;
        hr = ID2D1RenderTarget_CreateSolidColorBrush(Targets[Index].Target, &Black, NULL, &Brush);
        ok_hr(hr, S_OK);
        if (Brush)
        {
            hr = DrawRun(&Targets[Index], Format, (ID2D1Brush *)Brush, L"Install", 8.0f);
            ok_hr(hr, S_OK);
            ID2D1SolidColorBrush_Release(Brush);
        }
    }

    After = GetCommit();
    ok(Before != 0, "GetProcessMemoryInfo failed with %lu\n", GetLastError());
    ok(After - Before < COMMIT_LIMIT, "%u render targets with one run each commit %Iu bytes\n",
       TARGET_COUNT, (size_t)(After - Before));

    for (Index = 0; Index <= TARGET_COUNT; Index++)
        DestroyTextTarget(&Targets[Index]);
}

static void TestGrowth(ID2D1Factory *Factory, IWICImagingFactory *Wic, IDWriteTextFormat *Format)
{
    D2D1_COLOR_F Black = { 0.0f, 0.0f, 0.0f, 1.0f };
    static BYTE First[TARGET_WIDTH * TARGET_HEIGHT * 4];
    static BYTE Again[TARGET_WIDTH * TARGET_HEIGHT * 4];
    ID2D1SolidColorBrush *Brush = NULL;
    TEXT_TARGET Text;
    WCHAR String[32];
    ULONG Index;
    HRESULT hr;

    if (!CreateTextTarget(Factory, Wic, &Text))
    {
        skip("Cannot create a render target\n");
        DestroyTextTarget(&Text);
        return;
    }
    hr = ID2D1RenderTarget_CreateSolidColorBrush(Text.Target, &Black, NULL, &Brush);
    ok_hr(hr, S_OK);
    if (!Brush)
    {
        DestroyTextTarget(&Text);
        return;
    }

    hr = DrawRun(&Text, Format, (ID2D1Brush *)Brush, L"Cached text run", 8.0f);
    ok_hr(hr, S_OK);
    ok(CopyPixels(Text.Bitmap, First), "CopyPixels failed\n");
    ok(CountInk(First) > 50, "the first run drew %lu dark pixels\n", CountInk(First));

    for (Index = 0; Index < FILLER_RUNS; Index++)
    {
        ZeroMemory(String, sizeof(String));
        _snwprintf(String, ARRAYSIZE(String) - 1, L"Filler %lu wide", Index * 7919);
        hr = DrawRun(&Text, Format, (ID2D1Brush *)Brush, String, (float)(Index % 5));
        if (FAILED(hr))
            break;
    }
    ok_hr(hr, S_OK);

    hr = DrawRun(&Text, Format, (ID2D1Brush *)Brush, L"Cached text run", 8.0f);
    ok_hr(hr, S_OK);
    ok(CopyPixels(Text.Bitmap, Again), "CopyPixels failed\n");
    ok(!memcmp(First, Again, sizeof(First)), "the cached run changed after other runs (%lu, then %lu dark pixels)\n",
       CountInk(First), CountInk(Again));

    ID2D1SolidColorBrush_Release(Brush);
    DestroyTextTarget(&Text);
}

START_TEST(TextAtlas)
{
    IDWriteTextFormat *Format = NULL;
    IDWriteFactory *DWrite = NULL;
    IWICImagingFactory *Wic = NULL;
    ID2D1Factory *Factory = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                              (void **)&Wic);
    if (SUCCEEDED(hr))
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, &IID_IDWriteFactory, (IUnknown **)&DWrite);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory_CreateTextFormat(DWrite, L"Arial", NULL, DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 28.0f, L"",
                                             &Format);
    if (FAILED(hr))
    {
        skip("Cannot set up Direct2D text, hr %#lx\n", hr);
    }
    else
    {
        TestCommit(Factory, Wic, Format);
        TestGrowth(Factory, Wic, Format);
    }

    if (Format)
        IDWriteTextFormat_Release(Format);
    if (DWrite)
        IDWriteFactory_Release(DWrite);
    if (Wic)
        IWICImagingFactory_Release(Wic);
    if (Factory)
        ID2D1Factory_Release(Factory);
    CoUninitialize();
}
