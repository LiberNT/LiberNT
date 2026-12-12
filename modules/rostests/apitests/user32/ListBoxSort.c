/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests where a sorted list box inserts a string, bracketed entries included
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

/* Each row tells, for every string of the table in turn, whether the row's string goes before ('<') or after ('>') it */
static const struct
{
    PCWSTR String;
    PCSTR Order;
} Tests[] =
{
    { L"abc", "<<<<<<<<<<<<><<<<<>>>>>><<<<<<<<<<<<<<<" },
    { L"ABC", "<<<<<<<<<<<<><<<<<>>>>>><<<<<<<<<<<<<<<" },
    { L"abd", ">><<<<<<<>><><<<<>>>>>>><<<<<<<<<<<<<<<" },
    { L"b", ">>><<<<<<>><><<<<>>>>>>><<<<<<<<<<<<<<<" },
    { L"[abc]", ">>>><<<<<<>>>>><>>><><>>>>><><>>>>><<<<" },
    { L"[-abc-]", ">>>>><<<<<>>>>><>>><><>>>>><><>>>>><<><" },
    { L"[abd]", ">>>>>><<<<>>>>><>>><><>>>>><><>>>>><<>>" },
    { L"[-b-]", ">>>>>>><><>>>>>>>>><><>>>>><><>>>>><<>>" },
    { L"[b]", ">>>>>>><<<>>>>>>>>><><>>>>><><>>>>><<>>" },
    { L"-abc-", ">><<>>>>><>>>>>>><>>>>>>>>>>>>>>>><>>>>" },
    { L"a-bc", ">><<<<<<<<<<><<<<<>>>>>><<<<<<<<<<<<<<<" },
    { L"[", ">>>><<<<<<><><<<<>><><>><<<<<<<<<<><<<<" },
    { L"-", "<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<<" },
    { L"[]", ">>>><<<<<<>>><<<<>><><>><<<<<<<><<><<<<" },
    { L"[-]", ">>>><<<<<<>>>><<<>><><>><<<<<<<><<><<<<" },
    { L"[-b", ">>>>>>><<<>>>>><>>><><>>>>><><>>>>><<>>" },
    { L"[abc", ">>>><<<<<<>>>>><<>><><>>>>><><>>>>><<<<" },
    { L"abc]", ">><<<<<<<>><><<<<<>>>>>><<<<<<<<<<<<<<<" },
    { L"1abc", "<<<<<<<<<<<<><<<<<<>>>><<<<<<<<<<<<<<<<" },
    { L"_abc", "<<<<>>>>><<>>>>>><<<><><>>>>>>>>>><>>>>" },
    { L"(abc)", "<<<<<<<<<<<<><<<<<<<<<><<<<<<<<<<<<<<<<" },
    { L"{abc}", "<<<<>>>>><<>>>>>><<>><><>>>>>>>>>><>>>>" },
    { L" abc", "<<<<<<<<<<<<><<<<<<<<<<<<<<<<<<<<<<<<<<" },
    { L"a[bc", "<<<<<<<<<<<<><<<<<>>>>><<<<<<<<<<<<<<<<" },
    { L"[1]", ">>>><<<<<<>>>>><<>><><>><<<<<<>>><><<<<" },
    { L"[-1-]", ">>>><<<<<<>>>>><<>><><>>><<<<<>>><><<<<" },
    { L"[-a-]", ">>>><<<<<<>>>>><<>><><>>>><<><>>><><<<<" },
    { L"[-c-]", ">>>>>>>>><>>>>>>>>><><>>>>><>>>>>>><<>>" },
    { L"[a]", ">>>><<<<<<>>>>><<>><><>>>><<<<>>><><<<<" },
    { L"[c]", ">>>>>>>>><>>>>>>>>><><>>>>><><>>>>><<>>" },
    { L"[--]", ">>>><<<<<<>>>>><<>><><>><<<<<<<><<><<<<" },
    { L"[-", ">>>><<<<<<>>><<<<>><><>><<<<<<<<<<><<<<" },
    { L"[-]x", ">>>><<<<<<>>>>><<>><><>><<<<<<>><<><<<<" },
    { L"[-ab", ">>>><<<<<<>>>>><<>><><>>>>><><>>><><<<<" },
    { L"z", ">>>><<<<<>><><<<<>>>>>>><<<<<<<<<<<<<<<" },
    { L"[z]", ">>>>>>>>><>>>>>>>>><><>>>>>>>>>>>>><<>>" },
    { L"[-z-]", ">>>>>>>>><>>>>>>>>><><>>>>>>>>>>>>>><>>" },
    { L"[ABC]", ">>>><<<<<<>>>>><>>><><>>>>><><>>>>><<<<" },
    { L"[-ABC-]", ">>>>><<<<<>>>>><>>><><>>>>><><>>>>><<><" },
};

