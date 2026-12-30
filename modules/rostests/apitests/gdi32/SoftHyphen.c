/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that a soft hyphen is measured and drawn like a letter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <usp10.h>

#define SIDE 64

static
ULONG
CountPixels(
    _In_ const ULONG *Bits)
{
    ULONG i, Count = 0;

    GdiFlush();
    for (i = 0; i < SIDE * SIDE; i++)
        Count += (Bits[i] & 0xffffff) != 0xffffff;
    return Count;
}

static
void
TestFace(
    _In_ HDC Dc,
    _In_ ULONG *Bits,
    _In_ PCWSTR Face,
    _In_ LONG Height)
{
    static const WCHAR Soft[] = L"\x00ad", Around[] = L"a\x00ad" L"b", Plain[] = L"ab";
    HFONT Font, OldFont;
    SIZE Glyph, Size, Whole, Outer;
    WORD Index = 0xffff;

    Font = CreateFontW(Height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, Face);
    OldFont = SelectObject(Dc, Font);
    GetGlyphIndicesW(Dc, Soft, 1, &Index, GGI_MARK_NONEXISTING_GLYPHS);
    if (Index == 0xffff)
    {
        skip("%S has no soft hyphen\n", Face);
        DeleteObject(SelectObject(Dc, OldFont));
        return;
    }

    winetest_push_context("%S %ld", Face, Height);
    GetTextExtentPointI(Dc, &Index, 1, &Glyph);
    ok(Glyph.cx > 0, "the glyph is %ld wide\n", Glyph.cx);
    GetTextExtentPoint32W(Dc, Soft, 1, &Size);
    ok(Size.cx == Glyph.cx, "the soft hyphen is %ld wide, its glyph %ld\n", Size.cx, Glyph.cx);
    GetTextExtentPoint32W(Dc, Around, 3, &Whole);
    GetTextExtentPoint32W(Dc, Plain, 2, &Outer);
    ok(Whole.cx == Outer.cx + Glyph.cx, "the text is %ld wide, expected %ld\n", Whole.cx, Outer.cx + Glyph.cx);

    PatBlt(Dc, 0, 0, SIDE, SIDE, WHITENESS);
    TextOutW(Dc, 8, 8, Soft, 1);
    ok(CountPixels(Bits) != 0, "the soft hyphen is not drawn\n");
    winetest_pop_context();
    DeleteObject(SelectObject(Dc, OldFont));
}

START_TEST(SoftHyphen)
{
    static const PCWSTR Faces[] = { L"Arial", L"Tahoma", L"Microsoft Sans Serif", L"Courier New", L"Segoe UI" };
    static const PCWSTR Texts[] = { L"\x00ad", L"a\x00ad" L"b", L"\x00ad\x00ad" };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIDE, -SIDE, 1, 32, BI_RGB } };
    HBITMAP Bitmap, OldBitmap;
    ULONG *Bits, i;
    HDC Dc;

    for (i = 0; i < ARRAYSIZE(Texts); i++)
    {
        SCRIPT_CONTROL Control = { 0 };
        SCRIPT_STATE State = { 0 };
        SCRIPT_ITEM Items[8], Letter[2];
        HRESULT Result;
        int Count = 0;

        Result = ScriptItemize(L"a", 1, ARRAYSIZE(Letter), &Control, &State, Letter, &Count);
        ok(Result == S_OK, "ScriptItemize gave %#lx\n", Result);
        Result = ScriptItemize(Texts[i], lstrlenW(Texts[i]), ARRAYSIZE(Items), &Control, &State, Items, &Count);
        ok(Result == S_OK, "text %lu: ScriptItemize gave %#lx\n", i, Result);
        ok(Count == 1, "text %lu has %d items\n", i, Count);
        ok(Items[0].a.eScript == Letter[0].a.eScript, "text %lu: script %u, a letter has %u\n", i,
           Items[0].a.eScript, Letter[0].a.eScript);
        Result = ScriptIsComplex(Texts[i], lstrlenW(Texts[i]), SIC_COMPLEX);
        ok(Result == S_FALSE, "text %lu: ScriptIsComplex gave %#lx\n", i, Result);
    }

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    OldBitmap = SelectObject(Dc, Bitmap);
    for (i = 0; i < ARRAYSIZE(Faces); i++)
    {
        TestFace(Dc, Bits, Faces[i], -13);
        TestFace(Dc, Bits, Faces[i], -28);
    }
    DeleteObject(SelectObject(Dc, OldBitmap));
    DeleteDC(Dc);
}
