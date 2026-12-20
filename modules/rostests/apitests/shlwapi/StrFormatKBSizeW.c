/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check StrFormatKBSizeW behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <shlwapi.h>

static void TestSignedSizes(void)
{
    static const struct
    {
        LONGLONG bytes, positive;
        BOOL negative;
    } cases[] =
    {
        {-1025, 0, FALSE},
        {-2046, 0, FALSE},
        {-2047, 1024, TRUE},
        {MINLONGLONG, MAXLONGLONG - 1023, TRUE},
        {MAXLONGLONG, MAXLONGLONG - 1023, TRUE},
    };
    for (UINT i = 0; i < ARRAYSIZE(cases); ++i)
    {
        WCHAR value[128], magnitude[128];
        if (!StrFormatKBSizeW(cases[i].bytes, value, ARRAYSIZE(value)) ||
            !StrFormatKBSizeW(cases[i].positive, magnitude, ARRAYSIZE(magnitude)))
        {
            ok(0, "Signed size case %u did not format\n", i);
            continue;
        }
        if (cases[i].negative)
        {
            WCHAR *end = wcschr(value, L')');
            ok(value[0] == L'(' && end, "Case %u did not enclose the negative number in parentheses\n", i);
            if (value[0] != L'(' || !end) continue;
            memmove(end, end + 1, (lstrlenW(end + 1) + 1) * sizeof(*end));
        }
        ok(!lstrcmpW(value + cases[i].negative, magnitude), "Case %u formatted the wrong magnitude\n", i);
    }
}

START_TEST(StrFormatKBSizeW)
{
    static const LONGLONG sizes[] = {1024, 1048576};
    WCHAR guard[32] = {L'!', L'!', L'!', 0};
    const WCHAR *returned = StrFormatKBSizeW(1024, guard, 0);
    ok_ptr(returned, guard);
    ok(guard[0] == L'!', "Zero capacity touched the destination\n");
    returned = StrFormatKBSizeW(1024, guard, MAXUINT);
    ok_ptr(returned, guard);
    ok(!guard[0] && guard[1] == L'!', "Invalid capacity did not write only the terminator\n");

    TestSignedSizes();
    for (UINT i = 0; i < ARRAYSIZE(sizes); ++i)
    {
        WCHAR reference[32] = {0};
        WCHAR output[32] = {0};
        const WCHAR *result = StrFormatKBSizeW(sizes[i], reference, ARRAYSIZE(reference));
        ok_ptr(result, reference);
        if (result != reference)
            continue;

        UINT capacity = lstrlenW(reference) + 1;
        ok(capacity > 1 && capacity < ARRAYSIZE(output), "unexpected capacity %u\n", capacity);
        if (capacity <= 1 || capacity >= ARRAYSIZE(output))
            continue;

        output[capacity] = L'!';
        result = StrFormatKBSizeW(sizes[i], output, capacity);
        ok_ptr(result, output);
        ok(!memcmp(output, reference, capacity * sizeof(output[0])), "exact-size output differs\n");
        ok(output[capacity] == L'!', "exact-size output touched the guard\n");

        for (UINT limit = 1; limit < capacity; ++limit)
        {
            output[limit] = L'!';
            result = StrFormatKBSizeW(sizes[i], output, limit);
            ok_ptr(result, output);
            ok(!memcmp(output, reference, (limit - 1) * sizeof(output[0])) && !output[limit - 1],
               "capacity %u did not preserve the terminated prefix\n", limit);
            ok(output[limit] == L'!', "capacity %u touched the guard\n", limit);
        }
    }
}
