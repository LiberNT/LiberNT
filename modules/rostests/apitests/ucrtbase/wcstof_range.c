/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check wcstof overflow and underflow
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <wchar.h>

START_TEST(wcstof_range)
{
    static const struct
    {
        const wchar_t *Text;
        unsigned int Length;
        float Expected;
        int Error;
    } Cases[] =
    {
        { L"1e40!", 4, INFINITY, ERANGE },
        { L"-1e40!", 5, -INFINITY, ERANGE },
        { L"1e-60!", 5, 0.0f, ERANGE },
        { L"-1e-60!", 6, -0.0f, ERANGE },
        { L"0x1p-126/", 8, FLT_MIN, 0 },
    };

    for (unsigned int Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        wchar_t *End;
        errno = 0;
        float Result = wcstof(Cases[Index].Text, &End);
        int Error = errno;

        ok(Result == Cases[Index].Expected && !!signbit(Result) == !!signbit(Cases[Index].Expected),
           "wcstof case %u returned %.9g with sign %d\n", Index, Result, !!signbit(Result));
        ok_ptr(End, Cases[Index].Text + Cases[Index].Length);
        ok_int(Error, Cases[Index].Error);
    }
}
