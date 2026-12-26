/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that glyph run analyses of one font face keep each em size's bounds and pixels when sizes alternate
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <dwrite_2.h>

typedef struct _RUN_IMAGE
{
    RECT Bounds;
    BYTE *Pixels;
    UINT32 Size;
} RUN_IMAGE;

static void TestNaturalClearType(IDWriteFactory2 *Factory, IDWriteFontFace *Face, const UINT16 *Glyph);

static IDWriteFontFace *
CreateTextFace(IDWriteFactory2 *Factory)
{
    static const WCHAR *const Names[] = { L"Tahoma", L"Arial", L"Segoe UI" };
    IDWriteFontCollection *Collection = NULL;
    IDWriteFontFamily *Family = NULL;
    IDWriteFontFace *Face = NULL;
    IDWriteFont *Font = NULL;
    UINT32 Index = 0;
    UINT Name;
    BOOL Exists = FALSE;
    HRESULT hr;

    hr = IDWriteFactory2_GetSystemFontCollection(Factory, &Collection, FALSE);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return NULL;
    for (Name = 0; Name < ARRAYSIZE(Names) && !Exists; ++Name)
    {
        hr = IDWriteFontCollection_FindFamilyName(Collection, Names[Name], &Index, &Exists);
        ok_hr(hr, S_OK);
    }
    if (SUCCEEDED(hr) && Exists)
        hr = IDWriteFontCollection_GetFontFamily(Collection, Index, &Family);
    if (SUCCEEDED(hr) && Family != NULL)
        hr = IDWriteFontFamily_GetFirstMatchingFont(Family, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                                    DWRITE_FONT_STYLE_NORMAL, &Font);
    if (SUCCEEDED(hr) && Font != NULL)
        hr = IDWriteFont_CreateFontFace(Font, &Face);
    ok(Face != NULL, "text face: hr 0x%lx, exists %d\n", hr, Exists);
    if (Font != NULL)
        IDWriteFont_Release(Font);
    if (Family != NULL)
        IDWriteFontFamily_Release(Family);
    IDWriteFontCollection_Release(Collection);
    return Face;
}

static BOOL
RenderTexture(IDWriteFactory2 *Factory, const DWRITE_GLYPH_RUN *Run, DWRITE_RENDERING_MODE Mode,
              DWRITE_GRID_FIT_MODE GridFit, DWRITE_TEXT_ANTIALIAS_MODE Antialias,
              FLOAT OriginX, FLOAT OriginY, RUN_IMAGE *Image)
{
    const DWRITE_TEXTURE_TYPE Texture = Antialias == DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE
            ? DWRITE_TEXTURE_CLEARTYPE_3x1 : DWRITE_TEXTURE_ALIASED_1x1;
    IDWriteGlyphRunAnalysis *Analysis = NULL;
    HRESULT hr;

    ZeroMemory(Image, sizeof(*Image));
    hr = IDWriteFactory2_CreateGlyphRunAnalysis(Factory, Run, NULL, Mode, DWRITE_MEASURING_MODE_NATURAL,
                                                GridFit, Antialias, OriginX, OriginY, &Analysis);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;

    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(Analysis, Texture, &Image->Bounds);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && !IsRectEmpty(&Image->Bounds))
    {
        Image->Size = (Image->Bounds.right - Image->Bounds.left) * (Image->Bounds.bottom - Image->Bounds.top);
        if (Texture == DWRITE_TEXTURE_CLEARTYPE_3x1)
            Image->Size *= 3;
        Image->Pixels = HeapAlloc(GetProcessHeap(), 0, Image->Size);
        if (Image->Pixels != NULL)
        {
            hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(Analysis, Texture, &Image->Bounds,
                                                            Image->Pixels, Image->Size);
            ok_hr(hr, S_OK);
            if (FAILED(hr))
            {
                HeapFree(GetProcessHeap(), 0, Image->Pixels);
                Image->Pixels = NULL;
            }
        }
    }
    IDWriteGlyphRunAnalysis_Release(Analysis);
    return Image->Pixels != NULL;
}

