/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check exact-fit wide string uppercasing
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcsupr_s)
{
    static const struct
    {
        const wchar_t *input;
        const wchar_t *expected;
    } cases[] =
    {
        {L"aBc09-!", L"ABC09-!"},
        {L"z", L"Z"},
        {L"", L""},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t storage[12];
        wchar_t *buffer = storage + 1;
        size_t words = wcslen(cases[i].input) + 1;
        memcpy(buffer, cases[i].input, words * sizeof(*buffer));
        storage[0] = buffer[words] = L'#';

        errno_t result = _wcsupr_s(buffer, words);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(!memcmp(buffer, cases[i].expected, words * sizeof(*buffer)),
           "Case %u produced unexpected wide characters\n", i);
        ok(storage[0] == L'#' && buffer[words] == L'#', "Case %u changed the buffer boundary\n", i);
    }
}
