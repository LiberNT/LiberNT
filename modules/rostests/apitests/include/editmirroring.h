/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Edit controls in right to left windows, for the controls of user32 and of comctl32
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define EM_WIDTH 300
#define EM_HEIGHT 40
#define EM_READING (WS_EX_RIGHT | WS_EX_RTLREADING | WS_EX_LEFTSCROLLBAR)

typedef struct _EM_PICTURE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    DWORD *Bits;
} EM_PICTURE;

static HWND EmWindow(DWORD ExStyle)
{
    HWND Window = CreateWindowExW(ExStyle | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"Static", NULL, WS_POPUP | WS_VISIBLE,
                                  20, 20, EM_WIDTH + 40, EM_HEIGHT + 40, NULL, NULL, NULL, NULL);

    ok(Window != NULL, "no window, error %lu\n", GetLastError());
    return Window;
}

static HWND EmEdit(HWND Parent, DWORD ExStyle, DWORD Style, HFONT Font)
{
    HWND Edit = CreateWindowExW(ExStyle, L"Edit", NULL, WS_CHILD | WS_VISIBLE | Style, 10, 10, EM_WIDTH, EM_HEIGHT, Parent, NULL, NULL, NULL);

    ok(Edit != NULL, "no edit control, error %lu\n", GetLastError());
    SendMessageW(Edit, WM_SETFONT, (WPARAM)Font, FALSE);
    return Edit;
}

static BOOL EmPicture(EM_PICTURE *Picture)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), EM_WIDTH, -EM_HEIGHT, 1, 32, BI_RGB } };

    Picture->Dc = CreateCompatibleDC(NULL);
    Picture->Bitmap = CreateDIBSection(Picture->Dc, &Info, DIB_RGB_COLORS, (void **)&Picture->Bits, NULL, 0);
    Picture->Old = SelectObject(Picture->Dc, Picture->Bitmap);
    return Picture->Bits != NULL;
}

static void EmFree(EM_PICTURE *Picture)
{
    SelectObject(Picture->Dc, Picture->Old);
    DeleteObject(Picture->Bitmap);
    DeleteDC(Picture->Dc);
}

static void EmPaint(HWND Edit, EM_PICTURE *Picture)
{
    PatBlt(Picture->Dc, 0, 0, EM_WIDTH, EM_HEIGHT, WHITENESS);
    SendMessageW(Edit, WM_PRINTCLIENT, (WPARAM)Picture->Dc, PRF_CLIENT | PRF_ERASEBKGND);
    GdiFlush();
}

static int EmInk(EM_PICTURE *Picture, int Left, int Right)
{
    int Count = 0, x, y;

    for (y = 0; y < EM_HEIGHT; y++)
        for (x = Left; x < Right; x++)
            Count += (Picture->Bits[y * EM_WIDTH + x] & 0xFFFFFF) != 0xFFFFFF;
    return Count;
}

/* The control that is made in a mirrored window behaves as the other one in a plain window */
static void EmCompare(const char *Name, HWND Mirrored, HWND Plain, PCWSTR Text)
{
    EM_PICTURE First, Second;
    int Length = lstrlenW(Text), x;

    SetWindowTextW(Mirrored, Text);
    SetWindowTextW(Plain, Text);
    for (x = 0; x < Length; x++)
    {
        LRESULT Expected = SendMessageW(Plain, EM_POSFROMCHAR, x, 0), Got = SendMessageW(Mirrored, EM_POSFROMCHAR, x, 0);

        ok(Got == Expected, "%s %ls: character %d is at %d, not at %d\n", Name, Text, x, (short)LOWORD(Got), (short)LOWORD(Expected));
    }
    for (x = 1; x < EM_WIDTH; x += 13)
    {
        LRESULT Expected = SendMessageW(Plain, EM_CHARFROMPOS, 0, MAKELPARAM(x, 8)), Got = SendMessageW(Mirrored, EM_CHARFROMPOS, 0, MAKELPARAM(x, 8));

        ok(Got == Expected, "%s %ls: %d hits character %d, not %d\n", Name, Text, x, (short)LOWORD(Got), (short)LOWORD(Expected));
    }
    if (EmPicture(&First))
    {
        if (EmPicture(&Second))
        {
            EmPaint(Mirrored, &First);
            EmPaint(Plain, &Second);
            ok(EmInk(&Second, 0, EM_WIDTH) != 0, "%s %ls: nothing is drawn\n", Name, Text);
            ok(!memcmp(First.Bits, Second.Bits, EM_WIDTH * EM_HEIGHT * sizeof(DWORD)), "%s %ls: the text is drawn differently\n", Name, Text);
        }
        EmFree(&Second);
    }
    EmFree(&First);
}

