/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the reading order that a caller asks for when text is drawn
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <usp10.h>

#define CX 160
#define CY 40

static HDC MemoryDc;
static DWORD *Bits;

static void
Draw(BOOL Extended, UINT Flags, PCWSTR Text, DWORD *Pixels)
{
    RECT Rect = { 0, 0, CX, CY };

    FillRect(MemoryDc, &Rect, GetStockObject(WHITE_BRUSH));
    if (Extended)
        ExtTextOutW(MemoryDc, 0, 0, Flags, NULL, Text, lstrlenW(Text), NULL);
    else
        DrawTextW(MemoryDc, Text, -1, &Rect, Flags);
    GdiFlush();
    memcpy(Pixels, Bits, CX * CY * sizeof(DWORD));
}

/* Every letter is found where it is drawn, and the letters stand in the order in which they are seen */
static void
Test_Positions(PCWSTR Text, PCWSTR Seen)
{
    SCRIPT_STRING_ANALYSIS Analysis;
    SCRIPT_CONTROL Control = { 0 };
    SCRIPT_STATE State = { 0 };
    INT Length = lstrlenW(Text), Middle[32], Order[32], Leading, Trailing, Found, After, i, j;
    HRESULT Result;

    Result = ScriptStringAnalyse(MemoryDc, Text, Length, 3 * Length / 2 + 16, -1,
                                 SSA_GLYPHS | SSA_FALLBACK | SSA_RTL, 0, &Control, &State, NULL, NULL, NULL, &Analysis);
    ok(Result == S_OK, "%s: 0x%lx\n", wine_dbgstr_w(Text), Result);
    if (Result != S_OK)
        return;
    for (i = 0; i < Length; i++)
    {
        PCWSTR Place = wcschr(Seen, Text[i]);

        Order[i] = Place ? (INT)(Place - Seen) : -1;
        Leading = Trailing = 0;
        ScriptStringCPtoX(Analysis, i, FALSE, &Leading);
        ScriptStringCPtoX(Analysis, i, TRUE, &Trailing);
        Middle[i] = (Leading + Trailing) / 2;
        if (Order[i] < 0)
            continue;
        Found = After = -1;
        ScriptStringXtoCP(Analysis, Middle[i], &Found, &After);
        ok(Found == i, "%s: character %d is found as %d\n", wine_dbgstr_w(Text), i, Found);
        for (j = 0; j < i; j++)
        {
            if (Order[j] >= 0)
                ok((Middle[j] < Middle[i]) == (Order[j] < Order[i]), "%s: characters %d and %d are at %d and %d\n",
                   wine_dbgstr_w(Text), j, i, Middle[j], Middle[i]);
        }
    }
    ScriptStringFree(&Analysis);
}

/* Moves what is drawn to the left edge */
static void
MoveLeft(DWORD *Pixels)
{
    INT x, y, First = CX;

    for (y = 0; y < CY; y++)
        for (x = 0; x < First; x++)
            if ((Pixels[y * CX + x] & 0xffffff) != 0xffffff)
                First = x;
    for (y = 0; y < CY; y++)
        for (x = 0; x < CX; x++)
            Pixels[y * CX + x] = x + First < CX ? Pixels[y * CX + x + First] : 0xffffff;
}

static void
DrawAnalysis(PCWSTR Text, BOOL FromRight)
{
    SCRIPT_STRING_ANALYSIS Analysis;
    INT Length = lstrlenW(Text);
    HRESULT Result;

    Result = ScriptStringAnalyse(MemoryDc, Text, Length, 3 * Length / 2 + 16, -1,
                                 SSA_GLYPHS | SSA_FALLBACK | (FromRight ? SSA_RTL : 0), 0, NULL, NULL, NULL, NULL, NULL, &Analysis);
    ok(Result == S_OK, "%s: 0x%lx\n", wine_dbgstr_w(Text), Result);
    if (Result != S_OK)
        return;
    Result = ScriptStringOut(Analysis, 0, 0, 0, NULL, 0, 0, FALSE);
    ok(Result == S_OK, "%s: 0x%lx\n", wine_dbgstr_w(Text), Result);
    ScriptStringFree(&Analysis);
}

