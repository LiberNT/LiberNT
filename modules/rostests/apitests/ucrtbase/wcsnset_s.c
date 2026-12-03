/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded wide string replacement with _wcsnset_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcsnset_s)
{
    static const struct
    {
        const wchar_t *input;
        wchar_t replacement;
        size_t count;
        const wchar_t *expected;
    } cases[] =
    {
        {L"abcd", L'Z', 2, L"ZZcd"},
        {L"abc", L'\x03a9', 5, L"\x03a9\x03a9\x03a9"},
        {L"old", L'X', 0, L"old"},
        {L"", L'x', 2, L""},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t storage[8] = {L'#'};
        wchar_t *const destination = storage + 1;
        const size_t capacity = _countof(storage) - 2;
        const size_t bytes = (wcslen(cases[i].expected) + 1) * sizeof(*destination);
        memcpy(destination, cases[i].input, bytes);
        destination[capacity] = L'#';

        errno_t result = _wcsnset_s(destination, capacity, cases[i].replacement, cases[i].count);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(!memcmp(destination, cases[i].expected, bytes), "Case %u has unexpected text or terminator\n", i);
        ok(storage[0] == L'#' && destination[capacity] == L'#', "Case %u changed the buffer boundary\n", i);
    }
}
