/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test per-channel ClearType blending on Direct2D WIC render targets
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>

#define TEST_WIDTH 64
#define TEST_HEIGHT 40

static BOOL WriteCoverageFont(WCHAR *Path)
{
    WCHAR Directory[MAX_PATH];
    HGLOBAL Resource;
    HRSRC Info;
    HANDLE File;
    const void *Data;
    DWORD Length, Written = 0;

    Length = GetTempPathW(ARRAYSIZE(Directory), Directory);
    Info = FindResourceW(NULL, MAKEINTRESOURCEW(1), (LPCWSTR)RT_RCDATA);
    if (!Length || Length >= ARRAYSIZE(Directory) || !Info)
        return FALSE;
    Length = SizeofResource(NULL, Info);
    Resource = LoadResource(NULL, Info);
    Data = Resource ? LockResource(Resource) : NULL;
    if (!Data || !Length || !GetTempFileNameW(Directory, L"d2d", 0, Path))
        return FALSE;
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, Data, Length, &Written, NULL);
    CloseHandle(File);
    return Written == Length;
}

static void TestClearTypeTarget(ID2D1Factory *Factory, IWICImagingFactory *Wic, IDWriteFactory *DWrite,
                                const DWRITE_GLYPH_RUN *Run, D2D1_ALPHA_MODE Alpha)
{
    static const D2D1_COLOR_F White = {1.0f, 1.0f, 1.0f, 1.0f}, Black = {0.0f, 0.0f, 0.0f, 1.0f};
    static const D2D1_POINT_2F Origin = {8.25f, 25.25f};
    static const struct
    {
        FLOAT Level;
        DWRITE_PIXEL_GEOMETRY Geometry;
        D2D1_TEXT_ANTIALIAS_MODE Antialias;
    }
    Modes[] =
    {
        {0.0f, DWRITE_PIXEL_GEOMETRY_RGB, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE},
        {0.5f, DWRITE_PIXEL_GEOMETRY_RGB, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE},
        {1.0f, DWRITE_PIXEL_GEOMETRY_RGB, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE},
        {1.0f, DWRITE_PIXEL_GEOMETRY_BGR, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE},
        {1.0f, DWRITE_PIXEL_GEOMETRY_RGB, D2D1_TEXT_ANTIALIAS_MODE_DEFAULT},
        {1.0f, DWRITE_PIXEL_GEOMETRY_FLAT, D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE},
    };
    static const WICRect Rect = {0, 0, TEST_WIDTH, TEST_HEIGHT};
    D2D1_RENDER_TARGET_PROPERTIES Props =
    {
        D2D1_RENDER_TARGET_TYPE_SOFTWARE, {DXGI_FORMAT_B8G8R8A8_UNORM, Alpha},
        96.0f, 96.0f, D2D1_RENDER_TARGET_USAGE_NONE, D2D1_FEATURE_LEVEL_DEFAULT,
    };
    const WICPixelFormatGUID *Format = Alpha == D2D1_ALPHA_MODE_IGNORE ?
            &GUID_WICPixelFormat32bppBGR : &GUID_WICPixelFormat32bppPBGRA;
    ID2D1SolidColorBrush *Brush = NULL;
    ID2D1RenderTarget *Target = NULL;
    IWICBitmap *Bitmap = NULL;
    BYTE Pixels[TEST_WIDTH * TEST_HEIGHT * 4];
    BYTE RgbPixels[sizeof(Pixels)];
    UINT Chroma[ARRAYSIZE(Modes)] = {0};
    UINT Index, Offset, Mismatches = 0, FlatMismatches = 0;
    HRESULT hr;

    hr = IWICImagingFactory_CreateBitmap(Wic, TEST_WIDTH, TEST_HEIGHT, Format, WICBitmapCacheOnLoad, &Bitmap);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto done;
    hr = ID2D1Factory_CreateWicBitmapRenderTarget(Factory, Bitmap, &Props, &Target);
    if (hr == DXGI_ERROR_UNSUPPORTED)
    {
        skip("Software render target unavailable with alpha mode %u: %#lx\n", Alpha, hr);
        goto done;
    }
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto done;
    hr = ID2D1RenderTarget_CreateSolidColorBrush(Target, &Black, NULL, &Brush);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto done;
    for (Index = 0; Index < ARRAYSIZE(Modes); ++Index)
    {
        IDWriteRenderingParams *Params;
        BOOL Ink = FALSE;

        hr = IDWriteFactory_CreateCustomRenderingParams(DWrite, 1.8f, 1.0f, Modes[Index].Level,
                Modes[Index].Geometry, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, &Params);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto done;
        ID2D1RenderTarget_SetTextRenderingParams(Target, Params);
        ID2D1RenderTarget_SetTextAntialiasMode(Target, Modes[Index].Antialias);
        IDWriteRenderingParams_Release(Params);
        if (Modes[Index].Geometry == DWRITE_PIXEL_GEOMETRY_FLAT)
        {
            IDWriteRenderingParams *Readback = NULL;

            ID2D1RenderTarget_GetTextRenderingParams(Target, &Readback);
            ok(Readback && IDWriteRenderingParams_GetPixelGeometry(Readback) == DWRITE_PIXEL_GEOMETRY_FLAT,
               "The render target did not retain FLAT geometry on alpha mode %u\n", Alpha);
            if (Readback)
                IDWriteRenderingParams_Release(Readback);
        }
        ID2D1RenderTarget_BeginDraw(Target);
        ID2D1RenderTarget_Clear(Target, &White);
        ID2D1RenderTarget_DrawGlyphRun(Target, Origin, Run, (ID2D1Brush *)Brush, DWRITE_MEASURING_MODE_NATURAL);
        hr = ID2D1RenderTarget_EndDraw(Target, NULL, NULL);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto done;
        hr = IWICBitmap_CopyPixels(Bitmap, &Rect, TEST_WIDTH * 4, sizeof(Pixels), Pixels);
        ok_hr(hr, S_OK);
        if (FAILED(hr))
            goto done;
        if (Index == 2)
            memcpy(RgbPixels, Pixels, sizeof(Pixels));
        for (Offset = 0; Offset < sizeof(Pixels); Offset += 4)
        {
            const BYTE *Pixel = Pixels + Offset;
            BYTE Min = min(Pixel[0], min(Pixel[1], Pixel[2]));
            BYTE Max = max(Pixel[0], max(Pixel[1], Pixel[2]));

            Ink |= Min < 255;
            Chroma[Index] += Max - Min;
            if (Index == 3 && (Pixel[0] != RgbPixels[Offset + 2] ||
                    Pixel[1] != RgbPixels[Offset + 1] || Pixel[2] != RgbPixels[Offset]))
                ++Mismatches;
            if (Modes[Index].Geometry == DWRITE_PIXEL_GEOMETRY_FLAT &&
                    memcmp(Pixel, RgbPixels + Offset, 3) != 0)
                ++FlatMismatches;
        }
        ok(Ink, "No glyph pixels in case %u on alpha mode %u\n", Index, Alpha);
    }
    ok(Chroma[0] == 0, "ClearType level 0 produced color on alpha mode %u\n", Alpha);
    ok(Chroma[1] > 0, "ClearType level 0.5 produced identical RGB channels on alpha mode %u\n", Alpha);
    ok(Chroma[2] > Chroma[1], "ClearType level 1 did not increase color coverage on alpha mode %u (%u, %u)\n",
       Alpha, Chroma[1], Chroma[2]);
    ok(Mismatches == 0, "BGR geometry did not swap red and blue at %u pixels on alpha mode %u\n", Mismatches, Alpha);
    ok((Chroma[4] > 0) == (Alpha == D2D1_ALPHA_MODE_IGNORE),
       "Default mode produced color coverage %u on alpha mode %u\n", Chroma[4], Alpha);
    ok(Chroma[5] > 0, "Explicit ClearType with FLAT geometry produced identical RGB channels on alpha mode %u\n",
       Alpha);
    ok(FlatMismatches == 0, "FLAT geometry differed from RGB at %u pixels on alpha mode %u\n",
       FlatMismatches, Alpha);

done:
    if (Brush)
        ID2D1SolidColorBrush_Release(Brush);
    if (Target)
        ID2D1RenderTarget_Release(Target);
    if (Bitmap)
        IWICBitmap_Release(Bitmap);
}

