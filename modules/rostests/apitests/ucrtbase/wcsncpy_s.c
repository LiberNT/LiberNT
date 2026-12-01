/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded wide string copying with wcsncpy_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcsncpy_s)
{
    static const struct
    {
        size_t capacity;
        const wchar_t *source;
        size_t count;
        errno_t status;
        const wchar_t *expected;
    } cases[] =
    {
        {4, L"abcde", 3, 0, L"abc"},
        {6, L"\x03a9\x4e2d", 4, 0, L"\x03a9\x4e2d"},
        {2, L"text", 0, 0, L""},
        {4, L"hello", _TRUNCATE, STRUNCATE, L"hel"},
        {5, L"safe", _TRUNCATE, 0, L"safe"},
        {1, L"x", _TRUNCATE, STRUNCATE, L""},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t storage[8] = {L'#', L'?'};
        wchar_t *const destination = storage + 1;
        const size_t capacity = cases[i].capacity;
        const size_t bytes = (wcslen(cases[i].expected) + 1) * sizeof(*destination);
        destination[capacity] = L'#';

        errno_t result = wcsncpy_s(destination, capacity, cases[i].source, cases[i].count);
        ok(result == cases[i].status, "Case %u returned %d, expected %d\n", i, result, cases[i].status);
        ok(!memcmp(destination, cases[i].expected, bytes), "Case %u has unexpected text or terminator\n", i);
        ok(storage[0] == L'#' && destination[capacity] == L'#', "Case %u changed a buffer boundary\n", i);
    }
}