static BOOL
RenderRun(IDWriteFactory2 *Factory, IDWriteFontFace *Face, const UINT16 *Glyphs, UINT32 GlyphCount,
          FLOAT EmSize, RUN_IMAGE *Image)
{
    const DWRITE_GLYPH_RUN Run =
    {
        .fontFace = Face,
        .fontEmSize = EmSize,
        .glyphCount = GlyphCount,
        .glyphIndices = Glyphs,
    };

    /* A fractional origin with grid fitting renders hinted glyphs outside the glyph cache, at this em size. */
    return RenderTexture(Factory, &Run, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC, DWRITE_GRID_FIT_MODE_ENABLED,
                         DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.3f, 20.0f, Image);
}

static void
FreeImage(RUN_IMAGE *Image)
{
    if (Image->Pixels != NULL)
        HeapFree(GetProcessHeap(), 0, Image->Pixels);
    ZeroMemory(Image, sizeof(*Image));
}

static BOOL
SameImage(const RUN_IMAGE *Left, const RUN_IMAGE *Right)
{
    return Left->Pixels != NULL && Right->Pixels != NULL &&
           EqualRect(&Left->Bounds, &Right->Bounds) && Left->Size == Right->Size &&
           memcmp(Left->Pixels, Right->Pixels, Left->Size) == 0;
}

static BOOL
RenderGdiClearType(IDWriteFactory2 *Factory, const DWRITE_GLYPH_RUN *Run, DWRITE_RENDERING_MODE Mode,
                   DWRITE_MEASURING_MODE Measuring, DWRITE_GRID_FIT_MODE GridFit, FLOAT Origin, RUN_IMAGE *Image)
{
    static const DWRITE_TEXTURE_TYPE Texture = DWRITE_TEXTURE_CLEARTYPE_3x1;
    IDWriteGlyphRunAnalysis *Analysis = NULL;
    UINT32 Width, Height;
    HRESULT hr;

    ZeroMemory(Image, sizeof(*Image));
    hr = IDWriteFactory2_CreateGlyphRunAnalysis(Factory, Run, NULL, Mode, Measuring, GridFit,
                                                DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE, Origin, Origin, &Analysis);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return FALSE;

    hr = IDWriteGlyphRunAnalysis_GetAlphaTextureBounds(Analysis, Texture, &Image->Bounds);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        Width = Image->Bounds.right - Image->Bounds.left;
        Height = Image->Bounds.bottom - Image->Bounds.top;
        ok(Width && Width < 256 && Height && Height < 256, "Unexpected texture size %ux%u\n", Width, Height);
        if (Width && Width < 256 && Height && Height < 256)
        {
            Image->Size = Width * Height * 3;
            Image->Pixels = HeapAlloc(GetProcessHeap(), 0, Image->Size);
            ok(Image->Pixels != NULL, "Could not allocate the glyph texture\n");
            if (Image->Pixels)
            {
                hr = IDWriteGlyphRunAnalysis_CreateAlphaTexture(Analysis, Texture, &Image->Bounds,
                                                                Image->Pixels, Image->Size);
                ok_hr(hr, S_OK);
                if (FAILED(hr))
                    FreeImage(Image);
            }
        }
    }
    IDWriteGlyphRunAnalysis_Release(Analysis);
    return Image->Pixels != NULL;
}

static void
TestGdiClearType(IDWriteFactory2 *Factory, const DWRITE_GLYPH_RUN *Run, DWRITE_RENDERING_MODE Mode,
                 DWRITE_MEASURING_MODE Measuring, DWRITE_GRID_FIT_MODE GridFit)
{
    RUN_IMAGE Base, Shifted;
    UINT32 Index, Subpixels = 0;

    if (!RenderGdiClearType(Factory, Run, Mode, Measuring, GridFit, 0.0f, &Base))
        return;

    for (Index = 0; Index < Base.Size; Index += 3)
    {
        if (Base.Pixels[Index] != Base.Pixels[Index + 1] || Base.Pixels[Index] != Base.Pixels[Index + 2])
            ++Subpixels;
    }
    ok(Subpixels != 0, "Mode %u grid fit %u has identical RGB coverage\n", Mode, GridFit);

    if (RenderGdiClearType(Factory, Run, Mode, Measuring, GridFit, 0.25f, &Shifted))
    {
        ok(SameImage(&Base, &Shifted), "Mode %u grid fit %u changed at origin 0.25\n", Mode, GridFit);
        FreeImage(&Shifted);
    }
    if (RenderGdiClearType(Factory, Run, Mode, Measuring, GridFit, 0.75f, &Shifted))
    {
        OffsetRect(&Shifted.Bounds, -1, -1);
        ok(SameImage(&Base, &Shifted), "Mode %u grid fit %u did not shift by (1, 1) at origin 0.75\n", Mode, GridFit);
        FreeImage(&Shifted);
    }
    FreeImage(&Base);
}

