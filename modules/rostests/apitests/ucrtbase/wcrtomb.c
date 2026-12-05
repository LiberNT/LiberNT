/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover single wide-character conversion with wcrtomb
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

START_TEST(wcrtomb)
{
    static const wchar_t input[] = {L'Z', L'\0', L'Q'};
    static const char expected[] = {'Z', '\0', 'Q'};
    mbstate_t state = {0};

    for (unsigned int i = 0; i < _countof(input); ++i)
    {
        char storage[] = {'#', '?', '#'};
        size_t count = wcrtomb(storage + 1, input[i], &state);

        ok(count == 1, "Case %u returned %Iu\n", i, count);
        ok(storage[1] == expected[i], "Case %u produced %#x\n", i, (unsigned char)storage[1]);
        ok(storage[0] == '#' && storage[2] == '#', "Case %u changed the buffer boundary\n", i);
    }
}
