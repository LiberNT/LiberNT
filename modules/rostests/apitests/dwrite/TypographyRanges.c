/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests IDWriteTextLayout::SetTypography across multiple layout runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite.h>

#define MAX_RUNS 8

typedef struct
{
    UINT32 Position;
    UINT32 Length;
    UINT32 Glyphs;
    FLOAT X;
} DRAWN_RUN;

static DRAWN_RUN DrawnRuns[MAX_RUNS];
static UINT32 DrawnCount;

static HRESULT WINAPI
Renderer_QueryInterface(IDWriteTextRenderer *Iface, REFIID Riid, void **Object)
{
    if (IsEqualIID(Riid, &IID_IDWriteTextRenderer) || IsEqualIID(Riid, &IID_IDWritePixelSnapping) ||
        IsEqualIID(Riid, &IID_IUnknown))
    {
        *Object = Iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Renderer_AddRef(IDWriteTextRenderer *Iface)
{
    return 2;
}

static ULONG WINAPI
Renderer_Release(IDWriteTextRenderer *Iface)
{
    return 1;
}

static HRESULT WINAPI
Renderer_IsPixelSnappingDisabled(IDWriteTextRenderer *Iface, void *Context, BOOL *Disabled)
{
    *Disabled = TRUE;
    return S_OK;
}

static HRESULT WINAPI
Renderer_GetCurrentTransform(IDWriteTextRenderer *Iface, void *Context, DWRITE_MATRIX *Matrix)
{
    Matrix->m11 = Matrix->m22 = 1.0f;
    Matrix->m12 = Matrix->m21 = Matrix->dx = Matrix->dy = 0.0f;
    return S_OK;
}

static HRESULT WINAPI
Renderer_GetPixelsPerDip(IDWriteTextRenderer *Iface, void *Context, FLOAT *PixelsPerDip)
{
    *PixelsPerDip = 1.0f;
    return S_OK;
}

static HRESULT WINAPI
Renderer_DrawGlyphRun(IDWriteTextRenderer *Iface, void *Context, FLOAT X, FLOAT Y, DWRITE_MEASURING_MODE Mode,
                      const DWRITE_GLYPH_RUN *GlyphRun, const DWRITE_GLYPH_RUN_DESCRIPTION *Description, IUnknown *Effect)
{
    if (DrawnCount < MAX_RUNS)
    {
        DrawnRuns[DrawnCount].Position = Description->textPosition;
        DrawnRuns[DrawnCount].Length = Description->stringLength;
        DrawnRuns[DrawnCount].Glyphs = GlyphRun->glyphCount;
        DrawnRuns[DrawnCount].X = X;
    }
    DrawnCount++;
    return S_OK;
}

static HRESULT WINAPI
Renderer_DrawUnderline(IDWriteTextRenderer *Iface, void *Context, FLOAT X, FLOAT Y, const DWRITE_UNDERLINE *Underline,
                       IUnknown *Effect)
{
    return S_OK;
}

static HRESULT WINAPI
Renderer_DrawStrikethrough(IDWriteTextRenderer *Iface, void *Context, FLOAT X, FLOAT Y,
                           const DWRITE_STRIKETHROUGH *Strikethrough, IUnknown *Effect)
{
    return S_OK;
}

static HRESULT WINAPI
Renderer_DrawInlineObject(IDWriteTextRenderer *Iface, void *Context, FLOAT X, FLOAT Y, IDWriteInlineObject *Object,
                          BOOL Sideways, BOOL RightToLeft, IUnknown *Effect)
{
    return S_OK;
}

static IDWriteTextRendererVtbl RendererVtbl =
{
    Renderer_QueryInterface, Renderer_AddRef, Renderer_Release, Renderer_IsPixelSnappingDisabled,
    Renderer_GetCurrentTransform, Renderer_GetPixelsPerDip, Renderer_DrawGlyphRun, Renderer_DrawUnderline,
    Renderer_DrawStrikethrough, Renderer_DrawInlineObject
};

static IDWriteTextRenderer Renderer = { &RendererVtbl };

static HRESULT
AddFeature(IDWriteTypography *Typography, DWRITE_FONT_FEATURE_TAG Tag, UINT32 Parameter)
{
    DWRITE_FONT_FEATURE Feature;

    Feature.nameTag = Tag;
    Feature.parameter = Parameter;
    return IDWriteTypography_AddFontFeature(Typography, Feature);
}

static void
CheckLayout(IDWriteTextLayout *Layout, UINT32 ExpectedRuns, const UINT32 *ExpectedPositions,
            const UINT32 *ExpectedLengths, const UINT32 *ExpectedGlyphs)
{
    DWRITE_TEXT_METRICS Metrics;
    UINT32 Index;
    HRESULT hr;

    hr = IDWriteTextLayout_GetMetrics(Layout, &Metrics);
    ok(hr == S_OK, "GetMetrics failed, hr %#lx\n", hr);
    if (hr == S_OK)
    {
        ok(Metrics.lineCount == 1, "lineCount %u, expected 1\n", Metrics.lineCount);
        ok(Metrics.width > 0.0f, "width %.2f, expected positive\n", Metrics.width);
    }

    DrawnCount = 0;
    hr = IDWriteTextLayout_Draw(Layout, NULL, &Renderer, 0.0f, 0.0f);
    ok(hr == S_OK, "Draw failed, hr %#lx\n", hr);
    ok(DrawnCount == ExpectedRuns, "Draw produced %u runs, expected %u\n", DrawnCount, ExpectedRuns);
    for (Index = 0; Index < ExpectedRuns && Index < DrawnCount; Index++)
    {
        ok(DrawnRuns[Index].Position == ExpectedPositions[Index],
           "run %u position %u, expected %u\n", Index, DrawnRuns[Index].Position, ExpectedPositions[Index]);
        ok(DrawnRuns[Index].Length == ExpectedLengths[Index],
           "run %u length %u, expected %u\n", Index, DrawnRuns[Index].Length, ExpectedLengths[Index]);
        ok(DrawnRuns[Index].Glyphs == ExpectedGlyphs[Index],
           "run %u glyphs %u, expected %u\n", Index, DrawnRuns[Index].Glyphs, ExpectedGlyphs[Index]);
    }
}

START_TEST(TypographyRanges)
{
    static const UINT32 Positions2[] = { 0, 2 };
    static const UINT32 Positions3[] = { 0, 2 };
    IDWriteTextFormat *Format = NULL;
    IDWriteTextLayout *Layout = NULL;
    IDWriteTypography *Typography = NULL;
    IDWriteFactory *Factory = NULL;
    DWRITE_TEXT_RANGE Range;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory, (IUnknown **)&Factory);
    ok(hr == S_OK, "DWriteCreateFactory failed, hr %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDWriteFactory_CreateTextFormat(Factory, L"Segoe UI", NULL, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &Format);
    ok(hr == S_OK, "CreateTextFormat failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    /* Single typography range covering multiple runs, ligatures disabled. */
    hr = IDWriteFactory_CreateTypography(Factory, &Typography);
    ok(hr == S_OK, "CreateTypography failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    hr = AddFeature(Typography, DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 0);
    ok(hr == S_OK, "AddFontFeature failed, hr %#lx\n", hr);
    hr = IDWriteFactory_CreateTextLayout(Factory, L"fifi", 4, Format, 100.0f, 100.0f, &Layout);
    ok(hr == S_OK, "CreateTextLayout failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    Range.startPosition = 0;
    Range.length = 4;
    hr = IDWriteTextLayout_SetTypography(Layout, Typography, Range);
    ok(hr == S_OK, "SetTypography failed, hr %#lx\n", hr);
    Range.startPosition = 2;
    Range.length = 2;
    hr = IDWriteTextLayout_SetFontWeight(Layout, DWRITE_FONT_WEIGHT_BOLD, Range);
    ok(hr == S_OK, "SetFontWeight failed, hr %#lx\n", hr);
    {
        static const UINT32 Lengths[] = { 2, 2 };
        static const UINT32 Glyphs[] = { 2, 2 };
        CheckLayout(Layout, 2, Positions2, Lengths, Glyphs);
    }
    IDWriteTextLayout_Release(Layout);
    Layout = NULL;
    IDWriteTypography_Release(Typography);
    Typography = NULL;

    /* Typography only set on the second run, ligatures disabled there. */
    hr = IDWriteFactory_CreateTypography(Factory, &Typography);
    ok(hr == S_OK, "CreateTypography failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    hr = AddFeature(Typography, DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 0);
    ok(hr == S_OK, "AddFontFeature failed, hr %#lx\n", hr);
    hr = IDWriteFactory_CreateTextLayout(Factory, L"abfi", 4, Format, 100.0f, 100.0f, &Layout);
    ok(hr == S_OK, "CreateTextLayout failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    Range.startPosition = 2;
    Range.length = 2;
    hr = IDWriteTextLayout_SetTypography(Layout, Typography, Range);
    ok(hr == S_OK, "SetTypography failed, hr %#lx\n", hr);
    hr = IDWriteTextLayout_SetFontWeight(Layout, DWRITE_FONT_WEIGHT_BOLD, Range);
    ok(hr == S_OK, "SetFontWeight failed, hr %#lx\n", hr);
    {
        static const UINT32 Lengths[] = { 2, 2 };
        static const UINT32 Glyphs[] = { 2, 2 };
        CheckLayout(Layout, 2, Positions2, Lengths, Glyphs);
    }
    IDWriteTextLayout_Release(Layout);
    Layout = NULL;
    IDWriteTypography_Release(Typography);
    Typography = NULL;

    /* Single character run starting at offset 2 with typography spanning it. */
    hr = IDWriteFactory_CreateTypography(Factory, &Typography);
    ok(hr == S_OK, "CreateTypography failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    hr = AddFeature(Typography, DWRITE_FONT_FEATURE_TAG_STANDARD_LIGATURES, 1);
    ok(hr == S_OK, "AddFontFeature failed, hr %#lx\n", hr);
    hr = AddFeature(Typography, DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_LIGATURES, 1);
    ok(hr == S_OK, "AddFontFeature failed, hr %#lx\n", hr);
    hr = AddFeature(Typography, DWRITE_FONT_FEATURE_TAG_CONTEXTUAL_ALTERNATES, 1);
    ok(hr == S_OK, "AddFontFeature failed, hr %#lx\n", hr);
    hr = IDWriteFactory_CreateTextLayout(Factory, L"abC", 3, Format, 100.0f, 100.0f, &Layout);
    ok(hr == S_OK, "CreateTextLayout failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    Range.startPosition = 0;
    Range.length = 3;
    hr = IDWriteTextLayout_SetTypography(Layout, Typography, Range);
    ok(hr == S_OK, "SetTypography failed, hr %#lx\n", hr);
    Range.startPosition = 2;
    Range.length = 1;
    hr = IDWriteTextLayout_SetFontWeight(Layout, DWRITE_FONT_WEIGHT_BOLD, Range);
    ok(hr == S_OK, "SetFontWeight failed, hr %#lx\n", hr);
    {
        static const UINT32 Lengths[] = { 2, 1 };
        static const UINT32 Glyphs[] = { 2, 1 };
        CheckLayout(Layout, 2, Positions3, Lengths, Glyphs);
    }
    IDWriteTextLayout_Release(Layout);
    Layout = NULL;
    IDWriteTypography_Release(Typography);
    Typography = NULL;

    /* The same typography range spans two layout runs: both runs must get the features. */
    hr = IDWriteFactory_CreateTypography(Factory, &Typography);
    ok(hr == S_OK, "CreateTypography failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    hr = AddFeature(Typography, DWRITE_FONT_FEATURE_TAG_FRACTIONS, 1);
    ok(hr == S_OK, "AddFontFeature failed, hr %#lx\n", hr);
    hr = IDWriteFactory_CreateTextLayout(Factory, L"1/2 3/41/2 3/4", 14, Format, 1000.0f, 100.0f, &Layout);
    ok(hr == S_OK, "CreateTextLayout failed, hr %#lx\n", hr);
    if (FAILED(hr))
        goto done;
    Range.startPosition = 0;
    Range.length = 14;
    hr = IDWriteTextLayout_SetTypography(Layout, Typography, Range);
    ok(hr == S_OK, "SetTypography failed, hr %#lx\n", hr);
    Range.startPosition = 7;
    Range.length = 7;
    hr = IDWriteTextLayout_SetFontSize(Layout, 19.0f, Range);
    ok(hr == S_OK, "SetFontSize failed, hr %#lx\n", hr);
    DrawnCount = 0;
    hr = IDWriteTextLayout_Draw(Layout, NULL, &Renderer, 0.0f, 0.0f);
    ok(hr == S_OK, "Draw failed, hr %#lx\n", hr);
    ok(DrawnCount == 2, "Draw produced %u runs, expected 2\n", DrawnCount);
    if (DrawnCount == 2)
    {
        ok(DrawnRuns[0].Position == 0 && DrawnRuns[0].Length == 7,
           "run 0 at %u length %u, expected 0 length 7\n", DrawnRuns[0].Position, DrawnRuns[0].Length);
        ok(DrawnRuns[1].Position == 7 && DrawnRuns[1].Length == 7,
           "run 1 at %u length %u, expected 7 length 7\n", DrawnRuns[1].Position, DrawnRuns[1].Length);
        ok(DrawnRuns[0].Glyphs == DrawnRuns[1].Glyphs,
           "run 0 has %u glyphs, run 1 has %u glyphs, expected equal\n",
           DrawnRuns[0].Glyphs, DrawnRuns[1].Glyphs);
    }
    IDWriteTextLayout_Release(Layout);
    Layout = NULL;
    IDWriteTypography_Release(Typography);
    Typography = NULL;

done:
    if (Layout) IDWriteTextLayout_Release(Layout);
    if (Typography) IDWriteTypography_Release(Typography);
    if (Format) IDWriteTextFormat_Release(Format);
    IDWriteFactory_Release(Factory);
}
