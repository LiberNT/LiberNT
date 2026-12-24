/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that text the selected font has no glyphs for is drawn with other fonts
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <strsafe.h>
#include <usp10.h>

#define WIDTH 500
#define HEIGHT 80
#define LEFT 40
#define TOP 20

typedef enum _DRAW_WAY
{
    WAY_TEXTOUT,
    WAY_DRAWTEXT,
    WAY_SPACED,
    WAY_USCRIPT,
    WAY_COUNT
} DRAW_WAY;

static const char *s_Ways[] = { "TextOutW", "DrawTextW", "ExtTextOutW with widths", "ScriptStringOut" };

/* The texts of a pair differ in one letter, because letters without a glyph all look the same */
static const struct
{
    const char *Name;
    PCWSTR First, Second;
} s_Scripts[] =
{
    { "Hebrew",     L"\x5E9\x5DC\x5D5\x5DD",         L"\x5E9\x5DC\x5D5\x5D0" },
    { "Arabic",     L"\x645\x631\x62D\x628",         L"\x645\x631\x62D\x633" },
    { "Cyrillic",   L"\x43F\x440\x438\x432",         L"\x43F\x440\x438\x436" },
    { "Greek",      L"\x3BA\x3CC\x3C3\x3BC",         L"\x3BA\x3CC\x3C3\x3C9" },
    { "Chinese",    L"\x4F60\x597D",                 L"\x4F60\x4E16" },
    { "Japanese",   L"\x3053\x3093",                 L"\x3053\x306B" },
    { "Korean",     L"\xC548\xB155",                 L"\xC548\xD558" },
    { "Thai",       L"\xE2A\xE27\xE31\xE2A",         L"\xE2A\xE27\xE31\xE0A" },
    { "Hindi",      L"\x928\x92E\x938\x94D\x924\x947", L"\x928\x92E\x938\x94D\x924\x940" },
    { "Bengali",    L"\x995\x9AE\x9B2",              L"\x995\x9AE\x9A8" },
    { "Armenian",   L"\x531\x532",                   L"\x531\x534" },
    { "Georgian",   L"\x10D0\x10D1",                 L"\x10D0\x10D3" },
    { "Emoji",      L"\xD83D\xDE00",                 L"\xD83D\xDE0E" },
    { "Rocket",     L"\xD83D\xDE80",                 L"\xD83D\xDE82" },
    { "Thumbs up",  L"\xD83D\xDC4D",                 L"\xD83D\xDC4E" },
    { "Brain",      L"\xD83E\xDDE0",                 L"\xD83E\xDDE1" },
    { "Khmer",      L"\x1781\x17D2\x1798\x17C2\x179A", L"\x1781\x17D2\x1798\x17C2\x1784" },
    { "Sinhala",    L"\xDC3\xDD2\xD82\xDC4\xDBD",     L"\xDC3\xDD2\xD82\xDC4\xDB1" },
    { "Mark",       L"cafe\x301",                    L"cafe\x308" },
};

static DWORD *s_Bits;
static DWORD s_Reference[WIDTH * HEIGHT];

static void
Clear(void)
{
    GdiFlush();
    memset(s_Bits, 0xFF, WIDTH * HEIGHT * sizeof(DWORD));
}

static HFONT
MakeFont(PCWSTR Face)
{
    return CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, Face);
}

static BOOL
HasInk(const DWORD *Bits, int Left, int Right)
{
    int x, y;

    for (y = 0; y < HEIGHT; y++)
    {
        for (x = Left; x < Right; x++)
        {
            if ((Bits[y * WIDTH + x] & 0xFFFFFF) != 0xFFFFFF)
                return TRUE;
        }
    }
    return FALSE;
}

static BOOL
SamePart(const DWORD *First, const DWORD *Second, int Left, int Right)
{
    int x, y;

    for (y = 0; y < HEIGHT; y++)
    {
        for (x = Left; x < Right; x++)
        {
            if ((First[y * WIDTH + x] ^ Second[y * WIDTH + x]) & 0xFFFFFF)
                return FALSE;
        }
    }
    return TRUE;
}

