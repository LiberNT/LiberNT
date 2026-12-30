/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrFormatKBSizeA behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

START_TEST(StrFormatKBSizeA)
{
    static const LONGLONG sizes[] = {1024, 1048576};
    CHAR guard[32] = {'!', '!', '!', 0};
    const CHAR *returned = StrFormatKBSizeA(1024, guard, 0);
    ok_ptr(returned, guard);
    ok(guard[0] == '!', "Zero capacity touched the destination\n");
    returned = StrFormatKBSizeA(1024, guard, MAXUINT);
    ok_ptr(returned, guard);
    ok(!guard[0] && guard[1] == '!', "Invalid capacity did not write only the terminator\n");

    for (UINT i = 0; i < ARRAYSIZE(sizes); ++i)
    {
        CHAR reference[32] = {0};
        CHAR output[32] = {0};
        const CHAR *result = StrFormatKBSizeA(sizes[i], reference, ARRAYSIZE(reference));
        ok_ptr(result, reference);
        if (result != reference)
            continue;

        UINT capacity = lstrlenA(reference) + 1;
        ok(capacity > 1 && capacity < ARRAYSIZE(output), "unexpected capacity %u\n", capacity);
        if (capacity <= 1 || capacity >= ARRAYSIZE(output))
            continue;

        output[capacity] = '!';
        result = StrFormatKBSizeA(sizes[i], output, capacity);
        ok_ptr(result, output);
        ok(!memcmp(output, reference, capacity * sizeof(output[0])), "exact-size output differs\n");
        ok(output[capacity] == '!', "exact-size output touched the guard\n");

        for (UINT limit = 1; limit < capacity; ++limit)
        {
            output[limit] = '!';
            result = StrFormatKBSizeA(sizes[i], output, limit);
            ok_ptr(result, output);
            ok(!memcmp(output, reference, (limit - 1) * sizeof(output[0])) && !output[limit - 1],
               "capacity %u did not preserve the terminated prefix\n", limit);
            ok(output[limit] == '!', "capacity %u touched the guard\n", limit);
        }
    }
}