static void
DrawFrom(UINT Way, PCWSTR Text, BOOL Mirrored, BOOL FromRight, DWORD *Pixels)
{
    RECT Rect = { 0, 0, CX, CY };

    SetLayout(MemoryDc, 0);
    SetTextAlign(MemoryDc, TA_LEFT);
    FillRect(MemoryDc, &Rect, GetStockObject(WHITE_BRUSH));
    SetBkMode(MemoryDc, TRANSPARENT);
    SetLayout(MemoryDc, Mirrored ? LAYOUT_RTL : 0);
    if (Way == 1)
        SetTextAlign(MemoryDc, FromRight ? TA_RTLREADING : TA_LEFT);
    if (Way < 2)
        ExtTextOutW(MemoryDc, 0, 0, !Way && FromRight ? ETO_RTLREADING : 0, NULL, Text, lstrlenW(Text), NULL);
    else if (Way == 2)
        DrawTextW(MemoryDc, Text, -1, &Rect, DT_SINGLELINE | (FromRight ? DT_RTLREADING : 0));
    else
        DrawAnalysis(Text, FromRight);
    SetLayout(MemoryDc, 0);
    SetTextAlign(MemoryDc, TA_LEFT);
    GdiFlush();
    memcpy(Pixels, Bits, CX * CY * sizeof(DWORD));
    MoveLeft(Pixels);
}

/* What one picture shows and the other one does not show near the same place, as letters can move a little on a mirrored surface */
static UINT
CountOther(const DWORD *First, const DWORD *Second)
{
    INT x, y, Near;
    UINT Count = 0;

    for (y = 0; y < CY; y++)
    {
        for (x = 0; x < CX; x++)
        {
            if ((First[y * CX + x] & 0xffffff) == 0xffffff)
                continue;
            for (Near = max(x - 1, 0); Near <= min(x + 1, CX - 1) && (Second[y * CX + Near] & 0xffffff) == 0xffffff; Near++)
                ;
            Count += Near > min(x + 1, CX - 1);
        }
    }
    return Count;
}

/* A mirrored surface turns the reading order of the caller around */
static void
Test_Mirrored(void)
{
    static const char * const Ways[] = { "ExtTextOut", "TA_RTLREADING", "DrawText", "ScriptStringOut" };
    static const PCWSTR Texts[] =
    {
        L"nas:", L"a.b!", L"\x5D0\x5D9.,", L"Wi \x5D0\x5D9", L"\x5D0\x5D9 Wi", L"Wi 12 \x5D0\x5D9 a", L"W&i..", L"\x5D0&\x5D9..", L"Wi &\x5D0\x5D9"
    };
    static DWORD Plain[2][CX * CY], Mirrored[CX * CY];
    UINT Way, i, FromRight, Turned, Same;

    for (Way = 0; Way < ARRAYSIZE(Ways); Way++)
    {
        for (i = 0; i < ARRAYSIZE(Texts); i++)
        {
            DrawFrom(Way, Texts[i], FALSE, FALSE, Plain[0]);
            DrawFrom(Way, Texts[i], FALSE, TRUE, Plain[1]);
            ok(CountOther(Plain[0], Plain[1]) != 0, "%s, %s: looks the same in both reading orders\n", Ways[Way], wine_dbgstr_w(Texts[i]));
            for (FromRight = 0; FromRight < 2; FromRight++)
            {
                DrawFrom(Way, Texts[i], TRUE, FromRight, Mirrored);
                Turned = CountOther(Plain[!FromRight], Mirrored) + CountOther(Mirrored, Plain[!FromRight]);
                Same = CountOther(Plain[FromRight], Mirrored) + CountOther(Mirrored, Plain[FromRight]);
                ok(Turned < Same, "%s, %s read from the %s: not turned around on a mirrored surface, %u and %u pixels differ\n",
                   Ways[Way], wine_dbgstr_w(Texts[i]), FromRight ? "right" : "left", Turned, Same);
            }
        }
    }
}

static void
Test_Placement(void)
{
    static const struct
    {
        PCWSTR Text;
        UINT Order[2][5];
    } Tests[] =
    {
        { L"WW..", { { 0, 1, 2, 3 }, { 2, 3, 1, 0 } } },
        { L"\x5D0\x5D0..", { { 1, 0, 2, 3 }, { 3, 2, 1, 0 } } },
        { L"WW \x5D0\x5D0", { { 0, 1, 2, 4, 3 }, { 3, 4, 2, 1, 0 } } },
        { L"\x5D0\x5D0 WW", { { 1, 0, 2, 3, 4 }, { 4, 3, 2, 0, 1 } } },
    };
    UINT i, j, Mirrored, Length;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        Length = lstrlenW(Tests[i].Text);
        for (Mirrored = 0; Mirrored < 2; Mirrored++)
        {
            WCHAR Out[8] = L"";
            UINT Order[8] = { 0 };
            GCP_RESULTSW Results = { sizeof(Results) };

            Results.lpOutString = Out;
            Results.lpOrder = Order;
            Results.nGlyphs = ARRAYSIZE(Order);
            SetLayout(MemoryDc, Mirrored ? LAYOUT_RTL : 0);
            ok(GetCharacterPlacementW(MemoryDc, Tests[i].Text, Length, 0, &Results, GCP_REORDER) != 0, "failed, error %lu\n", GetLastError());
            SetLayout(MemoryDc, 0);
            for (j = 0; j < Length; j++)
            {
                ok(Order[j] == Tests[i].Order[Mirrored][j], "%s, mirrored %u: character %u is at %u instead of %u\n",
                   wine_dbgstr_w(Tests[i].Text), Mirrored, j, Order[j], Tests[i].Order[Mirrored][j]);
            }
        }
    }
}