static void
Draw(HDC hdc, PCWSTR Text, DRAW_WAY Way)
{
    RECT Rect = { LEFT, TOP, WIDTH, HEIGHT };
    SCRIPT_STRING_ANALYSIS Analysis;
    int Count = lstrlenW(Text), i, Widths[64];
    HRESULT hr;

    Clear();
    switch (Way)
    {
        case WAY_TEXTOUT:
            ok(TextOutW(hdc, LEFT, TOP, Text, Count), "TextOutW failed\n");
            break;

        case WAY_DRAWTEXT:
            ok(DrawTextW(hdc, Text, Count, &Rect, DT_SINGLELINE | DT_NOPREFIX) != 0, "DrawTextW failed\n");
            break;

        case WAY_SPACED:
            for (i = 0; i < Count; i++)
                Widths[i] = 30;
            ok(ExtTextOutW(hdc, LEFT, TOP, 0, NULL, Text, Count, Widths), "ExtTextOutW failed\n");
            break;

        default:
            hr = ScriptStringAnalyse(hdc, Text, Count, 3 * Count / 2 + 16, -1, SSA_GLYPHS | SSA_FALLBACK | SSA_LINK, 0,
                                     NULL, NULL, NULL, NULL, NULL, &Analysis);
            ok(hr == S_OK, "ScriptStringAnalyse 0x%08lx\n", hr);
            if (hr != S_OK)
                break;
            hr = ScriptStringOut(Analysis, LEFT, TOP, 0, NULL, 0, 0, FALSE);
            ok(hr == S_OK, "ScriptStringOut 0x%08lx\n", hr);
            ScriptStringFree(&Analysis);
            break;
    }
    GdiFlush();
}

static void
TestScripts(HDC hdc, PCWSTR Face)
{
    HFONT Font = MakeFont(Face);
    HGDIOBJ Old = SelectObject(hdc, Font);
    WCHAR Text[64];
    SIZE Latin, Whole, Alone;
    DRAW_WAY Way;
    UINT i;

    GetTextExtentPoint32W(hdc, L"WWW ", 4, &Latin);
    for (i = 0; i < _countof(s_Scripts); i++)
    {
        for (Way = 0; Way < WAY_COUNT; Way++)
        {
            Draw(hdc, s_Scripts[i].First, Way);
            ok(HasInk(s_Bits, 0, WIDTH), "%ls %s %s: blank\n", Face, s_Scripts[i].Name, s_Ways[Way]);
            memcpy(s_Reference, s_Bits, sizeof(s_Reference));
            Draw(hdc, s_Scripts[i].Second, Way);
            ok(!SamePart(s_Reference, s_Bits, 0, WIDTH), "%ls %s %s: other letters look the same\n", Face,
               s_Scripts[i].Name, s_Ways[Way]);

            if (Way == WAY_SPACED)
                continue;

            Draw(hdc, L"WWW ", Way);
            memcpy(s_Reference, s_Bits, sizeof(s_Reference));
            StringCchPrintfW(Text, _countof(Text), L"WWW %s", s_Scripts[i].First);
            Draw(hdc, Text, Way);
            ok(SamePart(s_Reference, s_Bits, 0, LEFT + Latin.cx - 4), "%ls %s %s: the Latin letters changed\n", Face,
               s_Scripts[i].Name, s_Ways[Way]);
            ok(HasInk(s_Bits, LEFT + Latin.cx, WIDTH), "%ls %s %s: blank after Latin\n", Face, s_Scripts[i].Name,
               s_Ways[Way]);
        }

        GetTextExtentPoint32W(hdc, s_Scripts[i].First, lstrlenW(s_Scripts[i].First), &Alone);
        GetTextExtentPoint32W(hdc, Text, lstrlenW(Text), &Whole);
        ok(Alone.cx > 0 && Whole.cx == Latin.cx + Alone.cx, "%ls %s: width %ld, parts %ld and %ld\n", Face,
           s_Scripts[i].Name, Whole.cx, Latin.cx, Alone.cx);
        ok(Whole.cy == Latin.cy, "%ls %s: height %ld, not %ld\n", Face, s_Scripts[i].Name, Whole.cy, Latin.cy);
    }
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

static void InkSpan(const DWORD *Bits, int *Left, int *Right)
{
    int x, y;

    *Left = WIDTH;
    *Right = 0;
    for (y = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            if ((Bits[y * WIDTH + x] & 0xFFFFFF) != 0xFFFFFF)
            {
                *Left = min(*Left, x);
                *Right = max(*Right, x);
            }
        }
    }
}