static
VOID
TestClass(
    _In_ PCWSTR Class)
{
    WCHAR First[32];
    LRESULT Index;
    HWND List;
    ULONG i, j;

    for (i = 0; i < RTL_NUMBER_OF(Tests); i++)
    {
        ok(strlen(Tests[i].Order) == RTL_NUMBER_OF(Tests), "Row %lu has %lu entries\n", i, (ULONG)strlen(Tests[i].Order));
        for (j = 0; j < RTL_NUMBER_OF(Tests); j++)
        {
            List = CreateWindowExW(0, Class, L"", LBS_HASSTRINGS | LBS_SORT, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
            ok(List != NULL, "No list box: %lu\n", GetLastError());
            if (List == NULL)
                return;

            Index = SendMessageW(List, LB_ADDSTRING, 0, (LPARAM)Tests[j].String);
            ok(Index == 0, "'%ls' was added at %Id\n", Tests[j].String, (ptrdiff_t)Index);
            Index = SendMessageW(List, LB_ADDSTRING, 0, (LPARAM)Tests[i].String);
            ok(Index == (Tests[i].Order[j] == '<' ? 0 : 1), "%ls: '%ls' was added at %Id next to '%ls'\n",
               Class, Tests[i].String, (ptrdiff_t)Index, Tests[j].String);
            First[0] = UNICODE_NULL;
            SendMessageW(List, LB_GETTEXT, 0, (LPARAM)First);
            ok(!wcscmp(First, Tests[i].Order[j] == '<' ? Tests[i].String : Tests[j].String),
               "%ls: the first of '%ls' and '%ls' is '%ls'\n", Class, Tests[i].String, Tests[j].String, First);
            ok(SendMessageW(List, LB_GETCOUNT, 0, 0) == 2, "The list box holds %Id strings\n",
               (ptrdiff_t)SendMessageW(List, LB_GETCOUNT, 0, 0));
            DestroyWindow(List);
        }
    }
}

START_TEST(ListBoxSort)
{
    static const PCWSTR Strings[] = { L"abc", L"[abc]", L"[-abc-]", L"abd", L"[abd]", L"[-b-]", L"-abc-", L"ABC" };
    static const PCWSTR Sorted[] = { L"ABC", L"abc", L"abd", L"[abc]", L"[-abc-]", L"[abd]", L"[-b-]", L"-abc-" };
    WCHAR Text[32];
    HWND List;
    ULONG i;

    TestClass(L"ListBox");

    List = CreateWindowExW(0, L"ListBox", L"", LBS_HASSTRINGS | LBS_SORT, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    ok(List != NULL, "No list box: %lu\n", GetLastError());
    if (List == NULL)
        return;
    for (i = 0; i < RTL_NUMBER_OF(Strings); i++)
        SendMessageW(List, LB_ADDSTRING, 0, (LPARAM)Strings[i]);
    for (i = 0; i < RTL_NUMBER_OF(Sorted); i++)
    {
        Text[0] = UNICODE_NULL;
        SendMessageW(List, LB_GETTEXT, i, (LPARAM)Text);
        ok(!wcscmp(Text, Sorted[i]), "String %lu is '%ls', expected '%ls'\n", i, Text, Sorted[i]);
    }
    ok(SendMessageW(List, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)L"abc") == 0, "'abc' was found at %Id\n",
       (ptrdiff_t)SendMessageW(List, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)L"abc"));
    ok(SendMessageW(List, LB_FINDSTRINGEXACT, 0, (LPARAM)L"abc") == 1, "'abc' was found after 0 at %Id\n",
       (ptrdiff_t)SendMessageW(List, LB_FINDSTRINGEXACT, 0, (LPARAM)L"abc"));
    ok(SendMessageW(List, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)L"[abc]") == 3, "'[abc]' was found at %Id\n",
       (ptrdiff_t)SendMessageW(List, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)L"[abc]"));
    ok(SendMessageW(List, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)L"b") == LB_ERR, "'b' was found at %Id\n",
       (ptrdiff_t)SendMessageW(List, LB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)L"b"));
    ok(SendMessageW(List, LB_FINDSTRING, (WPARAM)-1, (LPARAM)L"b") == 6, "The prefix 'b' was found at %Id\n",
       (ptrdiff_t)SendMessageW(List, LB_FINDSTRING, (WPARAM)-1, (LPARAM)L"b"));
    DestroyWindow(List);
}