static void EmStyles(HWND Mirrored, HWND Plain, HFONT Font)
{
    static const struct
    {
        const char *Name;
        DWORD ExStyle, Style, NewExStyle, NewStyle;
    } Cases[] =
    {
        { "left", 0, ES_LEFT, EM_READING, ES_RIGHT },
        { "multiline", 0, ES_MULTILINE, EM_READING, ES_MULTILINE | ES_RIGHT },
        { "right", 0, ES_RIGHT, EM_READING, ES_LEFT },
        { "center", 0, ES_CENTER, EM_READING, ES_CENTER },
        { "right to left reading", WS_EX_RTLREADING, ES_LEFT, WS_EX_RIGHT | WS_EX_LEFTSCROLLBAR, ES_RIGHT },
        { "left scroll bar", WS_EX_LEFTSCROLLBAR, ES_LEFT, WS_EX_RIGHT | WS_EX_RTLREADING, ES_RIGHT },
        { "all", EM_READING, ES_LEFT, 0, ES_RIGHT },
    };
    static const PCWSTR Texts[] =
    {
        L"WWWW\\iiii", L"WWWW iiii", L"W\\ii; W\\ll", L"WWW...",
        L"\x05D0\x05D0\x05D0, \x05D9\x05D9\x05D9", L"\x05D0\x05D0\x05D0 WWW", L"WWW \x05D0\x05D0\x05D0",
    };
    unsigned i, j;

    for (i = 0; i < _countof(Cases); i++)
    {
        HWND First = EmEdit(Mirrored, Cases[i].ExStyle, Cases[i].Style, Font), Second = EmEdit(Plain, Cases[i].NewExStyle, Cases[i].NewStyle, Font);
        DWORD ExStyle = GetWindowLongW(First, GWL_EXSTYLE), Style = GetWindowLongW(First, GWL_STYLE);
        HDC Dc = GetDC(First);

        ok(ExStyle == Cases[i].NewExStyle, "%s: extended style %lx, not %lx\n", Cases[i].Name, ExStyle, Cases[i].NewExStyle);
        ok(Style == (WS_CHILD | WS_VISIBLE | Cases[i].NewStyle), "%s: style %lx, not %lx\n", Cases[i].Name, Style, WS_CHILD | WS_VISIBLE | Cases[i].NewStyle);
        ok(GetLayout(Dc) == 0, "%s: layout %lx\n", Cases[i].Name, GetLayout(Dc));
        ReleaseDC(First, Dc);
        for (j = 0; j < _countof(Texts); j++)
            EmCompare(Cases[i].Name, First, Second, Texts[j]);
        DestroyWindow(First);
        DestroyWindow(Second);
    }
}

static int EmAt(HWND Edit, int Character)
{
    return (short)LOWORD(SendMessageW(Edit, EM_POSFROMCHAR, Character, 0));
}

/* A character stands at the end of the one before it, in the order that the base direction gives */
static void EmPositions(HWND Edit, HFONT Font, BOOL Rtl, PCWSTR Text)
{
    SCRIPT_STRING_ANALYSIS Analysis = NULL;
    HDC Dc = GetDC(Edit);
    HGDIOBJ Old = SelectObject(Dc, Font);
    int Length = lstrlenW(Text), First = 0, Edge, i;
    HRESULT Result;

    SetWindowTextW(Edit, Text);
    Result = ScriptStringAnalyse(Dc, Text, Length, Length * 3 / 2 + 16, -1, SSA_GLYPHS | SSA_FALLBACK | SSA_LINK | (Rtl ? SSA_RTL : 0), 0,
                                 NULL, NULL, NULL, NULL, NULL, &Analysis);
    ok(Result == S_OK, "no analysis, %lx\n", Result);
    if (Result == S_OK)
    {
        ScriptStringCPtoX(Analysis, 0, FALSE, &First);
        for (i = 1; i < Length; i++)
        {
            ScriptStringCPtoX(Analysis, i - 1, TRUE, &Edge);
            ok(EmAt(Edit, i) - EmAt(Edit, 0) == Edge - First, "%d %ls: character %d is %d after the first one, not %d\n",
               Rtl, Text, i, EmAt(Edit, i) - EmAt(Edit, 0), Edge - First);
        }
        ScriptStringFree(&Analysis);
    }
    SelectObject(Dc, Old);
    ReleaseDC(Edit, Dc);
}

