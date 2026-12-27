/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A space next to a control character or a direction mark is a part of the text and keeps its width
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <usp10.h>
#include <strsafe.h>

/* The items as Windows 11 returns them: the first character, t for text or c for control characters, the level */
static const struct
{
    PCWSTR Text;
    PCSTR Items[4];     /* without control and state, with them, with fMergeNeutralItems, and read from the right */
} Cases[] =
{
    { L"a \x202A" L"b\x202C",
      { "0t0 2c0 3t0 4c0", "0t0 2c0 3t2 4c2", "0t0 2c0 3t2 4c2", "0t2 2c2 3t2 4c2" } },
    { L"a  \x202A" L"b\x202C",
      { "0t0 3c0 4t0 5c0", "0t0 3c0 4t2 5c2", "0t0 3c0 4t2 5c2", "0t2 3c2 4t2 5c2" } },
    { L"a \x200E" L"b",
      { "0t0 2c0 3t0", "0t0 2c0 3t0", "0t0 2c0 3t0", "0t2 2c2 3t2" } },
    { L"a\x200E b",
      { "0t0 1c0 2t0 3t0", "0t0 1c0 2t0", "0t0 1c0 2t0", "0t2 1c2 2t2" } },
    { L"a \tb",
      { "0t0 2c0 3t0", "0t0 2c0 3t0", "0t0 2c0 3t0", "0t2 2c1 3t2" } },
    { L"a \nb",
      { "0t0 2c0 3t0", "0t0 2c0 3t0", "0t0 2c0 3t0", "0t2 1t1 2c1 3t2" } },
    { L" \x202A" L"b",
      { "0t0 1c0 2t0", "0t0 1c0 2t2", "0t0 1c0 2t2", "0t1 1c1 2t2" } },
    { L"\x5D0 \x200F\x5D1",
      { "0t1 2c0 3t1", "0t1 2c1 3t1", "0t1 2c1 3t1", "0t1 2c1 3t1" } },
    { L"\x5D0 \x202A" L"a\x202C",
      { "0t1 2c0 3t0 4c0", "0t1 1t0 2c0 3t2 4c2", "0t1 1t0 2c0 3t2 4c2", "0t1 2c1 3t2 4c2" } },
    { L"1 \x202A" L"a\x202C",
      { "0t0 2c0 3t0 4c0", "0t2 1t0 2c0 3t2 4c2", "0t2 1t0 2c0 3t2 4c2", "0t2 1t1 2c1 3t2 4c2" } },
    { L"\x202A" L"a \x202C",
      { "0c0 1t0 3c0", "0c0 1t2 3c2", "0c0 1t2 3c2", "0c1 1t2 3c2" } },
    { L"\x5D0-\x202AY:\x202C. ab, cd",
      { "0t1 1t0 2c0 3t0 4t0 5c0 6t0 8t0 10t0 12t0", "0t1 1t0 2c0 3t2 4t2 5c2 6t0 8t0 10t0 12t0",
        "0t1 1t0 2c0 3t2 5c2 6t0", "0t1 1t1 2c1 3t2 4t2 5c2 6t2 8t2 10t2 12t2" } },
    { L"a  \tb",
      { "0t0 3c0 4t0", "0t0 3c0 4t0", "0t0 3c0 4t0", "0t2 3c1 4t2" } },
    { L"a\t b",
      { "0t0 1c0 2t0 3t0", "0t0 1c0 2t0", "0t0 1c0 2t0", "0t2 1c1 2t1 3t2" } },
    { L"a \t b",
      { "0t0 2c0 3t0 4t0", "0t0 2c0 3t0", "0t0 2c0 3t0", "0t2 2c1 3t2" } },
    { L"a\t\t b",
      { "0t0 1c0 2c0 3t0 4t0", "0t0 1c0 2c0 3t0", "0t0 1c0 2c0 3t0", "0t2 1c1 2c1 3t1 4t2" } },
    { L"a\t \tb",
      { "0t0 1c0 2t0 3c0 4t0", "0t0 1c0 2t0 3c0 4t0", "0t0 1c0 2t0 3c0 4t0", "0t2 1c1 2t1 3c1 4t2" } },
    { L"a\t  b",
      { "0t0 1c0 2t0 4t0", "0t0 1c0 2t0", "0t0 1c0 2t0", "0t2 1c1 2t1 4t2" } },
    { L"a \t\nb",
      { "0t0 2c0 3c0 4t0", "0t0 2c0 3c0 4t0", "0t0 2c0 3c0 4t0", "0t2 1t1 2c1 3c1 4t2" } },
    { L"a \n\tb",
      { "0t0 2c0 3c0 4t0", "0t0 2c0 3c0 4t0", "0t0 2c0 3c0 4t0", "0t2 1t1 2c1 3c1 4t2" } },
    { L"a\n b",
      { "0t0 1c0 2t0 3t0", "0t0 1c0 2t0", "0t0 1c0 2t0", "0t2 1c1 2t1 3t2" } },
    { L"a\n \tb",
      { "0t0 1c0 2t0 3c0 4t0", "0t0 1c0 2t0 3c0 4t0", "0t0 1c0 2t0 3c0 4t0", "0t2 1c1 2t1 3c1 4t2" } },
    { L"\t b",
      { "0c0 1t0 2t0", "0c0 1t0", "0c0 1t0", "0c1 1t1 2t2" } },
    { L"\n b",
      { "0c0 1t0 2t0", "0c0 1t0", "0c0 1t0", "0c1 1t1 2t2" } },
    { L"a\t",
      { "0t0 1c0", "0t0 1c0", "0t0 1c0", "0t2 1c1" } },
    { L"a\t ",
      { "0t0 1c0 2t0", "0t0 1c0 2t0", "0t0 1c0 2t0", "0t2 1c1 2t1" } },
    { L"\x5D0 \t\x5D1",
      { "0t1 2c0 3t1", "0t1 2c0 3t1", "0t1 2c0 3t1", "0t1 2c1 3t1" } },
    { L"\x5D0\t \x5D1",
      { "0t1 1c0 2t0 3t1", "0t1 1c0 2t0 3t1", "0t1 1c0 2t0 3t1", "0t1 1c1 2t1" } },
    { L"\x5D0 \t \x5D1",
      { "0t1 2c0 3t0 4t1", "0t1 2c0 3t1", "0t1 2c0 3t1", "0t1 2c1 3t1" } },
    { L"\x5D0\t\t \x5D1",
      { "0t1 1c0 2c0 3t0 4t1", "0t1 1c0 2c0 3t0 4t1", "0t1 1c0 2c0 3t0 4t1", "0t1 1c1 2c1 3t1" } },
    { L"\x5D0 \n\x5D1",
      { "0t1 2c0 3t1", "0t1 1t0 2c0 3t1", "0t1 1t0 2c0 3t1", "0t1 2c1 3t1" } },
    { L"\x5D0\n \x5D1",
      { "0t1 1c0 2t0 3t1", "0t1 1c0 2t0 3t1", "0t1 1c0 2t0 3t1", "0t1 1c1 2t1" } },
    { L"\x5D0\t-\x5D1",
      { "0t1 1c0 2t0 3t1", "0t1 1c0 2t0 3t1", "0t1 1c0 2t0 3t1", "0t1 1c1 2t1 3t1" } },
    { L"\x5D0 \t1",
      { "0t1 2c0 3t0", "0t1 2c0 3t2", "0t1 2c0 3t2", "0t1 2c1 3t2" } },
    { L"\x5D0\t 1",
      { "0t1 1c0 2t0 3t0", "0t1 1c0 2t0 3t2", "0t1 1c0 2t0 3t2", "0t1 1c1 2t1 3t2" } },
    { L"\x5D0 \t",
      { "0t1 2c0", "0t1 1t0 2c0", "0t1 1t0 2c0", "0t1 2c1" } },
    { L"\x5D0\t ",
      { "0t1 1c0 2t0", "0t1 1c0 2t0", "0t1 1c0 2t0", "0t1 1c1 2t1" } },
    { L"\x5D0 \ta",
      { "0t1 2c0 3t0", "0t1 1t0 2c0 3t0", "0t1 1t0 2c0 3t0", "0t1 2c1 3t2" } },
    { L"a \t\x5D0",
      { "0t0 2c0 3t1", "0t0 2c0 3t1", "0t0 2c0 3t1", "0t2 1t1 2c1 3t1" } },
    { L"\x5D0\t a",
      { "0t1 1c0 2t0 3t0", "0t1 1c0 2t0", "0t1 1c0 2t0", "0t1 1c1 2t1 3t2" } },
    { L"a\t \x5D0",
      { "0t0 1c0 2t0 3t1", "0t0 1c0 2t0 3t1", "0t0 1c0 2t0 3t1", "0t2 1c1 2t1" } },
    { L"(\x5D0\t \x5D1)",
      { "0t0 1t1 2c0 3t0 4t1 5t0", "0t0 1t1 2c0 3t0 4t1 5t0", "0t0 1t1 2c0 3t0 4t1 5t0", "0t1 1t1 2c1 3t1 5t1" } },
    { L"\x5D0 \r\n \x5D1",
      { "0t1 2c0 3c0 4t0 5t1", "0t1 1t0 2c0 3c0 4t0 5t1", "0t1 1t0 2c0 3c0 4t0 5t1", "0t1 2c1 3c1 4t1" } },
    { L"a \x202C ",
      { "0t0 2c0 3t0", "0t0 2c0 3t0", "0t0 2c0 3t0", "0t2 1t1 2c1 3t1" } },
    { L"!-\t",
      { "0t0 2c0", "0t0 2c0", "0t0 2c0", "0t1 2c1" } },
    { L"\t!-",
      { "0c0 1t0", "0c0 1t0", "0c0 1t0", "0c1 1t1" } },
    { L"a-!\t",
      { "0t0 1t0 3c0", "0t0 1t0 3c0", "0t0 3c0", "0t2 1t1 3c1" } },
    { L"!-\x5D0",
      { "0t0 2t1", "0t0 2t1", "0t0 2t1", "0t1 2t1" } },
    { L"\x5D0!-",
      { "0t1 1t0", "0t1 1t0", "0t1 1t0", "0t1 1t1" } },
    { L" -\x5D0",
      { "0t0 2t1", "0t0 2t1", "0t0 2t1", "0t1 2t1" } },
    { L",-\x5D0",
      { "0t0 1t0 2t1", "0t0 1t0 2t1", "0t0 2t1", "0t1 1t1 2t1" } },
    { L"!-\x5D0\t",
      { "0t0 2t1 3c0", "0t0 2t1 3c0", "0t0 2t1 3c0", "0t1 2t1 3c1" } },
    { L"1\t",
      { "0t0 1c0", "0t2 1c0", "0t2 1c0", "0t2 1c1" } },
    { L"\t1",
      { "0c0 1t0", "0c0 1t2", "0c0 1t2", "0c1 1t2" } },
    { L"1\n",
      { "0t0 1c0", "0t2 1c0", "0t2 1c0", "0t2 1c1" } },
    { L"\r1",
      { "0c0 1t0", "0c0 1t2", "0c0 1t2", "0c1 1t2" } },
    { L"1\v",
      { "0t0 1c0", "0t2 1c0", "0t2 1c0", "0t2 1c1" } },
    { L"\v1",
      { "0c0 1t0", "0c0 1t2", "0c0 1t2", "0c1 1t2" } },
    { L"a1\t",
      { "0t0 1t0 2c0", "0t0 1t2 2c0", "0t0 1t2 2c0", "0t2 1t2 2c1" } },
    { L"a\t1",
      { "0t0 1c0 2t0", "0t0 1c0 2t2", "0t0 1c0 2t2", "0t2 1c1 2t2" } },
    { L"1\t1",
      { "0t0 1c0 2t0", "0t2 1c0 2t2", "0t2 1c0 2t2", "0t2 1c1 2t2" } },
    { L"a 1\t",
      { "0t0 2t0 3c0", "0t0 2t2 3c0", "0t0 2t2 3c0", "0t2 2t2 3c1" } },
    { L"a1\ta",
      { "0t0 1t0 2c0 3t0", "0t0 1t2 2c0 3t0", "0t0 1t2 2c0 3t0", "0t2 1t2 2c1 3t2" } },
    { L"1-\t1",
      { "0t0 1t0 2c0 3t0", "0t2 2c0 3t2", "0t2 2c0 3t2", "0t2 2c1 3t2" } },
    { L"1\t-1",
      { "0t0 1c0 2t0 3t0", "0t2 1c0 2t2", "0t2 1c0 2t2", "0t2 1c1 2t2" } },
    { L"1--\t1",
      { "0t0 1t0 3c0 4t0", "0t2 3c0 4t2", "0t2 3c0 4t2", "0t2 3c1 4t2" } },
    { L"1\t--1",
      { "0t0 1c0 2t0 4t0", "0t2 1c0 2t2", "0t2 1c0 2t2", "0t2 1c1 2t2" } },
    { L"1\t -1",
      { "0t0 1c0 2t0 3t0 4t0", "0t2 1c0 2t0 4t2", "0t2 1c0 2t0 4t2", "0t2 1c1 2t1 4t2" } },
    { L"1-\ta",
      { "0t0 1t0 2c0 3t0", "0t2 1t0 2c0 3t0", "0t2 1t0 2c0 3t0", "0t2 1t1 2c1 3t2" } },
    { L"1\t\t1",
      { "0t0 1c0 2c0 3t0", "0t2 1c0 2c0 3t2", "0t2 1c0 2c0 3t2", "0t2 1c1 2c1 3t2" } },
    { L"\t1 1",
      { "0c0 1t0", "0c0 1t2 2t0 3t2", "0c0 1t2 2t0 3t2", "0c1 1t2 2t1 3t2" } },
    { L"!1\t",
      { "0t0 1t0 2c0", "0t0 1t2 2c0", "0t0 1t2 2c0", "0t1 1t2 2c1" } },
    { L"\x5D0\t1",
      { "0t1 1c0 2t0", "0t1 1c0 2t2", "0t1 1c0 2t2", "0t1 1c1 2t2" } },
    { L"1\t\x5D0",
      { "0t0 1c0 2t1", "0t2 1c0 2t1", "0t2 1c0 2t1", "0t2 1c1 2t1" } },
    { L"\v\v",
      { "0c0", "0c0", "0c0", "0c1" } },
    { L"a\v\v",
      { "0t0 1c0", "0t0 1c0", "0t0 1c0", "0t2 1c1" } },
    { L"\v\va",
      { "0c0 2t0", "0c0 2t0", "0c0 2t0", "0c1 2t2" } },
    { L"\v\t\v",
      { "0c0 1c0 2c0", "0c0 1c0 2c0", "0c0 1c0 2c0", "0c1 1c1 2c1" } },
    { L"\v\n\v",
      { "0c0 1c0 2c0", "0c0 1c0 2c0", "0c0 1c0 2c0", "0c1 1c1 2c1" } },
    { L"a\x1\x1",
      { "0t0 1c0", "0t0 1c0", "0t0 1c0", "0t2 1c1" } },
    { L"\x1\v",
      { "0c0 1c0", "0c0 1c0", "0c0 1c0", "0c1 1c1" } },
    { L"\x1F\x1F",
      { "0c0", "0c0", "0c0", "0c1" } },
    { L"\x200E\x200E",
      { "0c0", "0c0", "0c0", "0c2" } },
    { L"\x200E\x202A",
      { "0c0 1c0", "0c0 1c0", "0c0 1c0", "0c2 1c2" } },
    { L"a-\ta",
      { "0t0 1t0 2c0 3t0", "0t0 1t0 2c0 3t0", "0t0 2c0 3t0", "0t2 1t2 2c1 3t2" } },
    { L"a\t-a",
      { "0t0 1c0 2t0 3t0", "0t0 1c0 2t0 3t0", "0t0 1c0 2t0", "0t2 1c1 2t1 3t2" } },
    { L"!-a\t",
      { "0t0 2t0 3c0", "0t0 2t0 3c0", "0t0 3c0", "0t1 2t2 3c1" } },
    { L"a!-\t",
      { "0t0 1t0 3c0", "0t0 1t0 3c0", "0t0 3c0", "0t2 1t1 3c1" } },
    { L"\t-!a",
      { "0c0 1t0 3t0", "0c0 1t0 3t0", "0c0 1t0", "0c1 1t1 3t2" } },
    { L"\x5D0-\ta",
      { "0t1 1t0 2c0 3t0", "0t1 1t0 2c0 3t0", "0t1 1t0 2c0 3t0", "0t1 1t1 2c1 3t2" } },
    { L"!\t!",
      { "0t0 1c0 2t0", "0t0 1c0 2t0", "0t0 1c0 2t0", "0t1 1c1 2t1" } },
    { L"a\t!1",
      { "0t0 1c0 2t0 3t0", "0t0 1c0 2t0 3t2", "0t0 1c0 2t0 3t2", "0t2 1c1 2t1 3t2" } },
    { L"1a",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t2 1t2" } },
    { L"a1",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t2 1t2" } },
    { L"!1",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t1 1t2" } },
    { L"1!",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t2 1t1" } },
    { L"-1",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t1 1t2" } },
    { L"!,",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t1 1t1" } },
    { L",-",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t1 1t1" } },
    { L"a,1",
      { "0t0 1t0 2t0", "0t0 1t0 2t0", "0t0", "0t2 1t2 2t2" } },
    { L"1,a",
      { "0t0 1t0 2t0", "0t0 1t0 2t0", "0t0", "0t2 1t1 2t2" } },
    { L"!-a",
      { "0t0 2t0", "0t0 2t0", "0t0", "0t1 2t2" } },
    { L"a!\x434",
      { "0t0 1t0 2t0", "0t0 1t0 2t0", "0t0 2t0", "0t2 1t2 2t2" } },
    { L"1\x4E2D",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t2 1t2" } },
    { L"\x4E2D!",
      { "0t0 1t0", "0t0 1t0", "0t0", "0t2 1t1" } },
    { L"a\x4E2D",
      { "0t0 1t0", "0t0 1t0", "0t0 1t0", "0t2 1t2" } },
    { L"\x20AC\x4E2D",
      { "0t0 1t0", "0t0 1t0", "0t0 1t0", "0t1 1t2" } },
    { L"1 a",
      { "0t0 2t0", "0t0 2t0", "0t0", "0t2 1t1 2t2" } },
};

START_TEST(ItemizeSpaces)
{
    const SCRIPT_PROPERTIES **Properties = NULL;
    HDC Dc = CreateCompatibleDC(NULL);
    HGDIOBJ Old = SelectObject(Dc, GetStockObject(DEFAULT_GUI_FONT));
    INT Scripts, Count, Glyphs, i, Mode, j, g;

    ok(Dc != NULL, "no device context\n");
    ok_hex(ScriptGetProperties(&Properties, &Scripts), S_OK);
    for (i = 0; Dc != NULL && Properties != NULL && i < ARRAYSIZE(Cases); i++)
    {
        INT Length = lstrlenW(Cases[i].Text);

        for (Mode = 0; Mode < 4; Mode++)
        {
            SCRIPT_CONTROL Control = { 0 };
            SCRIPT_STATE State = { 0 };
            SCRIPT_ITEM Items[16];
            CHAR Got[128] = "";

            winetest_push_context("%s, mode %d", wine_dbgstr_w(Cases[i].Text), Mode);
            Control.fMergeNeutralItems = Mode == 2;
            State.uBidiLevel = Mode == 3;
            Count = 0;
            ok_hex(ScriptItemize(Cases[i].Text, Length, ARRAYSIZE(Items) - 1, Mode ? &Control : NULL, Mode ? &State : NULL,
                                 Items, &Count), S_OK);
            for (j = 0; j < Count; j++)
            {
                INT Start = Items[j].iCharPos, Chars = Items[j + 1].iCharPos - Start;
                BOOL IsControl = Properties[Items[j].a.eScript]->fControl;
                WCHAR First = Cases[i].Text[Start];
                BOOL IsZeroWidth = IsControl && (First == '\t' || First == '\n' || First == '\r' || First >= 0x1C);
                SCRIPT_CACHE Cache = NULL;
                SCRIPT_ANALYSIS Analysis = Items[j].a;
                SCRIPT_VISATTR Attributes[32];
                WORD Glyph[32], Clusters[32];
                HRESULT Result;

                StringCchPrintfA(Got + strlen(Got), sizeof(Got) - strlen(Got), "%s%d%c%d", j ? " " : "", Start,
                                 IsControl ? 'c' : 't', Items[j].a.s.uBidiLevel);
                Glyphs = 0;
                Result = ScriptShape(Dc, &Cache, Cases[i].Text + Start, Chars, ARRAYSIZE(Glyph), &Analysis, Glyph, Clusters,
                                     Attributes, &Glyphs);
                ok(Result == S_OK, "item %d: 0x%lx\n", j, Result);
                for (g = 0; Result == S_OK && g < Glyphs; g++)
                    ok(Attributes[g].fZeroWidth == IsZeroWidth, "item %d, glyph %d: zero width %d\n", j, g,
                       Attributes[g].fZeroWidth);
                ScriptFreeCache(&Cache);
            }
            ok_str(Got, Cases[i].Items[Mode]);
            winetest_pop_context();
        }
    }
    SelectObject(Dc, Old);
    DeleteDC(Dc);
}
