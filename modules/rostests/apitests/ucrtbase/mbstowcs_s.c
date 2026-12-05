/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded conversion with mbstowcs_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

START_TEST(mbstowcs_s)
{
    static const char input[] = "XYZ";
    size_t size = 0;

    errno_t result = mbstowcs_s(&size, NULL, 0, input, 0);
    ok(result == 0, "Size query returned %d\n", result);
    ok(size == 4, "Size query reported %Iu wide characters\n", size);

    static const struct
    {
        size_t capacity;
        size_t limit;
        const wchar_t *expected;
        errno_t status;
    } cases[] =
    {
        {4, _TRUNCATE, L"XYZ", 0},
        {3, _TRUNCATE, L"XY", STRUNCATE},
        {5, 2, L"XY", 0},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t storage[] = {L'#', L'?', L'?', L'?', L'?', L'?', L'#'};
        wchar_t *destination = storage + 1;
        size_t capacity = cases[i].capacity;
        size_t words = wcslen(cases[i].expected) + 1;
        destination[capacity] = L'#';
        size = 0;

        result = mbstowcs_s(&size, destination, capacity, input, cases[i].limit);
        ok(result == cases[i].status, "Case %u returned %d\n", i, result);
        ok(size == words, "Case %u reported %Iu wide characters\n", i, size);
        ok(!memcmp(destination, cases[i].expected, words * sizeof(*destination)), "Case %u produced unexpected wide characters\n", i);
        ok(storage[0] == L'#' && destination[capacity] == L'#', "Case %u changed the buffer boundary\n", i);
    }
}