START_TEST(GlyphRunGdiClearType)
{
    static const UINT32 Codepoint = 'W';
    static const FLOAT Advance = 20.0f;
    IDWriteFactory2 *Factory = NULL;
    IDWriteFontFace *Face;
    DWRITE_GLYPH_RUN Run = {0};
    UINT16 Glyph = 0;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory2, (IUnknown **)&Factory);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    Face = CreateTextFace(Factory);
    if (Face)
    {
        hr = IDWriteFontFace_GetGlyphIndices(Face, &Codepoint, 1, &Glyph);
        ok_hr(hr, S_OK);
        ok(Glyph != 0, "Glyph not found\n");
        if (SUCCEEDED(hr) && Glyph)
        {
            Run.fontFace = Face;
            Run.fontEmSize = 22.0f;
            Run.glyphCount = 1;
            Run.glyphIndices = &Glyph;
            Run.glyphAdvances = &Advance;
            TestGdiClearType(Factory, &Run, DWRITE_RENDERING_MODE_GDI_CLASSIC,
                            DWRITE_MEASURING_MODE_GDI_CLASSIC, DWRITE_GRID_FIT_MODE_DEFAULT);
            TestGdiClearType(Factory, &Run, DWRITE_RENDERING_MODE_GDI_NATURAL,
                            DWRITE_MEASURING_MODE_GDI_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT);
            TestGdiClearType(Factory, &Run, DWRITE_RENDERING_MODE_GDI_CLASSIC,
                            DWRITE_MEASURING_MODE_GDI_CLASSIC, DWRITE_GRID_FIT_MODE_DISABLED);
            TestGdiClearType(Factory, &Run, DWRITE_RENDERING_MODE_GDI_NATURAL,
                            DWRITE_MEASURING_MODE_GDI_NATURAL, DWRITE_GRID_FIT_MODE_DISABLED);
        }
        IDWriteFontFace_Release(Face);
    }
    IDWriteFactory2_Release(Factory);
}

START_TEST(GlyphRunSizes)
{
    static const UINT32 Codepoints[] = { 'H', 'a', 'm', 'b', 'u', 'r', 'g', 'e', 'f', 'o', 'n', 't', 's', 'i', 'v' };
    static const FLOAT Sizes[] = { 12.0f, 37.0f, 12.25f };
    UINT16 Glyphs[ARRAYSIZE(Codepoints)];
    RUN_IMAGE First[ARRAYSIZE(Sizes)];
    RUN_IMAGE Again;
    IDWriteFactory2 *Factory = NULL;
    IDWriteFontFace *Face;
    UINT Index;
    UINT Round;
    HRESULT hr;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, &IID_IDWriteFactory2, (IUnknown **)&Factory);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    Face = CreateTextFace(Factory);
    if (Face == NULL)
    {
        IDWriteFactory2_Release(Factory);
        return;
    }
    hr = IDWriteFontFace_GetGlyphIndices(Face, Codepoints, ARRAYSIZE(Codepoints), Glyphs);
    ok_hr(hr, S_OK);

    for (Index = 0; Index < ARRAYSIZE(Sizes); ++Index)
        ok(RenderRun(Factory, Face, Glyphs, ARRAYSIZE(Glyphs), Sizes[Index], &First[Index]),
           "size %u: no pixels\n", Index);

    ok(!EqualRect(&First[0].Bounds, &First[1].Bounds), "12 and 37 px share bounds %s\n",
       wine_dbgstr_rect(&First[0].Bounds));
    ok(First[0].Bounds.right - First[0].Bounds.left < First[1].Bounds.right - First[1].Bounds.left,
       "12 px run %s is not narrower than 37 px run %s\n", wine_dbgstr_rect(&First[0].Bounds),
       wine_dbgstr_rect(&First[1].Bounds));
    ok(!SameImage(&First[0], &First[2]), "12 and 12.25 px runs render the same pixels\n");

    for (Round = 0; Round < 2; ++Round)
    {
        for (Index = 0; Index < ARRAYSIZE(Sizes); ++Index)
        {
            UINT Size = (Index + Round + 1) % ARRAYSIZE(Sizes);

            if (!RenderRun(Factory, Face, Glyphs, ARRAYSIZE(Glyphs), Sizes[Size], &Again))
                continue;
            ok(SameImage(&First[Size], &Again), "round %u size %u: %s differs from %s\n", Round, Size,
               wine_dbgstr_rect(&Again.Bounds), wine_dbgstr_rect(&First[Size].Bounds));
            FreeImage(&Again);
        }
    }

    for (Index = 0; Index < ARRAYSIZE(Sizes); ++Index)
        FreeImage(&First[Index]);
    if (SUCCEEDED(hr) && Glyphs[0])
        TestNaturalClearType(Factory, Face, Glyphs);
    IDWriteFontFace_Release(Face);
    IDWriteFactory2_Release(Factory);
}