static void EmReading(HWND Plain, HFONT Font)
{
    int Multiline, Right;

    for (Multiline = 0; Multiline < 2; Multiline++)
    {
        for (Right = 0; Right < 2; Right++)
        {
            DWORD Style = Multiline ? ES_MULTILINE : 0;
            HWND Ltr = EmEdit(Plain, Right ? WS_EX_RIGHT : 0, Style, Font), Rtl = EmEdit(Plain, WS_EX_RTLREADING | (Right ? WS_EX_RIGHT : 0), Style, Font);

            SetWindowTextW(Ltr, L"\x05D0\x05D0 WW");
            SetWindowTextW(Rtl, L"\x05D0\x05D0 WW");
            ok(EmAt(Ltr, 0) < EmAt(Ltr, 3), "%d %d: Hebrew at %d, Latin at %d\n", Multiline, Right, EmAt(Ltr, 0), EmAt(Ltr, 3));
            ok(EmAt(Rtl, 0) > EmAt(Rtl, 3), "%d %d: Hebrew at %d, Latin at %d\n", Multiline, Right, EmAt(Rtl, 0), EmAt(Rtl, 3));
            ok(EmAt(Ltr, 3) < EmAt(Ltr, 4), "%d %d: Latin at %d and %d\n", Multiline, Right, EmAt(Ltr, 3), EmAt(Ltr, 4));
            ok(EmAt(Rtl, 3) > EmAt(Rtl, 4), "%d %d: Latin at %d and %d\n", Multiline, Right, EmAt(Rtl, 3), EmAt(Rtl, 4));
            ok((EmAt(Ltr, 4) > EM_WIDTH / 2) == Right, "%d %d: Latin at %d\n", Multiline, Right, EmAt(Ltr, 4));
            ok((EmAt(Rtl, 4) > EM_WIDTH / 2) == Right, "%d %d: Latin at %d\n", Multiline, Right, EmAt(Rtl, 4));
            EmPositions(Ltr, Font, FALSE, L"WWW...");
            EmPositions(Rtl, Font, TRUE, L"WWW...");
            EmPositions(Ltr, Font, FALSE, L"WWW \x05D0\x05D9\x05D0 iii, \x05D9");
            EmPositions(Rtl, Font, TRUE, L"WWW \x05D0\x05D9\x05D0 iii, \x05D9");
            DestroyWindow(Ltr);
            DestroyWindow(Rtl);
        }
    }
}

static void EmKey(HWND Edit, WPARAM Key, int Times, BOOL Control)
{
    BYTE Old[256], New[256];

    GetKeyboardState(Old);
    CopyMemory(New, Old, sizeof(New));
    New[VK_SHIFT] = New[VK_MENU] = 0;
    New[VK_CONTROL] = Control ? 0x80 : 0;
    SetKeyboardState(New);
    while (Times-- > 0)
        SendMessageW(Edit, WM_KEYDOWN, Key, 0);
    SetKeyboardState(Old);
}

static int EmCaret(HWND Edit)
{
    DWORD Start = 0, End = 0;

    SendMessageW(Edit, EM_GETSEL, (WPARAM)&Start, (LPARAM)&End);
    ok(Start == End, "%lu to %lu are selected\n", Start, End);
    return End;
}

/* The ends of the characters at both sides of a text that does not fit */
static void EmSides(HWND Edit, int Length, int *Left, int *Right)
{
    int i;

    *Left = *Right = EmAt(Edit, 0);
    for (i = 1; i < Length; i++)
    {
        *Left = min(*Left, EmAt(Edit, i));
        *Right = max(*Right, EmAt(Edit, i));
    }
}

