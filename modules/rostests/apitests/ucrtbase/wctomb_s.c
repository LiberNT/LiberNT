/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover bounded conversion with wctomb_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <wchar.h>

START_TEST(wctomb_s)
{
    static const struct
    {
        wchar_t input;
        char expected;
    } cases[] =
    {
        {L'A', 'A'},
        {L'\n', '\n'},
        {L'\0', '\0'},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        char storage[] = {'#', '?', '#'};
        int size = -1;
        errno_t result = wctomb_s(&size, storage + 1, 1, cases[i].input);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(size == 1, "Case %u reported %d bytes\n", i, size);
        ok(storage[1] == cases[i].expected, "Case %u produced %#x\n", i, (unsigned char)storage[1]);
        ok(storage[0] == '#' && storage[2] == '#', "Case %u changed the buffer boundary\n", i);
    }
}
