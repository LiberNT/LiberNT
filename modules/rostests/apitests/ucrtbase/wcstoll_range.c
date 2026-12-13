/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check wcstoll signed 64-bit boundaries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <wchar.h>

START_TEST(wcstoll_range)
{
    static const struct
    {
        const wchar_t *Text;
        int Base;
        long long Value;
        unsigned int Consumed;
        int Error;
    } Cases[] =
    {
        { L"9223372036854775807!", 10, LLONG_MAX, 19, 0 },
        { L"9223372036854775808!", 10, LLONG_MAX, 19, ERANGE },
        { L"-9223372036854775808!", 10, LLONG_MIN, 20, 0 },
        { L"-9223372036854775809!", 10, LLONG_MIN, 20, ERANGE },
        { L"\t+0x7fffffffffffffff/", 0, LLONG_MAX, 20, 0 },
        { L"0x8000000000000000/", 0, LLONG_MAX, 18, ERANGE },
        { L" -0x8000000000000000/", 0, LLONG_MIN, 20, 0 },
        { L" -?", 10, 0, 0, 0 },
    };

    for (unsigned int Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        wchar_t *End;
        long long Value;
        int Error;

        errno = 0;
        Value = wcstoll(Cases[Index].Text, &End, Cases[Index].Base);
        Error = errno;
        ok(Value == Cases[Index].Value, "Case %u returned %lld, expected %lld\n",
           Index, Value, Cases[Index].Value);
        ok_ptr(End, Cases[Index].Text + Cases[Index].Consumed);
        ok_int(Error, Cases[Index].Error);
    }
}
