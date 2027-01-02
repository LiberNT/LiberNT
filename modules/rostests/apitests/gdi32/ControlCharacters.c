/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests how tabs, line ends and separators are measured and drawn as text
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <usp10.h>

#define WIDTH 256
#define HEIGHT 64

static ULONG *s_Bits;
static ULONG s_Copy[WIDTH * HEIGHT];

static
void
Clear(void)
{
    GdiFlush();
    FillMemory(s_Bits, sizeof(s_Copy), 0xff);
}

static
BOOL
IsSamePicture(void)
{
    GdiFlush();
    return RtlEqualMemory(s_Bits, s_Copy, sizeof(s_Copy));
}

static
void
Keep(void)
{
    GdiFlush();
    CopyMemory(s_Copy, s_Bits, sizeof(s_Copy));
}

static
void
TestCharacter(
    _In_ HDC Dc,
    _In_ WCHAR Char)
{
    const WCHAR Text[] = { L'H', Char, L'H' };
    const INT Spacing[] = { 40, 50, 60 }, Joined[] = { 90, 60 };
    INT Places[3] = { -1, -1, -1 }, Width = 0, Fit = -1, Advance = -1;
    WORD Index = 0xffff, Glyphs[8], Cluster;
    SCRIPT_ITEM Items[3];
    SCRIPT_VISATTR Attributes[8];
    SCRIPT_CACHE Cache = NULL;
    GOFFSET Offset;
    ABC Abc;
    SIZE Letter, Size;
    RECT Rect;
    INT Count = 0;
    HRESULT hr;

    winetest_push_context("U+%04x", Char);

    GetGlyphIndicesW(Dc, &Char, 1, &Index, GGI_MARK_NONEXISTING_GLYPHS);
    if (Char == L'\r' && Index != 0xffff)
        GetCharWidthI(Dc, 0, 1, &Index, &Width);
    GetTextExtentPoint32W(Dc, Text, 1, &Letter);

    hr = ScriptItemize(&Char, 1, 2, NULL, NULL, Items, &Count);
    ok(hr == S_OK, "ScriptItemize returned %#lx\n", hr);
    hr = ScriptShape(Dc, &Cache, &Char, 1, ARRAYSIZE(Glyphs), &Items[0].a, Glyphs, &Cluster, Attributes, &Count);
    ok(hr == S_OK, "ScriptShape returned %#lx\n", hr);
    ok(Count == 1, "%d glyphs\n", Count);
    hr = ScriptPlace(Dc, &Cache, Glyphs, 1, Attributes, &Items[0].a, &Advance, &Offset, &Abc);
    ok(hr == S_OK, "ScriptPlace returned %#lx\n", hr);
    ok(Advance == Width, "it is shaped %d wide, expected %d\n", Advance, Width);
    ScriptFreeCache(&Cache);

    ok(GetTextExtentExPointW(Dc, Text, 3, 1000, &Fit, Places, &Size), "GetTextExtentExPointW failed\n");
    ok(Size.cx == 2 * Letter.cx + Width, "the text is %ld wide, expected %ld\n", Size.cx, 2 * Letter.cx + Width);
    ok(Fit == 3, "%d characters fit\n", Fit);
    ok(Places[0] == Letter.cx, "the first letter ends at %d, expected %ld\n", Places[0], Letter.cx);
    ok(Places[1] == Letter.cx + Width, "the character ends at %d, expected %ld\n", Places[1], Letter.cx + Width);

    GetTextExtentExPointW(Dc, Text, 3, Letter.cx - 1, &Fit, NULL, &Size);
    ok(Fit == 0, "%d characters fit before the first letter ends\n", Fit);
    GetTextExtentExPointW(Dc, Text, 3, Letter.cx, &Fit, NULL, &Size);
    ok(Fit == 1, "%d characters fit where the first letter ends\n", Fit);
    GetTextExtentExPointW(Dc, Text, 3, Letter.cx + Width + 1, &Fit, NULL, &Size);
    ok(Fit == 2, "%d characters fit after the first letter\n", Fit);
    GetTextExtentExPointW(Dc, Text, 3, 2 * Letter.cx + Width, &Fit, NULL, &Size);
    ok(Fit == 3, "%d characters fit where the text ends\n", Fit);
    GetTextExtentExPointW(Dc, &Char, 1, 0, &Fit, NULL, &Size);
    ok(Fit == 0, "%d characters fit into nothing\n", Fit);

    SetRectEmpty(&Rect);
    DrawTextW(Dc, Text, 3, &Rect, DT_CALCRECT | DT_NOPREFIX | DT_SINGLELINE);
    ok(Rect.right == 2 * Letter.cx + Width, "DrawTextW measures %ld, expected %ld\n", Rect.right, 2 * Letter.cx + Width);

    Clear();
    Keep();
    TextOutW(Dc, 8, 8, &Char, 1);
    ok(IsSamePicture(), "TextOutW draws it\n");

    Clear();
    TextOutW(Dc, 8, 8, L"H", 1);
    TextOutW(Dc, 8 + Letter.cx + Width, 8, L"H", 1);
    Keep();
    Clear();
    TextOutW(Dc, 8, 8, Text, 3);
    ok(IsSamePicture(), "TextOutW places the text wrong\n");
    Clear();
    SetRect(&Rect, 8, 8, WIDTH, HEIGHT);
    DrawTextW(Dc, Text, 3, &Rect, DT_NOPREFIX | DT_SINGLELINE);
    ok(IsSamePicture(), "DrawTextW places the text wrong\n");

    Clear();
    ExtTextOutW(Dc, 8, 8, 0, NULL, L"HH", 2, Joined);
    Keep();
    Clear();
    ExtTextOutW(Dc, 8, 8, 0, NULL, Text, 3, Spacing);
    ok(IsSamePicture(), "ExtTextOutW places the text wrong\n");

    winetest_pop_context();
}

START_TEST(ControlCharacters)
{
    static const PCWSTR Faces[] =
    {
        L"Tahoma", L"Segoe UI", L"Microsoft Sans Serif", L"Courier New", L"Lucida Console", L"Consolas", L"Arial"
    };
    static const WCHAR Chars[] = { L'\t', L'\n', L'\r', 0x1c, 0x1d, 0x1e, 0x1f };
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    WCHAR Face[LF_FACESIZE];
    HBITMAP Bitmap, OldBitmap;
    HFONT Font, OldFont;
    HDC Dc;
    UINT i, j;

    Dc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(Dc, &Info, DIB_RGB_COLORS, (PVOID *)&s_Bits, NULL, 0);
    if (!Bitmap)
    {
        skip("No bitmap\n");
        DeleteDC(Dc);
        return;
    }
    OldBitmap = SelectObject(Dc, Bitmap);
    SetBkMode(Dc, TRANSPARENT);

    for (i = 0; i < ARRAYSIZE(Faces); i++)
    {
        Font = CreateFontW(-32, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, Faces[i]);
        OldFont = SelectObject(Dc, Font);
        GetTextFaceW(Dc, ARRAYSIZE(Face), Face);
        if (_wcsicmp(Face, Faces[i]) == 0)
        {
            winetest_push_context("%S", Face);
            for (j = 0; j < ARRAYSIZE(Chars); j++)
                TestCharacter(Dc, Chars[j]);
            winetest_pop_context();
        }
        DeleteObject(SelectObject(Dc, OldFont));
    }

    DeleteObject(SelectObject(Dc, OldBitmap));
    DeleteDC(Dc);
}