static void
TestPlacing(HDC hdc)
{
    static const WCHAR Text[] = L"ab \x5E9\x5DC\x5D5\x5DD \x928\x92E cd";
    const int Count = _countof(Text) - 1;
    HFONT Font = MakeFont(L"Segoe UI");
    HGDIOBJ Old = SelectObject(hdc, Font);
    RECT Rect = { LEFT + 20, TOP + 5, LEFT + 60, TOP + 25 };
    TEXTMETRICW Metrics;
    POINT Point;
    SIZE Size;
    int x, y;
    int Left, Right;
    BOOL Outside, Inside;

    Inside = GetTextExtentPoint32W(hdc, Text, Count, &Size) && GetTextMetricsW(hdc, &Metrics) && Size.cx > 2 &&
             LEFT + Size.cx + 3 < WIDTH && Metrics.tmHeight > 0 && TOP + Metrics.tmHeight <= HEIGHT;
    ok(Inside, "no size that fits\n");
    if (!Inside)
    {
        SelectObject(hdc, Old);
        DeleteObject(Font);
        return;
    }
    Draw(hdc, Text, WAY_TEXTOUT);
    ok(HasInk(s_Bits, 0, WIDTH), "blank\n");
    ok(!HasInk(s_Bits, LEFT + Size.cx + 3, WIDTH), "ink after the width %ld\n", Size.cx);
    memcpy(s_Reference, s_Bits, sizeof(s_Reference));

    Clear();
    SetTextAlign(hdc, TA_RIGHT | TA_BASELINE);
    TextOutW(hdc, LEFT + Size.cx, TOP + Metrics.tmAscent, Text, Count);
    GdiFlush();
    ok(SamePart(s_Reference, s_Bits, 0, WIDTH), "TA_RIGHT and TA_BASELINE draw elsewhere\n");

    Clear();
    SetTextAlign(hdc, TA_CENTER | TA_BOTTOM);
    TextOutW(hdc, LEFT + Size.cx / 2, TOP + Metrics.tmHeight, Text, Count);
    GdiFlush();
    ok(SamePart(s_Reference, s_Bits, 0, WIDTH), "TA_CENTER and TA_BOTTOM draw elsewhere\n");

    Clear();
    SetTextAlign(hdc, TA_UPDATECP);
    MoveToEx(hdc, LEFT, TOP, NULL);
    TextOutW(hdc, 7, 7, Text, Count);
    GdiFlush();
    ok(SamePart(s_Reference, s_Bits, 0, WIDTH), "TA_UPDATECP draws elsewhere\n");
    ok(GetCurrentPositionEx(hdc, &Point), "no position\n");
    ok(Point.x == LEFT + Size.cx && Point.y == TOP, "position %ld,%ld, not %ld,%d\n", Point.x, Point.y, LEFT + Size.cx, TOP);
    SetTextAlign(hdc, TA_LEFT);
    ok(GetTextAlign(hdc) == TA_LEFT, "align 0x%x\n", GetTextAlign(hdc));

    Clear();
    ExtTextOutW(hdc, LEFT, TOP, ETO_CLIPPED, &Rect, Text, Count, NULL);
    GdiFlush();
    for (Outside = Inside = FALSE, y = 0; y < HEIGHT; y++)
    {
        for (x = 0; x < WIDTH; x++)
        {
            BOOL Within = x >= Rect.left && x < Rect.right && y >= Rect.top && y < Rect.bottom;
            BOOL Ink = (s_Bits[y * WIDTH + x] & 0xFFFFFF) != 0xFFFFFF;

            if (Within && (s_Bits[y * WIDTH + x] & 0xFFFFFF) != (s_Reference[y * WIDTH + x] & 0xFFFFFF))
                Inside = TRUE;
            if (!Within && Ink)
                Outside = TRUE;
        }
    }
    ok(!Outside, "ink outside the clip rectangle\n");
    ok(!Inside, "the clipped text differs\n");

    Clear();
    SetBkColor(hdc, RGB(0, 255, 0));
    ExtTextOutW(hdc, LEFT, TOP, ETO_OPAQUE, &Rect, L"\x5E9\x5DC", 2, NULL);
    GdiFlush();
    ok((s_Bits[(Rect.bottom - 1) * WIDTH + Rect.right - 1] & 0xFFFFFF) == 0x00FF00, "ETO_OPAQUE did not fill\n");
    Clear();
    SetBkMode(hdc, OPAQUE);
    TextOutW(hdc, LEFT, TOP, Text, Count);
    GdiFlush();
    ok((s_Bits[TOP * WIDTH + LEFT + 1] & 0xFFFFFF) == 0x00FF00, "no background at the start\n");
    ok((s_Bits[TOP * WIDTH + LEFT + Size.cx - 2] & 0xFFFFFF) == 0x00FF00, "no background at the end\n");
    ok((s_Bits[(TOP + Metrics.tmHeight - 1) * WIDTH + LEFT + 1] & 0xFFFFFF) == 0x00FF00, "no background at the bottom\n");
    ok((s_Bits[TOP * WIDTH + LEFT - 1] & 0xFFFFFF) == 0xFFFFFF, "background before the text\n");
    ok(GetBkMode(hdc) == OPAQUE, "mode %d\n", GetBkMode(hdc));
    SetBkMode(hdc, TRANSPARENT);
    SetBkColor(hdc, RGB(255, 255, 255));

    Clear();
    SetLayout(hdc, LAYOUT_RTL);
    TextOutW(hdc, WIDTH - LEFT - Size.cx, TOP, L"ab \x928\x92E", 5);
    GdiFlush();
    memcpy(s_Reference, s_Bits, sizeof(s_Reference));
    ok(GetLayout(hdc) == LAYOUT_RTL, "layout 0x%lx\n", GetLayout(hdc));
    SetLayout(hdc, 0);
    Clear();
    SetTextAlign(hdc, TA_RIGHT | TA_RTLREADING);
    TextOutW(hdc, LEFT + Size.cx, TOP, L"ab \x928\x92E", 5);
    GdiFlush();
    ok(HasInk(s_Reference, 0, WIDTH), "blank in a mirrored DC\n");
    InkSpan(s_Reference, &Left, &Right);
    InkSpan(s_Bits, &x, &y);
    ok(abs(Left - x) <= 1 && abs(Right - y) <= 1, "the mirrored DC draws at %d-%d, not %d-%d\n", Left, Right, x, y);
    SetTextAlign(hdc, TA_LEFT);

    SelectObject(hdc, Old);
    DeleteObject(Font);
}

