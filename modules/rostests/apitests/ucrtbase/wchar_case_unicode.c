/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate non-ASCII wide character case conversion in the startup locale
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <wctype.h>

START_TEST(wchar_case_unicode)
{
    static const struct
    {
        wint_t Input;
        wint_t Upper;
        wint_t Lower;
    } Rows[] =
    {
        {0x00c4, 0x00c4, 0x00c4},
        {0x00d6, 0x00d6, 0x00d6},
        {0x00e4, 0x00e4, 0x00e4},
        {0x00f6, 0x00f6, 0x00f6},
        {0x0391, 0x0391, 0x0391},
        {0x03b1, 0x03b1, 0x03b1},
        {0x0410, 0x0410, 0x0410},
        {0x0430, 0x0430, 0x0430},
    };
    size_t Index;

    for (Index = 0; Index < _countof(Rows); ++Index)
    {
        wint_t Upper;
        wint_t Lower;
        int Error;

        errno = 7;
        Upper = towupper(Rows[Index].Input);
        Error = errno;
        ok(Upper == Rows[Index].Upper, "unicode towupper row %Iu got U+%04X expected U+%04X\n",
           Index, (unsigned int)Upper, (unsigned int)Rows[Index].Upper);
        ok(Error == 7, "unicode towupper row %Iu errno %d expected 7\n", Index, Error);

        errno = 7;
        Lower = towlower(Rows[Index].Input);
        Error = errno;
        ok(Lower == Rows[Index].Lower, "unicode towlower row %Iu got U+%04X expected U+%04X\n",
           Index, (unsigned int)Lower, (unsigned int)Rows[Index].Lower);
        ok(Error == 7, "unicode towlower row %Iu errno %d expected 7\n", Index, Error);
    }
}
