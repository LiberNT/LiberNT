/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test measuring and shaping Arabic text, including fonts without Arabic glyphs
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static const WCHAR Cancel[] = L"\x0625\x0644\x063A\x0627\x0621 \x0627\x0644\x0623\x0645\x0631";
static const WCHAR Next[] = L"\x0627\x0644\x062A\x0627\x0644\x064A";

static HFONT
CreateTestFont(LPCWSTR Face, LONG Height)
{
    LOGFONTW Lf;

    ZeroMemory(&Lf, sizeof(Lf));
    Lf.lfHeight = Height;
    Lf.lfCharSet = DEFAULT_CHARSET;
    lstrcpynW(Lf.lfFaceName, Face, ARRAYSIZE(Lf.lfFaceName));
    return CreateFontIndirectW(&Lf);
}

static LONG
LayoutWidth(HDC hdc, LPCWSTR Text, INT Count)
{
    RECT Rect = {0, 0, 0, 0};

    DrawTextW(hdc, Text, Count, &Rect, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
    return Rect.right - Rect.left;
}

static VOID
TestExtentsMatchLayout(HDC hdc, LPCWSTR Face, LONG Height)
{
    HFONT Font = CreateTestFont(Face, Height);
    HGDIOBJ Old = SelectObject(hdc, Font);
    SIZE Size32 = {0}, Size = {0};
    LONG Layout = LayoutWidth(hdc, Cancel, -1);

    ok(GetTextExtentPoint32W(hdc, Cancel, lstrlenW(Cancel), &Size32), "GetTextExtentPoint32W failed\n");
    ok(GetTextExtentPointW(hdc, Cancel, lstrlenW(Cancel), &Size), "GetTextExtentPointW failed\n");
    ok(Size32.cx == Layout, "%ls %ld: GetTextExtentPoint32W width %ld, DrawText width %ld\n", Face, Height, Size32.cx, Layout);
    ok(Size.cx == Layout, "%ls %ld: GetTextExtentPointW width %ld, DrawText width %ld\n", Face, Height, Size.cx, Layout);

    SelectObject(hdc, Old);
    DeleteObject(Font);
}

static VOID
TestJoinedNarrowerThanLetters(HDC hdc, LPCWSTR Face, LONG Height)
{
    HFONT Font = CreateTestFont(Face, Height);
    HGDIOBJ Old = SelectObject(hdc, Font);
    LONG Joined = LayoutWidth(hdc, Next, -1), Letters = 0;
    INT i;

    for (i = 0; Next[i]; i++)
        Letters += LayoutWidth(hdc, &Next[i], 1);
    ok(Joined > 0 && Joined < Letters, "%ls %ld: joined width %ld, sum of the letters %ld\n", Face, Height, Joined, Letters);

    SelectObject(hdc, Old);
    DeleteObject(Font);
}

START_TEST(ArabicText)
{
    HDC hdc = CreateCompatibleDC(NULL);

    TestExtentsMatchLayout(hdc, L"Tahoma", -11);
    TestExtentsMatchLayout(hdc, L"Segoe UI", -12);
    TestJoinedNarrowerThanLetters(hdc, L"Tahoma", -11);
    TestJoinedNarrowerThanLetters(hdc, L"Segoe UI", -12);
    DeleteDC(hdc);
}
