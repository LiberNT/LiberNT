/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How ScriptItemize splits a text with a forced direction or merged neutral items
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <usp10.h>
#include <strsafe.h>

/* The items as Windows 11 returns them: the first character, t for text or c for control characters, the level,
   x when the layout goes against the level, o when the direction is forced */
static const struct
{
    PCWSTR Text;
    PCSTR Items[4];     /* from the left, from the right, and both again with fMergeNeutralItems */
} Cases[] =
{
    { L"\n", { "0c0", "0c1", "0c0", "0c1" } },
    { L"\n\t", { "0c0 1c0", "0c1 1c1", "0c0 1c0", "0c1 1c1" } },
    { L"\t\n", { "0c0o 1c0", "0c1o 1c1", "0c0o 1c0", "0c1o 1c1" } },
    { L"a\t", { "0t0o 1c0o", "0t1o 1c1o", "0t0o 1c0o", "0t1o 1c1o" } },
    { L"a\n1", { "0t0o 1c0 2t2", "0t1o 1c1 2t2x", "0t0o 1c0 2t2", "0t1o 1c1 2t2x" } },
    { L"a\n\x05d0", { "0t0o 1c0 2t1", "0t1o 1c1 2t1", "0t0o 1c0 2t1", "0t1o 1c1 2t1" } },
    { L"\x05d0\na", { "0t0o 1c0 2t0", "0t1o 1c1 2t2", "0t0o 1c0 2t0", "0t1o 1c1 2t2" } },
    { L"\t1", { "0c0o 1t0o", "0c1o 1t1o", "0c0o 1t0o", "0c1o 1t1o" } },
    { L"\t1\t", { "0c0o 1t0o 2c0o", "0c1o 1t1o 2c1o", "0c0o 1t0o 2c0o", "0c1o 1t1o 2c1o" } },
    { L"\v1", { "0c0o 1t0o", "0c1o 1t1o", "0c0o 1t0o", "0c1o 1t1o" } },
    { L"1\x05d0", { "0t0o 1t0o", "0t1o 1t1o", "0t0o", "0t1o" } },
    { L"\x05d0" L"1", { "0t0o 1t0xo", "0t1o 1t1o", "0t0o 1t0xo", "0t1o" } },
    { L"1a", { "0t0 1t0", "0t1o 1t1o", "0t0", "0t1o" } },
    { L"\x05d0" L"a1", { "0t0o 1t0o 2t0o", "0t1o 1t1o 2t1o", "0t0o 1t0o", "0t1o 1t1o" } },
    { L"\x05d0" L"1-", { "0t0o 1t0xo 2t0o", "0t1o 1t1o 2t1o", "0t0o 1t0xo 2t0o", "0t1o" } },
    { L"\x05d0" L"1a", { "0t0o 1t0xo 2t0o", "0t1o 1t1o 2t1o", "0t0o 1t0xo 2t0o", "0t1o 2t1o" } },
    { L"a -\x05d0", { "0t0o 2t0o 3t0o", "0t1o 2t1o 3t1o", "0t0o 2t0o", "0t1o 2t1o" } },
    { L"a-\x05d0", { "0t0o 1t0o 2t0o", "0t1o 1t1o 2t1o", "0t0o 2t0o", "0t1o 2t1o" } },
    { L"\x05d0\t1", { "0t0o 1c0o 2t0o", "0t1o 1c1o 2t1o", "0t0o 1c0o 2t0o", "0t1o 1c1o 2t1o" } },
    { L"1\t\x05d0", { "0t0o 1c0o 2t0o", "0t1o 1c1o 2t1o", "0t0o 1c0o 2t0o", "0t1o 1c1o 2t1o" } },
    { L"a\n\n", { "0t0o 1c0 2c0", "0t1o 1c1 2c1", "0t0o 1c0 2c0", "0t1o 1c1 2c1" } },
    { L"\x05d0" L"1\n", { "0t0o 1t0xo 2c0", "0t1o 1t1o 2c1", "0t0o 1t0xo 2c0", "0t1o 2c1" } },
    { L"1\n", { "0t0o 1c0", "0t1o 1c1", "0t0o 1c0", "0t1o 1c1" } },
    { L"\x05d0" L"a\x0301", { "0t0o 1t0o", "0t1o 1t1o", "0t0o 1t0o", "0t1o 1t1o" } },
};

