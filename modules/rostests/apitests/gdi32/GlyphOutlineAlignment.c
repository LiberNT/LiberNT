/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the alignment GetGlyphOutline accepts for its matrix and its glyph metrics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
TestBlackBox(HDC Dc, WCHAR Character, UINT Width, UINT Height)
{
    static const MAT2 Identity = { {0, 1}, {0, 0}, {0, 0}, {0, 1} };
    DECLSPEC_ALIGN(8) BYTE Buffer[sizeof(MAT2) + 8];
    GLYPHMETRICS Metrics;
    ULONG Offset;
    DWORD Result;

    for (Offset = 0; Offset < 3; Offset++)
    {
        CopyMemory(Buffer + Offset, &Identity, sizeof(Identity));
        ZeroMemory(&Metrics, sizeof(Metrics));
        Result = GetGlyphOutlineW(Dc, Character, GGO_METRICS, &Metrics, 0, NULL, (const MAT2 *)(Buffer + Offset));
        ok(Result != GDI_ERROR, "U+%04X: GetGlyphOutlineW with the matrix at offset %lu failed\n", Character, Offset);
        ok(Metrics.gmBlackBoxX == Width && Metrics.gmBlackBoxY == Height,
           "U+%04X: the matrix at offset %lu gives the black box %ux%u, expected %ux%u\n",
           Character, Offset, Metrics.gmBlackBoxX, Metrics.gmBlackBoxY, Width, Height);
    }
    for (Offset = 1; Offset < 3; Offset++)
    {
        DECLSPEC_ALIGN(8) BYTE Out[sizeof(GLYPHMETRICS) + 8];

        ZeroMemory(Out, sizeof(Out));
        SetLastError(0xdeadbeef);
        Result = GetGlyphOutlineW(Dc, Character, GGO_METRICS, (GLYPHMETRICS *)(Out + Offset), 0, NULL, &Identity);
        CopyMemory(&Metrics, Out + Offset, sizeof(Metrics));
        ok(Result != GDI_ERROR, "U+%04X: GetGlyphOutlineW with the metrics at offset %lu failed with %lu\n",
           Character, Offset, GetLastError());
        ok(Metrics.gmBlackBoxX == Width && Metrics.gmBlackBoxY == Height,
           "U+%04X: the metrics at offset %lu have the black box %ux%u, expected %ux%u\n",
           Character, Offset, Metrics.gmBlackBoxX, Metrics.gmBlackBoxY, Width, Height);
    }
}

START_TEST(GlyphOutlineAlignment)
{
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

    TestBlackBox(Dc, L'0', 7, 2);
    TestBlackBox(Dc, L'r', 9, 9);

    SelectObject(Dc, Old);
    DeleteObject(Font);
    DeleteDC(Dc);
}
