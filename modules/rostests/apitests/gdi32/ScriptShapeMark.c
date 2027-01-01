/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test shaping of a Thai mark that has no letter before it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <usp10.h>

#define MAX_GLYPHS 8

static void
TestMark(HDC hdc, WCHAR Mark, BOOL Rtl)
{
    SCRIPT_GLYPHPROP Props[MAX_GLYPHS + 2], Guard;
    SCRIPT_CHARPROP CharProps[1];
    SCRIPT_ITEM Items[3];
    SCRIPT_CONTROL Control = { 0 };
    SCRIPT_STATE State = { 0 };
    OPENTYPE_TAG Tags[3] = { 0 };
    SCRIPT_CACHE Cache = NULL;
    WORD Glyphs[MAX_GLYPHS], Clusters[1];
    int ItemCount = 0, GlyphCount = 0;
    HRESULT hr;

    winetest_push_context("U+%04X, rtl %d", Mark, Rtl);
    hr = ScriptItemizeOpenType(&Mark, 1, _countof(Items) - 1, &Control, &State, Items, Tags, &ItemCount);
    ok(hr == S_OK, "0x%lx\n", hr);
    ok(ItemCount == 1, "%d items\n", ItemCount);
    Items[0].a.fRTL = Rtl;
    Items[0].a.fLogicalOrder = FALSE;

    memset(Props, 0xFF, sizeof(Props));
    memset(&Guard, 0xFF, sizeof(Guard));
    hr = ScriptShapeOpenType(hdc, &Cache, &Items[0].a, Tags[0], 0, NULL, NULL, 0, &Mark, 1, MAX_GLYPHS, Clusters,
                             CharProps, Glyphs, &Props[1], &GlyphCount);
    ok(hr == S_OK, "0x%lx\n", hr);
    ok(GlyphCount >= 1 && GlyphCount <= MAX_GLYPHS, "%d glyphs\n", GlyphCount);
    ok(!memcmp(&Props[0], &Guard, sizeof(Guard)), "wrote before the first glyph\n");
    if (GlyphCount >= 1 && GlyphCount <= MAX_GLYPHS)
        ok(!memcmp(&Props[GlyphCount + 1], &Guard, sizeof(Guard)), "wrote behind the last glyph\n");
    ScriptFreeCache(&Cache);
    winetest_pop_context();
}

START_TEST(ScriptShapeMark)
{
    static const WCHAR s_Marks[] = { 0xE31, 0xE33, 0xE38, 0xE48 };
    HDC hdc = CreateCompatibleDC(NULL);
    HFONT Font = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"Tahoma");
    HGDIOBJ Old = SelectObject(hdc, Font);
    UINT i;

    for (i = 0; i < _countof(s_Marks); i++)
    {
        TestMark(hdc, s_Marks[i], FALSE);
        TestMark(hdc, s_Marks[i], TRUE);
    }
    SelectObject(hdc, Old);
    DeleteObject(Font);
    DeleteDC(hdc);
}