static void
TestWidths(HDC hdc, PCWSTR Face)
{
    static const struct
    {
        const char *Name;
        PCWSTR Text;
        BOOL Rtl, Marks;
    } s_Texts[] =
    {
        { "Hebrew points", L"\x5E9\x5C1\x5B8\x5DC\x5D5\x5B9\x5DD", TRUE, TRUE },
        { "Arabic vowels", L"\x628\x650\x633\x652\x645\x64E", TRUE, TRUE },
        { "Latin mark",    L"ab\x301" L"cd\x308" L"e", FALSE, FALSE },
        { "Hebrew",        L"\x5E9\x5DC\x5D5\x5DD", TRUE, FALSE },
    };
    HFONT Font = MakeFont(Face);
    HGDIOBJ Old = SelectObject(hdc, Font);
    SCRIPT_STRING_ANALYSIS Analysis;
    int Widths[16], Count, Total, Before, x;
    const SIZE *Size;
    HRESULT hr;
    UINT i;
    int j;

    for (i = 0; i < _countof(s_Texts); i++)
    {
        PCWSTR Text = s_Texts[i].Text;

        Count = lstrlenW(Text);
        for (Total = j = 0; j < Count; j++)
        {
            WORD Type = 0;

            GetStringTypeW(CT_CTYPE3, &Text[j], 1, &Type);
            Widths[j] = (Type & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK)) ? 0 : 20 + 3 * j;
            Total += Widths[j];
        }
        hr = ScriptStringAnalyse(hdc, Text, Count, 3 * Count / 2 + 16, -1, SSA_GLYPHS | SSA_FALLBACK, 0, NULL, NULL,
                                 Widths, NULL, NULL, &Analysis);
        ok(hr == S_OK, "%ls %s: 0x%08lx\n", Face, s_Texts[i].Name, hr);
        if (hr != S_OK)
            continue;
        Size = ScriptString_pSize(Analysis);
        ok(Size && Size->cx == Total, "%ls %s: width %ld, not %d\n", Face, s_Texts[i].Name, Size ? Size->cx : -1, Total);
        for (Before = j = 0; j < Count; Before += Widths[j++])
        {
            if (!Widths[j] || s_Texts[i].Marks)
                continue;
            hr = ScriptStringCPtoX(Analysis, j, FALSE, &x);
            ok(hr == S_OK, "%ls %s %d: 0x%08lx\n", Face, s_Texts[i].Name, j, hr);
            ok(x == (s_Texts[i].Rtl ? Total - Before : Before), "%ls %s: character %d at %d, not %d\n", Face,
               s_Texts[i].Name, j, x, s_Texts[i].Rtl ? Total - Before : Before);
        }
        ScriptStringFree(&Analysis);
    }
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

