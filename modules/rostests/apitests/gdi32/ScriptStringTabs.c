/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test where tabs end when a caller of ScriptStringAnalyse names no tab stops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winuser.h>
#include <usp10.h>

static void
Test_Tabs(HDC Dc, PCWSTR Text, SCRIPT_TABDEF *Tabs, PCSTR Name)
{
    INT Length = lstrlenW(Text), Width, Expected = 0, Widths[32], i;
    SCRIPT_STRING_ANALYSIS Analysis = NULL;
    TEXTMETRICW Metrics;
    HRESULT Result;

    GetTextMetricsW(Dc, &Metrics);
    Width = 8 * Metrics.tmAveCharWidth;
    Result = ScriptStringAnalyse(Dc, Text, Length, 3 * Length / 2 + 16, -1, SSA_GLYPHS | SSA_FALLBACK | SSA_TAB, 0,
                                 NULL, NULL, NULL, Tabs, NULL, &Analysis);
    ok(Result == S_OK, "%s, %s: 0x%lx\n", Name, wine_dbgstr_w(Text), Result);
    if (Result != S_OK)
        return;
    Result = ScriptStringGetLogicalWidths(Analysis, Widths);
    ok(Result == S_OK, "%s, %s: 0x%lx\n", Name, wine_dbgstr_w(Text), Result);
    for (i = 0; i < Length; i++)
    {
        if (Text[i] == L'\t')
            ok(Widths[i] == Width - Expected % Width, "%s, %s: tab %d is %d wide, expected %d\n",
               Name, wine_dbgstr_w(Text), i, Widths[i], Width - Expected % Width);
        Expected += Widths[i];
    }
    ok(ScriptString_pSize(Analysis)->cx == Expected, "%s, %s: %ld wide, expected %d\n",
       Name, wine_dbgstr_w(Text), ScriptString_pSize(Analysis)->cx, Expected);
    ScriptStringFree(&Analysis);
}

START_TEST(ScriptStringTabs)
{
    static const PCWSTR Texts[] = { L"a\tb", L"\t\t", L"abcdefgh\tb", L"a\tb\tc\td", L"no tabs" };
    static const INT Scales[] = { 0, 1, 4, 8, 100 };
    static const INT Heights[] = { -13, -20 };
    HDC Dc = CreateCompatibleDC(NULL);
    SCRIPT_TABDEF Tabs = { 0 };
    HFONT Font, OldFont;
    UINT i, j, k;

    for (i = 0; i < ARRAYSIZE(Heights); i++)
    {
        Font = CreateFontW(Heights[i], 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, 0, 0, L"Tahoma");
        OldFont = SelectObject(Dc, Font);
        for (j = 0; j < ARRAYSIZE(Texts); j++)
        {
            Test_Tabs(Dc, Texts[j], NULL, "no table");
            for (k = 0; k < ARRAYSIZE(Scales); k++)
            {
                Tabs.iScale = Scales[k];
                Test_Tabs(Dc, Texts[j], &Tabs, "no stops");
            }
        }
        SelectObject(Dc, OldFont);
        DeleteObject(Font);
    }
    DeleteDC(Dc);
}