/* The same without a forced direction */
static const struct
{
    PCWSTR Text;
    BOOL Right, Merge;
    PCSTR Items;
} NormalCases[] =
{
    { L"\x2028" L"\x05d0", TRUE, TRUE, "0t1" },
    { L"\x05d0" L"\x2028", TRUE, TRUE, "0t1" },
    { L"\x2028" L" \x05d0", TRUE, TRUE, "0t1" },
    { L"1\x2028" L"\x0628", TRUE, TRUE, "0t2x 1t1" },
    { L"\x200e" L"1a", TRUE, TRUE, "0c2 1t2" },
    { L"\x200e" L"-1a", TRUE, TRUE, "0c2 1t2" },
    { L"\x05d0" L"\x200e" L"1a", TRUE, TRUE, "0t1 1c2 2t2" },
    { L"1a", TRUE, TRUE, "0t2x 1t2" },
    { L"!1a", TRUE, TRUE, "0t1 1t2x 2t2" },
    { L"a \t-1", TRUE, TRUE, "0t2 2c1 3t2 4t2x" },
    { L"\t$1", TRUE, TRUE, "0c1 1t2x" },
    { L"\x200e" L"-1", TRUE, TRUE, "0c2 1t2" },
    { L"\x4e2d" L"\x00b0" L"a", TRUE, TRUE, "0t2 1t2" },
    { L"\x00b0" L"1", TRUE, TRUE, "0t2x" },
    { L"1\xff11" L"\x0301", FALSE, TRUE, "0t0 1t0" },
    { L"\xff11" L"\x0301" L"1", FALSE, TRUE, "0t0 2t0" },
    { L"\x0301" L"1", FALSE, TRUE, "0t0" },
    { L"1-\t1", TRUE, FALSE, "0t2x 2c1 3t2x" },
    { L"1$\n1", TRUE, FALSE, "0t2x 2c1 3t2x" },
    { L"1\n$1", TRUE, FALSE, "0t2x 1c1 2t2x" },
    { L"1\n$\n1", TRUE, FALSE, "0t2x 1c1 2t1 3c1 4t2x" },
    { L"1\n-1", TRUE, FALSE, "0t2x 1c1 2t1 3t2x" },
    { L"\x4e2d" L" -a", TRUE, TRUE, "0t2 2t2" },
    { L"\x4e2d" L" 1a", TRUE, TRUE, "0t2 2t2" },
    { L"a !\x4e2d", TRUE, TRUE, "0t2 2t2" },
    { L"1-\n1", TRUE, FALSE, "0t2x 1t1 2c1 3t2x" },
};

static void TestItems(const SCRIPT_PROPERTIES **Properties, PCWSTR Text, BOOL Right, BOOL Merge, BOOL Override, PCSTR Expected)
{
    SCRIPT_CONTROL Control = { 0 };
    SCRIPT_STATE State = { 0 };
    SCRIPT_ITEM Items[16];
    CHAR Got[128] = "";
    INT Count = 0, j;

    winetest_push_context("%s, right %d, merge %d, override %d", wine_dbgstr_w(Text), Right, Merge, Override);
    Control.fMergeNeutralItems = Merge;
    State.uBidiLevel = Right;
    State.fOverrideDirection = Override;
    ok_hex(ScriptItemize(Text, lstrlenW(Text), ARRAYSIZE(Items) - 1, &Control, &State, Items, &Count), S_OK);
    for (j = 0; j < Count; j++)
    {
        const SCRIPT_ANALYSIS *Analysis = &Items[j].a;

        StringCchPrintfA(Got + strlen(Got), sizeof(Got) - strlen(Got), "%s%d%c%d%s%s", j ? " " : "", Items[j].iCharPos,
                         Properties[Analysis->eScript]->fControl ? 'c' : 't', Analysis->s.uBidiLevel,
                         Analysis->fLayoutRTL != Analysis->s.uBidiLevel % 2 ? "x" : "",
                         Analysis->s.fOverrideDirection ? "o" : "");
    }
    ok_str(Got, Expected);
    winetest_pop_context();
}

START_TEST(ItemizeOverride)
{
    const SCRIPT_PROPERTIES **Properties = NULL;
    INT Scripts, i, Mode;

    ok_hex(ScriptGetProperties(&Properties, &Scripts), S_OK);
    if (Properties == NULL)
        return;
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        for (Mode = 0; Mode < 4; Mode++)
            TestItems(Properties, Cases[i].Text, Mode % 2, Mode >= 2, TRUE, Cases[i].Items[Mode]);
    }
    for (i = 0; i < ARRAYSIZE(NormalCases); i++)
        TestItems(Properties, NormalCases[i].Text, NormalCases[i].Right, NormalCases[i].Merge, FALSE, NormalCases[i].Items);
}
