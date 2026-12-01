/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide string replacement with _wcsset_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcsset_s)
{
    static const struct
    {
        const wchar_t *input;
        size_t capacity;
        wchar_t replacement;
        const wchar_t *expected;
    } cases[] =
    {
        {L"abc", 4, L'Z', L"ZZZ"},
        {L"xy", 5, L'\x03a9', L"\x03a9\x03a9"},
        {L"", 1, L'x', L""},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t storage[7] = {L'#'};
        wchar_t *const destination = storage + 1;
        const size_t bytes = (wcslen(cases[i].input) + 1) * sizeof(*destination);
        const size_t capacity = cases[i].capacity;
        memcpy(destination, cases[i].input, bytes);
        destination[capacity] = L'#';

        errno_t result = _wcsset_s(destination, capacity, cases[i].replacement);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(!memcmp(destination, cases[i].expected, bytes), "Case %u has unexpected text or terminator\n", i);
        ok(storage[0] == L'#' && destination[capacity] == L'#', "Case %u changed the buffer boundary\n", i);
    }
}