/* The letters of a pixel font are made of blocks, so most rows of a large one equal the row above */
static void
TestOutlines(HDC hdc, PCWSTR Face)
{
    static const struct
    {
        const char *Name;
        PCWSTR Text;
    } s_Texts[] =
    {
        { "Thai",    L"\xE2A\xE27\xE2D\xE2A" },
        { "Khmer",   L"\x1781\x1798\x179A" },
        { "Sinhala", L"\xDC3\xDC4\xDBD" },
    };
    HFONT Font = CreateFontW(-160, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, Face);
    HGDIOBJ Old = SelectObject(hdc, Font);
    TEXTMETRICW Metrics;
    int y, Changes;
    UINT i;

    Changes = GetTextMetricsW(hdc, &Metrics);
    ok(Changes, "no metrics\n");
    for (i = 0; Changes && i < _countof(s_Texts); i++)
    {
        Clear();
        ok(TextOutW(hdc, 0, HEIGHT - Metrics.tmAscent, s_Texts[i].Text, lstrlenW(s_Texts[i].Text)),
           "TextOutW failed\n");
        GdiFlush();
        ok(HasInk(s_Bits, 0, WIDTH), "%ls %s: blank\n", Face, s_Texts[i].Name);
        for (Changes = 0, y = 1; y < HEIGHT; y++)
            Changes += memcmp(&s_Bits[y * WIDTH], &s_Bits[(y - 1) * WIDTH], WIDTH * sizeof(DWORD)) != 0;
        ok(Changes > HEIGHT / 2, "%ls %s: drawn with a pixel font, %d rows change\n", Face, s_Texts[i].Name, Changes);
    }
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

START_TEST(FontFallback)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), WIDTH, -HEIGHT, 1, 32, BI_RGB } };
    HDC hdc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = hdc ? CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (void **)&s_Bits, NULL, 0) : NULL;
    HGDIOBJ Old;

    ok(Bitmap != NULL && s_Bits != NULL, "no bitmap\n");
    if (!Bitmap || !s_Bits)
    {
        DeleteDC(hdc);
        return;
    }
    Old = SelectObject(hdc, Bitmap);
    SetBkMode(hdc, TRANSPARENT);
    TestScripts(hdc, L"Segoe UI");
    TestScripts(hdc, L"Tahoma");
    TestScripts(hdc, L"Lucida Console");
    TestOutlines(hdc, L"Segoe UI");
    TestOutlines(hdc, L"Tahoma");
    TestWidths(hdc, L"Segoe UI");
    TestWidths(hdc, L"Lucida Console");
    TestWidths(hdc, L"Arial");
    TestPlacing(hdc);
    SelectObject(hdc, Old);
    DeleteObject(Bitmap);
    DeleteDC(hdc);
}
