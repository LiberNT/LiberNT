/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate wide character case conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <wctype.h>

START_TEST(wchar_case_simple)
{
    static const struct
    {
        wint_t Input;
        wint_t Upper;
        wint_t Lower;
    } Rows[] =
    {
        {L'a', L'A', L'a'},
        {L'm', L'M', L'm'},
        {L'z', L'Z', L'z'},
        {L'A', L'A', L'a'},
        {L'M', L'M', L'm'},
        {L'Z', L'Z', L'z'},
        {L'0', L'0', L'0'},
        {L'_', L'_', L'_'},
        {L' ', L' ', L' '},
        {WEOF, WEOF, WEOF},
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
        ok(Upper == Rows[Index].Upper, "towupper row %Iu got U+%04X expected U+%04X\n",
           Index, (unsigned int)Upper, (unsigned int)Rows[Index].Upper);
        ok(Error == 7, "towupper row %Iu errno %d expected 7\n", Index, Error);

        errno = 7;
        Lower = towlower(Rows[Index].Input);
        Error = errno;
        ok(Lower == Rows[Index].Lower, "towlower row %Iu got U+%04X expected U+%04X\n",
           Index, (unsigned int)Lower, (unsigned int)Rows[Index].Lower);
        ok(Error == 7, "towlower row %Iu errno %d expected 7\n", Index, Error);
    }
}
