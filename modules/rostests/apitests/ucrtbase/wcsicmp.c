/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover case-insensitive wide string ordering
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcsicmp)
{
    static const struct
    {
        const wchar_t *left;
        const wchar_t *right;
        int order;
    } cases[] =
    {
        {L"ABC", L"abc", 0},
        {L"abC", L"ABCD", -1},
        {L"AbCd", L"aBC", 1},
        {L"xZ", L"Xa", 1},
        {L"xa", L"xZ", -1},
        {L"", L"", 0},
        {L"[", L"A", -1},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int result = _wcsicmp(cases[i].left, cases[i].right);
        int order = (result > 0) - (result < 0);
        ok(order == cases[i].order, "Case %u returned %d\n", i, result);
    }
}
