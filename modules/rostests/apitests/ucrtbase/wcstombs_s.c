/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded conversion with wcstombs_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcstombs_s)
{
    static const wchar_t input[] = L"XYZ";
    size_t size = 0;

    errno_t result = wcstombs_s(&size, NULL, 0, input, 0);
    ok(result == 0, "Size query returned %d\n", result);
    ok(size == 4, "Size query reported %Iu bytes\n", size);

    static const struct
    {
        size_t capacity;
        size_t limit;
        const char *expected;
        errno_t status;
    } cases[] =
    {
        {4, _TRUNCATE, "XYZ", 0},
        {3, _TRUNCATE, "XY", STRUNCATE},
        {5, 2, "XY", 0},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        char storage[] = {'#', '?', '?', '?', '?', '?', '#'};
        char *destination = storage + 1;
        size_t capacity = cases[i].capacity;
        size_t bytes = strlen(cases[i].expected) + 1;
        destination[capacity] = '#';
        size = 0;

        result = wcstombs_s(&size, destination, capacity, input, cases[i].limit);
        ok(result == cases[i].status, "Case %u returned %d\n", i, result);
        ok(size == bytes, "Case %u reported %Iu bytes\n", i, size);
        ok(!memcmp(destination, cases[i].expected, bytes), "Case %u produced unexpected bytes\n", i);
        ok(storage[0] == '#' && destination[capacity] == '#', "Case %u changed the buffer boundary\n", i);
    }
}
