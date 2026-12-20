/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the characters of the Marlett symbol font used by the caption buttons
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
TestGlyph(HDC Dc, WCHAR Character)
{
    WCHAR Alias = (WCHAR)(0xF000 | Character);
    WORD Glyph = 0, AliasGlyph = 0;

    ok(GetGlyphIndicesW(Dc, &Character, 1, &Glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1, "U+%04X: no answer\n", Character);
    ok(Glyph != 0xffff, "U+%04X has no glyph\n", Character);
    ok(GetGlyphIndicesW(Dc, &Alias, 1, &AliasGlyph, GGI_MARK_NONEXISTING_GLYPHS) == 1, "U+%04X: no answer\n", Alias);
    ok(AliasGlyph != 0xffff, "U+%04X has no glyph\n", Alias);
    ok(Glyph == AliasGlyph, "U+%04X has the glyph %u and U+%04X the glyph %u\n", Character, Glyph, Alias, AliasGlyph);
}

START_TEST(MarlettGlyphs)
{
    WCHAR Face[LF_FACESIZE];
    TEXTMETRICW Metrics;
    LOGFONTW Logical;
    HFONT Font;
    HGDIOBJ Old;
    HDC Dc;

    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    if (!Dc)
        return;

    ZeroMemory(&Logical, sizeof(Logical));
    Logical.lfHeight = -13;
    Logical.lfWeight = FW_NORMAL;
    Logical.lfCharSet = SYMBOL_CHARSET;
    Logical.lfPitchAndFamily = FIXED_PITCH | FF_DONTCARE;
    lstrcpyW(Logical.lfFaceName, L"Marlett");
    Font = CreateFontIndirectW(&Logical);
    ok(Font != NULL, "CreateFontIndirectW failed\n");
    if (!Font)
    {
        DeleteDC(Dc);
        return;
    }
    Old = SelectObject(Dc, Font);

    ZeroMemory(Face, sizeof(Face));
    ok(GetTextFaceW(Dc, LF_FACESIZE, Face) != 0, "GetTextFaceW failed\n");
    ok(lstrcmpW(Face, L"Marlett") == 0, "the font is %ls\n", Face);
    ok(GetTextMetricsW(Dc, &Metrics), "GetTextMetricsW failed\n");
    ok(Metrics.tmCharSet == SYMBOL_CHARSET, "Marlett has the charset %u\n", Metrics.tmCharSet);

    TestGlyph(Dc, L'0');
    TestGlyph(Dc, L'1');
    TestGlyph(Dc, L'2');
    TestGlyph(Dc, L'r');

    SelectObject(Dc, Old);
    DeleteObject(Font);
    DeleteDC(Dc);
}