START_TEST(TextReadingOrder)
{
    static const struct
    {
        BOOL Extended;
        UINT Plain, Marked;
        UINT Align;
    } Calls[] =
    {
        { TRUE, 0, ETO_RTLREADING, TA_LEFT },
        { TRUE, ETO_CLIPPED, ETO_CLIPPED | ETO_RTLREADING, TA_LEFT },
        { TRUE, 0, 0, TA_RTLREADING },
        { FALSE, DT_SINGLELINE, DT_SINGLELINE | DT_RTLREADING, TA_LEFT },
        { FALSE, DT_WORDBREAK, DT_WORDBREAK | DT_RTLREADING, TA_LEFT },
        { FALSE, DT_NOCLIP, DT_NOCLIP | DT_RTLREADING, TA_LEFT },
    };
    /* what is read from the right, and how it looks when it is read from the left */
    static const PCWSTR Texts[][2] =
    {
        { L"nas:", L":nas" },
        { L"a.b!", L"!a.b" },
        { L"(nas", L"nas)" },
        { L"\x5D0: ab cd", L"ab cd :\x5D0" },
        { L"\x5D0, \x202A" L"ab/cd\x202C", L"ab/cd ,\x5D0" },
        { L"\x5D0-\x202AY,\x202C, ab, cd", L"Y,, ab, cd-\x5D0" },
    };
    static DWORD Plain[CX * CY], Swapped[CX * CY], Marked[CX * CY];
    BITMAPINFO Info = { { sizeof(Info.bmiHeader), CX, -CY, 1, 32, BI_RGB } };
    HBITMAP Bitmap, OldBitmap;
    HFONT OldFont;
    INT First, Last, p;
    UINT i, t;

    MemoryDc = CreateCompatibleDC(NULL);
    Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    ok(MemoryDc && Bitmap, "Nothing to draw on: %lu\n", GetLastError());
    if (!MemoryDc || !Bitmap)
        return;
    OldBitmap = SelectObject(MemoryDc, Bitmap);
    OldFont = SelectObject(MemoryDc, GetStockObject(DEFAULT_GUI_FONT));
    Test_Positions(L"\x5D0: a-b", L"a-b :\x5D0");
    Test_Positions(L"\x5D0: \x202A\\s/h\x202C", L"\\s/h :\x5D0");
    Test_Positions(L"\x5D0 ab,\x5D1", L"\x5D1,ab \x5D0");
    for (i = 0; i < ARRAYSIZE(Calls); i++)
    {
        for (t = 0; t < ARRAYSIZE(Texts); t++)
        {
            SetTextAlign(MemoryDc, TA_LEFT);
            Draw(Calls[i].Extended, Calls[i].Plain, Texts[t][0], Plain);
            Draw(Calls[i].Extended, Calls[i].Plain, Texts[t][1], Swapped);
            SetTextAlign(MemoryDc, Calls[i].Align);
            Draw(Calls[i].Extended, Calls[i].Marked, Texts[t][0], Marked);
            ok(memcmp(Plain, Swapped, sizeof(Plain)), "%u, text %u: nothing can be told from the picture\n", i, t);
            for (p = 0, First = CX, Last = -1; p < CX * CY; p++)
            {
                if (Marked[p] != Swapped[p])
                {
                    First = min(First, p % CX);
                    Last = max(Last, p % CX);
                }
            }
            ok(Last < 0, "%u, text %u: columns %d to %d differ, %s\n", i, t, First, Last,
               memcmp(Marked, Plain, sizeof(Marked)) ? "another picture" : "read from the left");
        }
    }
    SetTextAlign(MemoryDc, TA_LEFT);
    Test_Mirrored();
    Test_Placement();
    SelectObject(MemoryDc, OldFont);
    SelectObject(MemoryDc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(MemoryDc);
}
