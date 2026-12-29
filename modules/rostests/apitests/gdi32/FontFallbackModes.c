/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test text drawn with other fonts in rotated, scaled, recorded and unusual cases
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <strsafe.h>
#include <usp10.h>

#define SIDE 300

static DWORD *s_Bits;
static DWORD s_Reference[SIDE * SIDE];

static const struct
{
    const char *Name;
    PCWSTR First, Second;
} s_Scripts[] =
{
    { "Hebrew",  L"\x5E9\x5DC\x5D5\x5DD",           L"\x5E9\x5DC\x5D5\x5D0" },
    { "Thai",    L"\xE2A\xE27\xE31\xE2A",           L"\xE2A\xE27\xE31\xE0A" },
    { "Hindi",   L"\x928\x92E\x938\x94D\x924\x947", L"\x928\x92E\x938\x94D\x924\x940" },
    { "Chinese", L"\x4F60\x597D",                   L"\x4F60\x4E16" },
    { "Emoji",   L"\xD83D\xDE00",                   L"\xD83D\xDE0E" },
    { "Mixed",   L"ab \x5E9\x5DC \x928\x92E cd",    L"ab \x5E9\x5DD \x928\x92E cd" },
};

static void
Clear(void)
{
    GdiFlush();
    memset(s_Bits, 0xFF, SIDE * SIDE * sizeof(DWORD));
}

static int
Differences(const DWORD *First, const DWORD *Second)
{
    int i, Count = 0;

    for (i = 0; i < SIDE * SIDE; i++)
        Count += ((First[i] ^ Second[i]) & 0xFFFFFF) != 0;
    return Count;
}

static int
Ink(const DWORD *Bits, RECT *Bounds)
{
    int i, Count = 0;

    SetRect(Bounds, SIDE, SIDE, -1, -1);
    for (i = 0; i < SIDE * SIDE; i++)
    {
        if ((Bits[i] & 0xFFFFFF) == 0xFFFFFF)
            continue;
        Count++;
        Bounds->left = min(Bounds->left, i % SIDE);
        Bounds->right = max(Bounds->right, i % SIDE);
        Bounds->top = min(Bounds->top, i / SIDE);
        Bounds->bottom = max(Bounds->bottom, i / SIDE);
    }
    return Count;
}

static HFONT
MakeFont(PCWSTR Face, int Escapement, BYTE CharSet)
{
    return CreateFontW(-24, 0, Escapement, Escapement, FW_NORMAL, FALSE, FALSE, FALSE, CharSet, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, Face);
}

