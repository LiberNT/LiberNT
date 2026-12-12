/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Role and state text buffer contracts
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <oleacc.h>

START_TEST(RoleStateText)
{
    static const struct
    {
        UINT (WINAPI *get_a)(DWORD, CHAR *, UINT);
        UINT (WINAPI *get_w)(DWORD, WCHAR *, UINT);
        DWORD valid;
        DWORD invalid;
    } tests[] =
    {
        { GetRoleTextA, GetRoleTextW, ROLE_SYSTEM_TITLEBAR, -1 },
        { GetStateTextA, GetStateTextW, STATE_SYSTEM_UNAVAILABLE, 1u << 31 }
    };
    static const DWORD sentinel = 0x12345678;
    WCHAR full_w[128], short_w[3], *borrowed;
    char full_a[128], short_a[128];
    UINT i, len_a, len_w, ret;
    DWORD error;

    for (i = 0; i < ARRAY_SIZE(tests); i++)
    {
        len_a = tests[i].get_a(tests[i].valid, NULL, 7);
        len_w = tests[i].get_w(tests[i].valid, NULL, 7);
        ok(len_a > 2 && len_a < ARRAY_SIZE(full_a) - 1, "Unexpected ANSI length for case %u, %u\n", i, len_a);
        ok(len_w > 2 && len_w < ARRAY_SIZE(full_w), "Unexpected Unicode length for case %u, %u\n", i, len_w);
        if (len_a <= 2 || len_a >= ARRAY_SIZE(full_a) - 1 || len_w <= 2 || len_w >= ARRAY_SIZE(full_w))
            continue;

        memset(full_a, '*', sizeof(full_a));
        ret = tests[i].get_a(tests[i].valid, full_a, len_a + 1);
        ok(ret == len_a && !full_a[len_a] && full_a[len_a + 1] == '*',
                "ANSI call in case %u returned %u, expected %u\n", i, ret, len_a);

        short_a[0] = short_a[1] = '*';
        SetLastError(sentinel);
        ret = tests[i].get_a(tests[i].valid, short_a, 0);
        error = GetLastError();
        ok(!ret && error == ERROR_INSUFFICIENT_BUFFER, "ANSI zero capacity in case %u returned %u, %lu\n",
                i, ret, error);
        ok(short_a[0] == '*' && short_a[1] == '*', "ANSI zero capacity in case %u changed its buffer\n", i);

        memset(short_a, '*', sizeof(short_a));
        SetLastError(sentinel);
        ret = tests[i].get_a(tests[i].valid, short_a, len_a);
        error = GetLastError();
        ok(!ret && error == ERROR_INVALID_PARAMETER, "Short ANSI buffer in case %u returned %u, %lu\n",
                i, ret, error);
        ok(!short_a[0],
                "Short ANSI buffer in case %u did not return an empty string\n", i);

        ret = tests[i].get_w(tests[i].valid, full_w, ARRAY_SIZE(full_w));
        ok(ret == len_w && !full_w[len_w], "Unicode call in case %u returned %u, expected %u\n", i, ret, len_w);
        short_w[0] = short_w[1] = short_w[2] = '*';
        ret = tests[i].get_w(tests[i].valid, short_w, 2);
        ok(ret == 1 && short_w[0] == full_w[0] && !short_w[1] && short_w[2] == '*',
                "Short Unicode buffer in case %u returned %u\n", i, ret);

        short_a[0] = short_a[1] = '*';
        SetLastError(sentinel);
        ret = tests[i].get_a(tests[i].invalid, short_a, 2);
        error = GetLastError();
        ok(!ret && error == sentinel && !short_a[0] && short_a[1] == '*',
                "Invalid ANSI ID in case %u returned %u, %lu\n", i, ret, error);

        borrowed = NULL;
        SetLastError(sentinel);
        ret = tests[i].get_w(tests[i].invalid, (WCHAR *)&borrowed, 0);
        error = GetLastError();
        ok(!ret && error == sentinel && borrowed, "Invalid Unicode ID in case %u returned %u, %lu, %p\n",
                i, ret, error, borrowed);
    }
}