static void EmLong(HWND Plain, HFONT Font, BOOL Rtl, PCWSTR Text, BOOL Hebrew)
{
    HWND Edit = EmEdit(Plain, Rtl ? WS_EX_RTLREADING : 0, ES_AUTOHSCROLL, Font);
    int Length = lstrlenW(Text), Step = 20, Left, Right, Place, x, i;

    SetWindowTextW(Edit, Text);
    EmSides(Edit, Length, &Left, &Right);
    ok(Right - Left > EM_WIDTH, "%d %d: only %d wide\n", Rtl, Hebrew, Right - Left);
    if (Rtl)
        ok(Right > EM_WIDTH - Step && Right <= EM_WIDTH, "%d %d, set: right side at %d\n", Rtl, Hebrew, Right);
    else
        ok(Left >= 0 && Left < Step, "%d %d, set: left side at %d\n", Rtl, Hebrew, Left);

    SendMessageW(Edit, EM_SETSEL, Length, Length);
    SendMessageW(Edit, EM_SCROLLCARET, 0, 0);
    EmSides(Edit, Length, &Left, &Right);
    if (Hebrew)
        ok(Left >= 0 && Left < Step, "%d %d, end: left side at %d\n", Rtl, Hebrew, Left);
    else
        ok(Right > EM_WIDTH - Step && Right <= EM_WIDTH, "%d %d, end: right side at %d\n", Rtl, Hebrew, Right);

    for (i = 0; i <= Length; i += 6)
    {
        SendMessageW(Edit, EM_SETSEL, i, i);
        SendMessageW(Edit, EM_SCROLLCARET, 0, 0);
        Place = EmAt(Edit, min(i, Length - 1));
        ok(Place >= 0 && Place <= EM_WIDTH, "%d %d: character %d at %d\n", Rtl, Hebrew, i, Place);
        for (x = 10; x < EM_WIDTH; x += 21)
        {
            int Hit = (short)LOWORD(SendMessageW(Edit, EM_CHARFROMPOS, 0, MAKELPARAM(x, 5)));

            Place = EmAt(Edit, min(Hit, Length - 1));
            ok(Hit >= 0 && Hit <= Length && abs(Place - x) < Step, "%d %d, scrolled to %d: character %d for %d is at %d\n", Rtl, Hebrew, i, Hit, x, Place);
        }
    }

    SendMessageW(Edit, EM_SETSEL, 0, 0);
    SendMessageW(Edit, EM_SCROLLCARET, 0, 0);
    EmSides(Edit, Length, &Left, &Right);
    if (Hebrew)
        ok(Right > EM_WIDTH - Step && Right <= EM_WIDTH, "%d %d, start: right side at %d\n", Rtl, Hebrew, Right);
    else
        ok(Left >= 0 && Left < Step, "%d %d, start: left side at %d\n", Rtl, Hebrew, Left);

    EmKey(Edit, Rtl ? VK_LEFT : VK_RIGHT, 5, FALSE);
    ok(EmCaret(Edit) == 5, "%d %d: 5 keys forward lead to %d\n", Rtl, Hebrew, EmCaret(Edit));
    EmKey(Edit, Rtl ? VK_RIGHT : VK_LEFT, 2, FALSE);
    ok(EmCaret(Edit) == 3, "%d %d: 2 keys back lead to %d\n", Rtl, Hebrew, EmCaret(Edit));
    EmKey(Edit, Rtl ? VK_LEFT : VK_RIGHT, 1, TRUE);
    ok(EmCaret(Edit) == 6, "%d %d: a word forward leads to %d\n", Rtl, Hebrew, EmCaret(Edit));
    EmKey(Edit, Rtl ? VK_RIGHT : VK_LEFT, 1, TRUE);
    ok(EmCaret(Edit) == 0, "%d %d: a word back leads to %d\n", Rtl, Hebrew, EmCaret(Edit));
    DestroyWindow(Edit);
}

static void EmCenter(HWND Parent, DWORD ExStyle, HFONT Font)
{
    HWND Edit = EmEdit(Parent, ExStyle, ES_CENTER, Font);

    SetWindowTextW(Edit, L"WWWWWWWW");
    ok(EmAt(Edit, 0) > EM_WIDTH / 6 && EmAt(Edit, 7) < EM_WIDTH * 5 / 6, "%lx: centered text from %d to %d\n", ExStyle, EmAt(Edit, 0), EmAt(Edit, 7));
    DestroyWindow(Edit);
}

static void EmTest(void)
{
    HFONT Font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, L"Tahoma");
    HWND Mirrored = EmWindow(WS_EX_LAYOUTRTL), Plain = EmWindow(0);
    BOOL Rtl;

    EmStyles(Mirrored, Plain, Font);
    EmReading(Plain, Font);
    for (Rtl = 0; Rtl < 2; Rtl++)
    {
        EmLong(Plain, Font, Rtl, L"WWWWW WWWWW WWWWW WWWWW WWWWW WWWWW WWWWW", FALSE);
        EmLong(Plain, Font, Rtl, L"\x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4 \x05D0\x05D1\x05D2\x05D3\x05D4", TRUE);
    }
    EmCenter(Mirrored, 0, Font);
    EmCenter(Plain, 0, Font);
    EmCenter(Plain, WS_EX_RIGHT, Font);
    DestroyWindow(Mirrored);
    DestroyWindow(Plain);
    DeleteObject(Font);
}
