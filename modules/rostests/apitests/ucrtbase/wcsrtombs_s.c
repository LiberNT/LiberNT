/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check bounded wide string conversion with wcsrtombs_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

START_TEST(wcsrtombs_s)
{
    static const wchar_t input[] = L"XYZ";
    const wchar_t *cursor = input;
    mbstate_t state = {0};
    size_t size = 0;

    errno_t result = wcsrtombs_s(&size, NULL, 0, &cursor, 0, &state);
    ok(result == 0, "Size query returned %d\n", result);
    ok(size == 4, "Size query reported %Iu bytes\n", size);

    static const struct
    {
        size_t capacity;
        size_t limit;
        const char *expected;
        size_t bytes;
    } cases[] =
    {
        {4, 4, "XYZ", 4},
        {5, 2, "XY", 3},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        char storage[] = {'#', '?', '?', '?', '?', '?', '#'};
        char *destination = storage + 1;
        destination[cases[i].capacity] = '#';
        cursor = input;
        state = (mbstate_t){0};
        size = 0;

        result = wcsrtombs_s(&size, destination, cases[i].capacity, &cursor, cases[i].limit, &state);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(size == cases[i].bytes, "Case %u reported %Iu bytes\n", i, size);
        ok(!memcmp(destination, cases[i].expected, cases[i].bytes), "Case %u produced unexpected bytes\n", i);
        ok(storage[0] == '#' && destination[cases[i].capacity] == '#', "Case %u changed the buffer boundary\n", i);
    }
}
