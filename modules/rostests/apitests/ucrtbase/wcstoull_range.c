/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check wcstoull unsigned boundaries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <wchar.h>

START_TEST(wcstoull_range)
{
    static const struct
    {
        const wchar_t *Text;
        int Base;
        unsigned long long Value;
        unsigned int Consumed;
        int Error;
    } Cases[] =
    {
        { L"18446744073709551615!", 10, ULLONG_MAX, 20, 0 },
        { L"18446744073709551616!", 10, ULLONG_MAX, 20, ERANGE },
        { L"-1!", 10, ULLONG_MAX, 2, 0 },
        { L"-18446744073709551615!", 10, 1, 21, 0 },
        { L"-18446744073709551616!", 10, ULLONG_MAX, 21, ERANGE },
        { L"\t+0xffffffffffffffff/", 0, ULLONG_MAX, 20, 0 },
        { L"0x10000000000000000/", 0, ULLONG_MAX, 19, ERANGE },
    };

    for (unsigned int Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        wchar_t *End;
        unsigned long long Value;
        int Error;

        errno = 0;
        Value = wcstoull(Cases[Index].Text, &End, Cases[Index].Base);
        Error = errno;
        ok(Value == Cases[Index].Value, "Case %u returned %llu, expected %llu\n",
           Index, Value, Cases[Index].Value);
        ok_ptr(End, Cases[Index].Text + Cases[Index].Consumed);
        ok_int(Error, Cases[Index].Error);
    }
}
