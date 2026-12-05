/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover fixed-count wide copies with wmemcpy_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

START_TEST(wmemcpy_s)
{
    static const wchar_t source[] = {L'\x03a9', 0, L'\x4e2d', L'z'};
    static const wchar_t before[] = {L'#', L'a', L'b', L'c', L'd', L'#'};
    static const struct
    {
        size_t capacity;
        size_t count;
        wchar_t expected[_countof(before)];
    } cases[] =
    {
        {3, 3, {L'#', L'\x03a9', 0, L'\x4e2d', L'd', L'#'}},
        {4, 2, {L'#', L'\x03a9', 0, L'c', L'd', L'#'}},
        {4, 0, {L'#', L'a', L'b', L'c', L'd', L'#'}},
    };

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        wchar_t buffer[_countof(before)];
        memcpy(buffer, before, sizeof(buffer));
        const errno_t result = wmemcpy_s(buffer + 1, cases[i].capacity, source, cases[i].count);
        ok(result == 0, "Case %u returned %d\n", i, result);
        ok(!memcmp(buffer, cases[i].expected, sizeof(buffer)), "Case %u produced unexpected buffer contents\n", i);
    }
}
