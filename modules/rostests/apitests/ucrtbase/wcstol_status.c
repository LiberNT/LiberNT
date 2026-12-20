/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wcstol range status and end pointers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <wchar.h>

START_TEST(wcstol_status)
{
    static const struct
    {
        const wchar_t *Text;
        int Base;
        long Value;
        unsigned int Consumed;
        int Error;
    } Cases[] =
    {
        { L"2147483647!", 10, LONG_MAX, 10, 0 },
        { L"2147483648!", 10, LONG_MAX, 10, ERANGE },
        { L"-2147483648!", 10, LONG_MIN, 11, 0 },
        { L"-2147483649!", 10, LONG_MIN, 11, ERANGE },
        { L" \t+0x2a?", 0, 42, 7, 0 },
        { L"089", 0, 0, 1, 0 },
        { L"no digits", 0, 0, 0, 0 },
    };
    unsigned int Index;

    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        wchar_t *End;
        long Value;
        int Error;

        errno = 0;
        Value = wcstol(Cases[Index].Text, &End, Cases[Index].Base);
        Error = errno;
        ok(Value == Cases[Index].Value, "Case %u returned %ld, expected %ld\n",
           Index, Value, Cases[Index].Value);
        ok_ptr(End, Cases[Index].Text + Cases[Index].Consumed);
        ok_int(Error, Cases[Index].Error);
    }
}
