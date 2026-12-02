/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded wide string append
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcsncat_s)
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
        {6, L"abcd", 3, 0, L"Goabc"},
        {6, L"\x03a9", 4, 0, L"Go\x03a9"},
        {3, L"ignored", 0, 0, L"Go"},
        {5, L"abcd", _TRUNCATE, STRUNCATE, L"Goab"},
        {4, L"x", _TRUNCATE, 0, L"Gox"},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t storage[7] = {L'G', L'o', 0};
        const size_t capacity = cases[i].capacity;
        const size_t bytes = (wcslen(cases[i].expected) + 1) * sizeof(*storage);
        storage[capacity] = L'#';

        errno_t result = wcsncat_s(storage, capacity, cases[i].source, cases[i].count);
        ok(result == cases[i].status, "Case %u returned %d, expected %d\n", i, result, cases[i].status);
        ok(!memcmp(storage, cases[i].expected, bytes), "Case %u has unexpected text or terminator\n", i);
        ok(storage[capacity] == L'#', "Case %u modified the buffer boundary\n", i);
    }
}