static void
TestRotated(HDC hdc, PCWSTR Face)
{
    static const int s_Angles[] = { 900, 1800, 2700, 450 };
    RECT Bounds;
    UINT i, j;

    for (j = 0; j < _countof(s_Angles); j++)
    {
        HFONT Font = MakeFont(Face, s_Angles[j], DEFAULT_CHARSET);
        HGDIOBJ Old = SelectObject(hdc, Font);

        for (i = 0; i < _countof(s_Scripts); i++)
        {
            Clear();
            TextOutW(hdc, SIDE / 2, SIDE / 2, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
            GdiFlush();
            ok(Ink(s_Bits, &Bounds) > 0, "%ls %s at %d: blank\n", Face, s_Scripts[i].Name, s_Angles[j]);
            memcpy(s_Reference, s_Bits, sizeof(s_Reference));
            Clear();
            TextOutW(hdc, SIDE / 2, SIDE / 2, s_Scripts[i].Second, lstrlenW(s_Scripts[i].Second));
            GdiFlush();
            ok(Differences(s_Reference, s_Bits) > 0, "%ls %s at %d: other letters look the same\n", Face,
               s_Scripts[i].Name, s_Angles[j]);
        }
        SelectObject(hdc, Old);
        DeleteObject(Font);
    }
}

/* The turned text is the straight text, turned around the point where it starts */
static void
TestTurnedPlaces(HDC hdc)
{
    static const UINT s_Aligns[] = { TA_TOP, TA_BASELINE, TA_BOTTOM, TA_RIGHT | TA_TOP, TA_CENTER | TA_BASELINE };
    HFONT Straight = MakeFont(L"Segoe UI", 0, DEFAULT_CHARSET), Turned = MakeFont(L"Segoe UI", 900, DEFAULT_CHARSET);
    HGDIOBJ Old = GetCurrentObject(hdc, OBJ_FONT);
    RECT First, Second;
    UINT i, j;

    for (j = 0; j < _countof(s_Aligns); j++)
    {
        SetTextAlign(hdc, s_Aligns[j]);
        for (i = 0; i < _countof(s_Scripts); i++)
        {
            SelectObject(hdc, Straight);
            Clear();
            TextOutW(hdc, SIDE / 2, SIDE / 2, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
            GdiFlush();
            Ink(s_Bits, &First);
            SelectObject(hdc, Turned);
            Clear();
            TextOutW(hdc, SIDE / 2, SIDE / 2, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
            GdiFlush();
            Ink(s_Bits, &Second);
            ok(abs((Second.left - SIDE / 2) - (First.top - SIDE / 2)) <= 3 &&
               abs((Second.right - SIDE / 2) - (First.bottom - SIDE / 2)) <= 3 &&
               abs((SIDE / 2 - Second.bottom) - (First.left - SIDE / 2)) <= 3 &&
               abs((SIDE / 2 - Second.top) - (First.right - SIDE / 2)) <= 3,
               "%s align 0x%x: turned %ld,%ld-%ld,%ld, straight %ld,%ld-%ld,%ld\n", s_Scripts[i].Name, s_Aligns[j],
               Second.left, Second.top, Second.right, Second.bottom, First.left, First.top, First.right, First.bottom);
        }
    }
    SetTextAlign(hdc, TA_LEFT);
    SelectObject(hdc, Old);
    DeleteObject(Straight);
    DeleteObject(Turned);
}

/* Steps between the letters go along the line of turned text */
static void
TestTurnedSteps(HDC hdc)
{
    static const WCHAR s_Text[] = L"HILE";
    static const LONG s_Angles[] = { 900, 1800, 2700, 450 };
    HGDIOBJ Old = GetCurrentObject(hdc, OBJ_FONT);
    INT Steps[_countof(s_Text) - 1], Pairs[2 * (_countof(s_Text) - 1)] = { 0 };
    RECT Plain, Stepped;
    HFONT Font;
    UINT i, j;

    for (i = 0; i < _countof(s_Angles); i++)
    {
        Font = MakeFont(L"Segoe UI", s_Angles[i], DEFAULT_CHARSET);
        SelectObject(hdc, Font);
        ok(GetCharWidth32W(hdc, 'A', 'A', Steps) != 0, "error %lu\n", GetLastError());
        for (j = 0; j < _countof(Steps); j++)
        {
            GetCharWidth32W(hdc, s_Text[j], s_Text[j], &Steps[j]);
            Pairs[2 * j] = Steps[j];
        }
        Clear();
        ExtTextOutW(hdc, SIDE / 2, SIDE / 2, 0, NULL, s_Text, _countof(Steps), NULL);
        GdiFlush();
        Ink(s_Bits, &Plain);
        for (j = 0; j < 2; j++)
        {
            Clear();
            ExtTextOutW(hdc, SIDE / 2, SIDE / 2, j ? ETO_PDY : 0, NULL, s_Text, _countof(Steps), j ? Pairs : Steps);
            GdiFlush();
            Ink(s_Bits, &Stepped);
            ok(abs(Stepped.left - Plain.left) <= 2 && abs(Stepped.top - Plain.top) <= 2 &&
               abs(Stepped.right - Plain.right) <= 2 && abs(Stepped.bottom - Plain.bottom) <= 2,
               "angle %ld, %s: %ld,%ld-%ld,%ld and not %ld,%ld-%ld,%ld\n", s_Angles[i], j ? "pairs" : "steps", Stepped.left,
               Stepped.top, Stepped.right, Stepped.bottom, Plain.left, Plain.top, Plain.right, Plain.bottom);
        }
        SelectObject(hdc, Old);
        DeleteObject(Font);
    }
}

static void
TestMapping(HDC hdc)
{
    static const UINT s_Aligns[] = { TA_TOP, TA_BASELINE, TA_BOTTOM, TA_RIGHT | TA_TOP, TA_CENTER | TA_BASELINE };
    HFONT Font = MakeFont(L"Segoe UI", 0, DEFAULT_CHARSET);
    HGDIOBJ Old = SelectObject(hdc, Font);
    RECT Up, Down, Left;
    UINT i, j, Mode;

    SetBkColor(hdc, RGB(0, 255, 0));
    for (Mode = TRANSPARENT; Mode <= OPAQUE; Mode++)
    {
        SetBkMode(hdc, Mode);
        for (j = 0; j < _countof(s_Aligns); j++)
        {
            SetTextAlign(hdc, s_Aligns[j]);
            for (i = 0; i < _countof(s_Scripts); i++)
            {
                Clear();
                TextOutW(hdc, 150, 150, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
                GdiFlush();
                Ink(s_Bits, &Down);
                SetMapMode(hdc, MM_ANISOTROPIC);
                SetWindowExtEx(hdc, 1, 1, NULL);
                SetViewportExtEx(hdc, 1, -1, NULL);
                Clear();
                TextOutW(hdc, 150, -150, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
                GdiFlush();
                Ink(s_Bits, &Up);
                SetViewportExtEx(hdc, -1, 1, NULL);
                Clear();
                TextOutW(hdc, -150, 150, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
                GdiFlush();
                Ink(s_Bits, &Left);
                SetMapMode(hdc, MM_TEXT);
                ok(abs(Up.left - Down.left) <= 2 && abs(Up.top - Down.top) <= 1 && abs(Up.right - Down.right) <= 2 &&
                   abs(Up.bottom - Down.bottom) <= 1,
                   "%s align 0x%x mode %u: %ld,%ld-%ld,%ld with the y axis up, not %ld,%ld-%ld,%ld\n", s_Scripts[i].Name,
                   s_Aligns[j], Mode, Up.left, Up.top, Up.right, Up.bottom, Down.left, Down.top, Down.right, Down.bottom);
                ok(abs(Left.left - Down.left) <= 2 && abs(Left.top - Down.top) <= 1 && abs(Left.right - Down.right) <= 2 &&
                   abs(Left.bottom - Down.bottom) <= 1,
                   "%s align 0x%x mode %u, x to the left: %ld,%ld-%ld,%ld and not %ld,%ld-%ld,%ld\n", s_Scripts[i].Name,
                   s_Aligns[j], Mode, Left.left, Left.top, Left.right, Left.bottom, Down.left, Down.top, Down.right, Down.bottom);
            }
        }
    }
    SetTextAlign(hdc, TA_LEFT);
    SetBkMode(hdc, TRANSPARENT);
    SetBkColor(hdc, RGB(255, 255, 255));
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

/* The letters of another font stand where the letters of the font itself do, whoever turns or mirrors them */
static VOID
CheckPlace(PCSTR Way, LONG Angle, UINT Align, PCSTR Name, const RECT *Rect, const RECT *Latin)
{
    LONG Off = Angle % 1800 == 0 ? (Rect->top + Rect->bottom) - (Latin->top + Latin->bottom) :
                                   (Rect->left + Rect->right) - (Latin->left + Latin->right);

    ok(!IsRectEmpty(Rect) && abs(Off) <= 14, "%s, angle %ld, align 0x%x, %s: %ld,%ld-%ld,%ld but Latin %ld,%ld-%ld,%ld\n", Way, Angle,
       Align, Name, Rect->left, Rect->top, Rect->right, Rect->bottom, Latin->left, Latin->top, Latin->right, Latin->bottom);
}

static VOID
TestAdvanced(HDC hdc)
{
    static const UINT s_Aligns[] = { TA_TOP, TA_BASELINE, TA_BOTTOM };
    HFONT Font = MakeFont(L"Segoe UI", 0, DEFAULT_CHARSET);
    HGDIOBJ Old = SelectObject(hdc, Font);
    RECT Rect, Latin;
    UINT i, j;

    for (j = 0; j < _countof(s_Aligns); j++)
        for (i = 0; i <= _countof(s_Scripts); i++)
        {
            PCWSTR Text = i ? s_Scripts[i - 1].First : L"Hello";

            SetGraphicsMode(hdc, GM_ADVANCED);
            SetMapMode(hdc, MM_ANISOTROPIC);
            SetWindowExtEx(hdc, 1, 1, NULL);
            SetViewportExtEx(hdc, 1, -1, NULL);
            SetTextAlign(hdc, s_Aligns[j]);
            Clear();
            TextOutW(hdc, 150, -150, Text, lstrlenW(Text));
            GdiFlush();
            Ink(s_Bits, i ? &Rect : &Latin);
            if (i)
                CheckPlace("advanced, y up", 0, s_Aligns[j], s_Scripts[i - 1].Name, &Rect, &Latin);
            SetMapMode(hdc, MM_TEXT);
            SetGraphicsMode(hdc, GM_COMPATIBLE);
        }
    SetTextAlign(hdc, TA_LEFT);
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

/* The widths of the letters are together the width of the text, and that is how far it moves the position */
static VOID
TestWidths(HDC hdc)
{
    static const PCWSTR s_Faces[] = { L"Segoe UI", L"Tahoma", L"Nirmala UI" };
    SCRIPT_STRING_ANALYSIS Analysis;
    HGDIOBJ Old = GetCurrentObject(hdc, OBJ_FONT);
    INT Widths[64], Sum, Count, j;
    const SIZE *Whole;
    POINT Position;
    SIZE Size;
    UINT i, f;
    HFONT Font;
    HRESULT hr;

    for (f = 0; f < _countof(s_Faces); f++)
    {
        Font = MakeFont(s_Faces[f], 0, DEFAULT_CHARSET);
        SelectObject(hdc, Font);
        for (i = 0; i < _countof(s_Scripts); i++)
        {
            PCWSTR Text = s_Scripts[i].First;

            Count = lstrlenW(Text);
            ok(Count <= (INT)_countof(Widths), "%d letters\n", Count);
            hr = ScriptStringAnalyse(hdc, Text, Count, 3 * Count + 16, -1, SSA_GLYPHS | SSA_FALLBACK | SSA_LINK, 0, NULL, NULL,
                                     NULL, NULL, NULL, &Analysis);
            ok(hr == S_OK, "0x%lx\n", hr);
            if (hr != S_OK)
                continue;
            hr = ScriptStringGetLogicalWidths(Analysis, Widths);
            ok(hr == S_OK, "0x%lx\n", hr);
            for (j = Sum = 0; j < Count; j++)
                Sum += Widths[j];
            Whole = ScriptString_pSize(Analysis);
            ok(Whole && Sum == Whole->cx, "%ls %s: letters %d, text %ld\n", s_Faces[f], s_Scripts[i].Name, Sum, Whole ? Whole->cx : -1);
            ScriptStringFree(&Analysis);
            SetTextAlign(hdc, TA_UPDATECP);
            MoveToEx(hdc, 10, 10, NULL);
            TextOutW(hdc, 0, 0, Text, Count);
            GetCurrentPositionEx(hdc, &Position);
            SetTextAlign(hdc, 0);
            GetTextExtentPoint32W(hdc, Text, Count, &Size);
            ok(abs(Position.x - 10 - Size.cx) <= 1, "%ls %s: moved %ld, extent %ld\n", s_Faces[f], s_Scripts[i].Name, Position.x - 10, Size.cx);
        }
        SelectObject(hdc, Old);
        DeleteObject(Font);
    }
}

static VOID
TestDirect(HDC hdc)
{
    static const PCSTR s_Ways[] = { "mirrored", "direct", "direct, y up" };
    static const LONG s_Angles[] = { 0, 900, 2700 };
    static const UINT s_Aligns[] = { TA_TOP, TA_BASELINE, TA_BOTTOM };
    HGDIOBJ Old = GetCurrentObject(hdc, OBJ_FONT);
    SCRIPT_STRING_ANALYSIS Analysis;
    RECT Rect, Latin;
    POINT Position;
    SIZE Size;
    UINT i, j, k, Way;
    HFONT Font;
    HRESULT hr;

    for (k = 0; k < _countof(s_Angles); k++)
    {
        Font = MakeFont(L"Segoe UI", s_Angles[k], DEFAULT_CHARSET);
        SelectObject(hdc, Font);
        for (j = 0; j < _countof(s_Aligns); j++)
            for (Way = 0; Way < _countof(s_Ways); Way++)
                for (i = 0; i <= _countof(s_Scripts); i++)
                {
                    PCWSTR Text = i ? s_Scripts[i - 1].First : L"Hello";
                    INT Count = lstrlenW(Text);

                    Clear();
                    SetTextAlign(hdc, s_Aligns[j]);
                    if (Way == 0)
                        SetLayout(hdc, LAYOUT_RTL);
                    if (Way == 2)
                    {
                        SetMapMode(hdc, MM_ANISOTROPIC);
                        SetWindowExtEx(hdc, 1, 1, NULL);
                        SetViewportExtEx(hdc, 1, -1, NULL);
                    }
                    if (Way == 0)
                    {
                        TextOutW(hdc, 150, 150, Text, Count);
                        GdiFlush();
                        Ink(s_Bits, i ? &Rect : &Latin);
                        SetTextAlign(hdc, s_Aligns[j] | TA_UPDATECP);
                        MoveToEx(hdc, 150, 150, NULL);
                        TextOutW(hdc, 0, 0, Text, Count);
                        GetCurrentPositionEx(hdc, &Position);
                        GetTextExtentPoint32W(hdc, Text, Count, &Size);
                        if (!i)
                            continue;
                        ok(abs(Position.x - 150 - (s_Angles[k] ? 0 : Size.cx)) <= 1 &&
                           abs(Position.y - 150 - (s_Angles[k] == 900 ? -Size.cx : s_Angles[k] ? Size.cx : 0)) <= 1,
                           "mirrored, angle %ld, %s: position %ld,%ld, width %ld\n", s_Angles[k], s_Scripts[i - 1].Name,
                           Position.x, Position.y, Size.cx);
                    }
                    else
                    {
                        hr = ScriptStringAnalyse(hdc, Text, Count, 3 * Count + 16, -1, SSA_GLYPHS | SSA_FALLBACK | SSA_LINK, 0,
                                                 NULL, NULL, NULL, NULL, NULL, &Analysis);
                        ok(hr == S_OK, "0x%lx\n", hr);
                        ScriptStringOut(Analysis, 150, Way == 2 ? -150 : 150, 0, NULL, 0, 0, FALSE);
                        ScriptStringFree(&Analysis);
                    }
                    GdiFlush();
                    SetLayout(hdc, 0);
                    SetMapMode(hdc, MM_TEXT);
                    Ink(s_Bits, i ? &Rect : &Latin);
                    if (i)
                        CheckPlace(s_Ways[Way], s_Angles[k], s_Aligns[j], s_Scripts[i - 1].Name, &Rect, &Latin);
                    if (i && Way == 0 && s_Angles[k] == 0)
                        ok(abs(Rect.right - (SIDE - 150)) <= 6, "mirrored %s ends at %ld\n", s_Scripts[i - 1].Name, Rect.right);
                }
        SelectObject(hdc, Old);
        DeleteObject(Font);
    }

    Font = MakeFont(L"Segoe UI", 0, DEFAULT_CHARSET);
    SelectObject(hdc, Font);
    SetTextAlign(hdc, TA_RIGHT);
    for (i = 0; i < _countof(s_Scripts); i++)
    {
        Clear();
        TextOutW(hdc, 150, 150, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
        GdiFlush();
        Ink(s_Bits, &Rect);
        ok(abs(Rect.right - 150) <= 6, "%s aligned to the right ends at %ld\n", s_Scripts[i].Name, Rect.right);
    }
    SetTextAlign(hdc, TA_LEFT);
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

static void
TestBaseFont(HDC hdc)
{
    static const struct { const char *Name; int Stock; PCWSTR Face; } s_Fonts[] =
    {
        { "SYSTEM_FONT", SYSTEM_FONT, NULL }, { "OEM_FIXED_FONT", OEM_FIXED_FONT, NULL },
        { "ANSI_FIXED_FONT", ANSI_FIXED_FONT, NULL }, { "ANSI_VAR_FONT", ANSI_VAR_FONT, NULL },
        { "SYSTEM_FIXED_FONT", SYSTEM_FIXED_FONT, NULL }, { "Courier New", -1, L"Courier New" },
    };
    WCHAR Text[32];
    SIZE Size;
    UINT i, j;
    int x, y, Count;

    for (j = 0; j < _countof(s_Fonts); j++)
    {
        HFONT Font = s_Fonts[j].Face ? MakeFont(s_Fonts[j].Face, 0, DEFAULT_CHARSET) : GetStockObject(s_Fonts[j].Stock);
        HGDIOBJ Old = SelectObject(hdc, Font);

        GetTextExtentPoint32W(hdc, L"Wag", 3, &Size);
        Clear();
        TextOutW(hdc, 20, 50, L"Wag", 3);
        GdiFlush();
        memcpy(s_Reference, s_Bits, sizeof(s_Reference));
        for (i = 0; i < _countof(s_Scripts) - 1; i++)
        {
            StringCchPrintfW(Text, _countof(Text), L"Wag %s", s_Scripts[i].First);
            Clear();
            TextOutW(hdc, 20, 50, Text, lstrlenW(Text));
            GdiFlush();
            for (Count = 0, y = 0; y < SIDE; y++)
            {
                for (x = 0; x < 20 + Size.cx; x++)
                    Count += ((s_Bits[y * SIDE + x] ^ s_Reference[y * SIDE + x]) & 0xFFFFFF) != 0;
            }
            ok(Count == 0, "%s with %s: %d pixels of the Latin letters changed\n", s_Fonts[j].Name, s_Scripts[i].Name, Count);
        }
        SelectObject(hdc, Old);
        if (s_Fonts[j].Face)
            DeleteObject(Font);
    }
}

static void
TestSymbols(HDC hdc)
{
    static const PCWSTR s_Faces[] = { L"Marlett", L"Wingdings", L"Symbol" };
    WCHAR Face[LF_FACESIZE];
    RECT Left, Right, Mirrored;
    int Letter, Plain, Reading, Layout;
    UINT i;

    for (i = 0; i < _countof(s_Faces); i++)
    {
        HFONT Font = MakeFont(s_Faces[i], 0, SYMBOL_CHARSET);
        HGDIOBJ Old = SelectObject(hdc, Font);

        GetTextFaceW(hdc, _countof(Face), Face);
        if (lstrcmpiW(Face, s_Faces[i]))
        {
            trace("%ls is %ls here\n", s_Faces[i], Face);
            SelectObject(hdc, Old);
            DeleteObject(Font);
            continue;
        }
        for (Letter = 'a'; Letter <= 'h'; Letter++)
        {
            WCHAR Text = (WCHAR)Letter;

            Clear();
            ExtTextOutW(hdc, 100, 100, 0, NULL, &Text, 1, NULL);
            GdiFlush();
            Plain = Ink(s_Bits, &Left);
            memcpy(s_Reference, s_Bits, sizeof(s_Reference));
            Clear();
            ExtTextOutW(hdc, 100, 100, ETO_RTLREADING, NULL, &Text, 1, NULL);
            GdiFlush();
            Reading = Ink(s_Bits, &Right);
            ok(Plain > 0 && Differences(s_Reference, s_Bits) == 0, "%ls %c: other picture when read from the right, %d and %d pixels\n",
               s_Faces[i], Letter, Plain, Reading);
            Clear();
            SetLayout(hdc, LAYOUT_RTL);
            ExtTextOutW(hdc, 100, 100, 0, NULL, &Text, 1, NULL);
            GdiFlush();
            SetLayout(hdc, 0);
            Layout = Ink(s_Bits, &Mirrored);
            ok(Layout == Plain && Mirrored.right - Mirrored.left == Left.right - Left.left,
               "%ls %c: other picture in a mirrored DC, %d and %d pixels\n", s_Faces[i], Letter, Plain, Layout);
        }
        Clear();
        ExtTextOutW(hdc, 100, 100, 0, NULL, L"ad", 2, NULL);
        GdiFlush();
        memcpy(s_Reference, s_Bits, sizeof(s_Reference));
        Clear();
        ExtTextOutW(hdc, 100, 100, ETO_RTLREADING, NULL, L"ad", 2, NULL);
        GdiFlush();
        ok(Differences(s_Reference, s_Bits) == 0, "%ls: two pictures change places when read from the right\n", s_Faces[i]);
        SelectObject(hdc, Old);
        DeleteObject(Font);
    }
}

static int s_Records[EMR_MAX + 1];

static int CALLBACK
CountRecord(HDC hdc, HANDLETABLE *Table, const ENHMETARECORD *Record, int Handles, LPARAM Param)
{
    if (Record->iType <= EMR_MAX)
        s_Records[Record->iType]++;
    return 1;
}

static void
TestMetafile(HDC hdc)
{
    HFONT Font = MakeFont(L"Segoe UI", 0, DEFAULT_CHARSET);
    HENHMETAFILE File;
    HGDIOBJ Old;
    HDC hdcFile;
    RECT Bounds;
    UINT i;
    int Repeat;

    for (i = 0; i < _countof(s_Scripts); i++)
    {
        for (Repeat = 1; Repeat <= 2; Repeat++)
        {
            hdcFile = CreateEnhMetaFileW(hdc, NULL, NULL, NULL);
            ok(hdcFile != NULL, "no metafile\n");
            if (!hdcFile)
                continue;
            Old = SelectObject(hdcFile, Font);
            SetBkMode(hdcFile, TRANSPARENT);
            ok(TextOutW(hdcFile, 20, 50, s_Scripts[i].First, lstrlenW(s_Scripts[i].First)), "TextOutW failed\n");
            if (Repeat == 2)
                ok(TextOutW(hdcFile, 20, 150, s_Scripts[i].First, lstrlenW(s_Scripts[i].First)), "TextOutW failed\n");
            SelectObject(hdcFile, Old);
            File = CloseEnhMetaFile(hdcFile);
            memset(s_Records, 0, sizeof(s_Records));
            EnumEnhMetaFile(NULL, File, CountRecord, NULL, NULL);
            trace("%s x%d: texts %d, small %d, save %d, restore %d, select %d, fonts %d, align %d, modes %d\n", s_Scripts[i].Name,
                  Repeat, s_Records[EMR_EXTTEXTOUTW], s_Records[EMR_SMALLTEXTOUT], s_Records[EMR_SAVEDC],
                  s_Records[EMR_RESTOREDC], s_Records[EMR_SELECTOBJECT], s_Records[EMR_EXTCREATEFONTINDIRECTW],
                  s_Records[EMR_SETTEXTALIGN], s_Records[EMR_SETBKMODE]);
            ok(s_Records[EMR_EXTTEXTOUTW] == Repeat, "%s x%d: %d texts\n", s_Scripts[i].Name, Repeat, s_Records[EMR_EXTTEXTOUTW]);
            ok(s_Records[EMR_EXTCREATEFONTINDIRECTW] <= 4 * Repeat, "%s x%d: %d fonts\n", s_Scripts[i].Name, Repeat,
               s_Records[EMR_EXTCREATEFONTINDIRECTW]);
            ok(s_Records[EMR_SAVEDC] == 0 && s_Records[EMR_SETTEXTALIGN] == 0 && s_Records[EMR_SETBKMODE] == 1,
               "%s x%d: the metafile holds the steps of the drawing\n", s_Scripts[i].Name, Repeat);
            Clear();
            SetRect(&Bounds, 0, 0, SIDE, SIDE);
            ok(PlayEnhMetaFile(hdc, File, &Bounds) || GetLastError() == 0, "PlayEnhMetaFile failed\n");
            GdiFlush();
            ok(Ink(s_Bits, &Bounds) > 0, "%s: blank when played\n", s_Scripts[i].Name);
            DeleteEnhMetaFile(File);
        }
    }
    DeleteObject(Font);
}

static void
TestPath(HDC hdc)
{
    HFONT Font = MakeFont(L"Segoe UI", 0, DEFAULT_CHARSET);
    HGDIOBJ Old = SelectObject(hdc, Font);
    RECT Direct, Filled;
    HGDIOBJ OldBrush;
    UINT i;

    for (i = 0; i < _countof(s_Scripts); i++)
    {
        /* TODO: LiberNT borrows no Chinese letters for a path */
        if (!strcmp(s_Scripts[i].Name, "Chinese"))
            continue;
        Clear();
        TextOutW(hdc, 20, 50, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
        GdiFlush();
        Ink(s_Bits, &Direct);
        Clear();
        OldBrush = SelectObject(hdc, GetStockObject(BLACK_BRUSH));
        ok(BeginPath(hdc), "BeginPath failed\n");
        TextOutW(hdc, 20, 50, s_Scripts[i].First, lstrlenW(s_Scripts[i].First));
        ok(EndPath(hdc), "EndPath failed\n");
        ok(FillPath(hdc), "%s: FillPath failed\n", s_Scripts[i].Name);
        GdiFlush();
        SelectObject(hdc, OldBrush);
        ok(Ink(s_Bits, &Filled) > 0 && abs(Filled.left - Direct.left) <= 2 && abs(Filled.right - Direct.right) <= 2 &&
           abs(Filled.top - Direct.top) <= 2 && abs(Filled.bottom - Direct.bottom) <= 2,
           "%s: path at %ld,%ld-%ld,%ld, text at %ld,%ld-%ld,%ld\n", s_Scripts[i].Name, Filled.left, Filled.top, Filled.right,
           Filled.bottom, Direct.left, Direct.top, Direct.right, Direct.bottom);
    }
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

static void
TestOddTexts(HDC hdc)
{
    static const struct { const char *Name; PCWSTR Text; int Count; } s_Texts[] =
    {
        { "high half", L"a\xD83D" L"b\x5D0", 4 }, { "low half", L"a\xDE00" L"b\x5D0", 4 }, { "halves turned", L"\xDE00\xD83D", 2 },
        { "marks alone", L"\x200F\x200E\x200F", 3 }, { "joiners", L"\x200D\x200D\x928", 3 }, { "nul", L"\0\x5D0\0", 3 },
        { "tab and line", L"\x5D0\t\r\n\x928", 5 }, { "family", L"\xD83D\xDC68\x200D\xD83D\xDC69\x200D\xD83D\xDC67", 8 },
        { "selector", L"\x2764\xFE0F", 2 }, { "embedding", L"\x202B\x5D0\x202C\x202D" L"a\x202C", 6 },
        { "no font has it", L"\x1980\x1981\x1982", 3 }, { "private", L"\xE000\xE001\x5D0", 3 },
        { "isolates", L"\x2067\x5D0\x2069\x2066", 4 }, { "one mark", L"\x301", 1 },
    };
    HFONT Font = MakeFont(L"Segoe UI", 0, DEFAULT_CHARSET);
    HGDIOBJ Old = SelectObject(hdc, Font);
    WCHAR *Long;
    INT Steps[8] = { 20, 20, 20, 20, 20, 20, 20, 20 };
    SIZE Size, Zero;
    POINT Point;
    DWORD Before, After;
    UINT i;
    int k;

    for (i = 0; i < _countof(s_Texts); i++)
    {
        ok(GetTextExtentPoint32W(hdc, s_Texts[i].Text, s_Texts[i].Count, &Size), "%s: no extent\n", s_Texts[i].Name);
        SetTextAlign(hdc, TA_UPDATECP);
        MoveToEx(hdc, 20, 50, NULL);
        ok(TextOutW(hdc, 0, 0, s_Texts[i].Text, s_Texts[i].Count), "%s: TextOutW failed\n", s_Texts[i].Name);
        GetCurrentPositionEx(hdc, &Point);
        SetTextAlign(hdc, TA_LEFT);
        ok(Point.x == 20 + Size.cx, "%s: drawn %ld wide, extent %ld\n", s_Texts[i].Name, Point.x - 20, Size.cx);
        ok(ExtTextOutW(hdc, 20, 50, 0, NULL, s_Texts[i].Text, s_Texts[i].Count, Steps), "%s: ExtTextOutW failed\n", s_Texts[i].Name);
        ok(ExtTextOutW(hdc, 20, 50, ETO_RTLREADING, NULL, s_Texts[i].Text, s_Texts[i].Count, Steps), "%s: ETO_RTLREADING failed\n", s_Texts[i].Name);
    }
    ok(ExtTextOutW(hdc, 20, 50, ETO_RTLREADING, NULL, L"\x5D0", 0, NULL), "no characters: failed\n");
    ok(GetTextExtentPoint32W(hdc, L"\x5D0", 0, &Zero) && Zero.cx == 0, "no characters: width %ld\n", Zero.cx);

    Long = HeapAlloc(GetProcessHeap(), 0, 8192 * sizeof(WCHAR));
    for (k = 0; k < 8192; k++)
        Long[k] = (k & 7) < 4 ? 0x928 + (k & 3) : (k & 7) < 6 ? 0x5D0 + (k & 3) : 'a';
    Before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    ok(ExtTextOutW(hdc, 0, 50, 0, NULL, Long, 8192, NULL), "8192 characters failed\n");
    ok(GetTextExtentPoint32W(hdc, Long, 8192, &Size) && Size.cx > 8192, "8192 characters: width %ld\n", Size.cx);
    for (k = 0; k < 200; k++)
        TextOutW(hdc, 20, 50, s_Scripts[k % _countof(s_Scripts)].First, lstrlenW(s_Scripts[k % _countof(s_Scripts)].First));
    GdiFlush();
    After = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    ok(After <= Before + 2, "%lu objects before, %lu after\n", Before, After);
    HeapFree(GetProcessHeap(), 0, Long);
    SelectObject(hdc, Old);
    DeleteObject(Font);
}

START_TEST(FontFallbackModes)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), SIDE, -SIDE, 1, 32, BI_RGB } };
    HDC hdc = CreateCompatibleDC(NULL);
    HBITMAP Bitmap = hdc ? CreateDIBSection(hdc, &Info, DIB_RGB_COLORS, (void **)&s_Bits, NULL, 0) : NULL;
    HGDIOBJ Old;

    ok(Bitmap != NULL && s_Bits != NULL, "no bitmap\n");
    if (!Bitmap || !s_Bits)
        return;
    Old = SelectObject(hdc, Bitmap);
    SetBkMode(hdc, TRANSPARENT);
    TestRotated(hdc, L"Segoe UI");
    TestRotated(hdc, L"Tahoma");
    TestTurnedSteps(hdc);
    TestTurnedPlaces(hdc);
    TestMapping(hdc);
    TestAdvanced(hdc);
    TestWidths(hdc);
    TestDirect(hdc);
    TestBaseFont(hdc);
    TestSymbols(hdc);
    TestMetafile(hdc);
    TestPath(hdc);
    TestOddTexts(hdc);
    SelectObject(hdc, Old);
    DeleteObject(Bitmap);
    DeleteDC(hdc);
}