START_TEST(ClearTypeComposite)
{
    static const UINT32 Codepoint = 'A';
    static const FLOAT Advance = 20.0f;
    IDWriteFactory *DWrite = NULL;
    IWICImagingFactory *Wic = NULL;
    ID2D1Factory *Factory = NULL;
    IDWriteFontFace *Face = NULL;
    IDWriteFontFile *File = NULL;
    WCHAR Path[MAX_PATH] = {0};
    DWRITE_GLYPH_RUN Run = {0};
    UINT16 Glyph = 0;
    HRESULT hr;
    BOOL Written;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    Written = WriteCoverageFont(Path);
    ok(Written, "Could not prepare the coverage font\n");
    if (!Written)
        goto done;
    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &IID_ID2D1Factory, NULL, (void **)&Factory);
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                              (void **)&Wic);
    if (SUCCEEDED(hr))
        hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&DWrite);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory_CreateFontFileReference(DWrite, Path, NULL, &File);
    if (SUCCEEDED(hr))
        hr = IDWriteFactory_CreateFontFace(DWrite, DWRITE_FONT_FACE_TYPE_TRUETYPE, 1, &File, 0,
                                           DWRITE_FONT_SIMULATIONS_NONE, &Face);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto done;
    hr = IDWriteFontFace_GetGlyphIndices(Face, &Codepoint, 1, &Glyph);
    ok(SUCCEEDED(hr) && Glyph, "No coverage glyph: %#lx, %u\n", hr, Glyph);
    if (FAILED(hr) || !Glyph)
        goto done;
    Run.fontFace = Face;
    Run.fontEmSize = 22.0f;
    Run.glyphCount = 1;
    Run.glyphIndices = &Glyph;
    Run.glyphAdvances = &Advance;
    TestClearTypeTarget(Factory, Wic, DWrite, &Run, D2D1_ALPHA_MODE_IGNORE);
    TestClearTypeTarget(Factory, Wic, DWrite, &Run, D2D1_ALPHA_MODE_PREMULTIPLIED);

done:
    if (Face)
        IDWriteFontFace_Release(Face);
    if (File)
        IDWriteFontFile_Release(File);
    if (DWrite)
        IDWriteFactory_Release(DWrite);
    if (Wic)
        IWICImagingFactory_Release(Wic);
    if (Factory)
        ID2D1Factory_Release(Factory);
    if (Path[0])
        DeleteFileW(Path);
    CoUninitialize();
}
