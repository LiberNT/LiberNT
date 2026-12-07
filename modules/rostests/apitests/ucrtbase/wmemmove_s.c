/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover overlapping wide moves with wmemmove_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

START_TEST(wmemmove_s)
{
    static const wchar_t before[] = {L'#', L'a', L'\x03a9', L'\x4e2d', L'z', L'#'};
    static const struct
    {
        size_t destination;
        size_t source;
        size_t count;
        wchar_t expected[_countof(before)];
    } cases[] =
    {
        {2, 1, 3, {L'#', L'a', L'a', L'\x03a9', L'\x4e2d', L'#'}},
        {1, 2, 3, {L'#', L'\x03a9', L'\x4e2d', L'z', L'z', L'#'}},
        {2, 1, 0, {L'#', L'a', L'\x03a9', L'\x4e2d', L'z', L'#'}},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t buffer[_countof(before)];
        memcpy(buffer, before, sizeof(buffer));
        const size_t capacity = _countof(buffer) - 1 - cases[i].destination;
        const errno_t result = wmemmove_s(buffer + cases[i].destination, capacity,
                                           buffer + cases[i].source, cases[i].count);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(!memcmp(buffer, cases[i].expected, sizeof(buffer)), "Case %u produced unexpected buffer contents\n", i);
    }
}