static BOOL
HasDistinctClearTypeCoverage(const RUN_IMAGE *Image)
{
    UINT32 Index;

    for (Index = 0; Index < Image->Size; Index += 3)
    {
        const BYTE *Pixel = Image->Pixels + Index;

        if (Pixel[0] != Pixel[1] || Pixel[0] != Pixel[2])
            return TRUE;
    }
    return FALSE;
}

static void
TestNaturalClearType(IDWriteFactory2 *Factory, IDWriteFontFace *Face, const UINT16 *Glyph)
{
    static const DWRITE_RENDERING_MODE Modes[] =
    {
        DWRITE_RENDERING_MODE_NATURAL, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
    };
    static const DWRITE_GRID_FIT_MODE GridFits[] =
    {
        DWRITE_GRID_FIT_MODE_DEFAULT, DWRITE_GRID_FIT_MODE_ENABLED, DWRITE_GRID_FIT_MODE_DISABLED,
    };
    static const FLOAT Origins[] = { 0.25f, 0.75f };
    const DWRITE_GLYPH_RUN Run =
    {
        .fontFace = Face,
        .fontEmSize = 22.0f,
        .glyphCount = 1,
        .glyphIndices = Glyph,
    };
    UINT Mode, Grid, Phase;

    for (Mode = 0; Mode < ARRAYSIZE(Modes); ++Mode)
    {
        for (Grid = 0; Grid < ARRAYSIZE(GridFits); ++Grid)
        {
            RUN_IMAGE Base;

            if (!RenderTexture(Factory, &Run, Modes[Mode], GridFits[Grid], DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                               0.0f, 0.0f, &Base))
            {
                ok(FALSE, "Mode %u grid fit %u returned no ClearType texture\n", Modes[Mode], GridFits[Grid]);
                continue;
            }
            ok(HasDistinctClearTypeCoverage(&Base), "Mode %u grid fit %u has identical RGB coverage at origin 0\n",
               Modes[Mode], GridFits[Grid]);
            for (Phase = 0; Phase < ARRAYSIZE(Origins); ++Phase)
            {
                RUN_IMAGE Shifted;

                if (!RenderTexture(Factory, &Run, Modes[Mode], GridFits[Grid], DWRITE_TEXT_ANTIALIAS_MODE_CLEARTYPE,
                                   Origins[Phase], Origins[Phase], &Shifted))
                {
                    ok(FALSE, "Mode %u grid fit %u returned no ClearType texture at origin %.2f\n",
                       Modes[Mode], GridFits[Grid], Origins[Phase]);
                    continue;
                }
                ok(HasDistinctClearTypeCoverage(&Shifted), "Mode %u grid fit %u has identical RGB coverage at origin %.2f\n",
                   Modes[Mode], GridFits[Grid], Origins[Phase]);
                ok(!SameImage(&Base, &Shifted), "Mode %u grid fit %u ignored fractional origin %.2f\n",
                   Modes[Mode], GridFits[Grid], Origins[Phase]);
                FreeImage(&Shifted);
            }
            FreeImage(&Base);
        }
    }
}
