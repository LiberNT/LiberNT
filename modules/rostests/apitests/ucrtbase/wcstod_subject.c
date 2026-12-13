/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Check wcstod subject boundaries
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <math.h>
#include <stdlib.h>
#include <wchar.h>

START_TEST(wcstod_subject)
{
    static const struct
    {
        const wchar_t *Text;
        unsigned int Length;
        double Expected;
    } Cases[] =
    {
        { L"\t-12.5e+1\u03a9", 9, -125.0 },
        { L"+.25e-2!", 7, 0.0025 },
        { L"12e+?", 2, 12.0 },
        { L"-0.0e0/", 6, -0.0 },
        { L"  -.", 0, 0.0 },
        { L"\u03a912", 0, 0.0 },
        { L"12\0.5", 2, 12.0 },
        { L"1.5\ufeff2", 3, 1.5 },
    };

    for (unsigned int Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        wchar_t *End;
        double Result = wcstod(Cases[Index].Text, &End);

        ok(Result == Cases[Index].Expected && !!signbit(Result) == !!signbit(Cases[Index].Expected),
           "wcstod case %u returned %.17g with sign %d\n", Index, Result, !!signbit(Result));
        ok_ptr(End, Cases[Index].Text + Cases[Index].Length);
    }
}
