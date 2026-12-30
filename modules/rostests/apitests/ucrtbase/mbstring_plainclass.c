/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain multibyte character classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef struct { unsigned int Input; int Result[9]; int Error[9]; } PC_ROW;
static const PC_ROW Rows[] =
{
    { 0x0, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x1, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x9, { 0, 0, 0, 0, 0, 0, 1, 0, 64 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x20, { 0, 0, 0, 0, 0, 0, 1, 0, 1 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x21, { 0, 0, 0, 0, 0, 0, 1, 1, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x30, { 0, 0, 0, 0, 0, 0, 1, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x39, { 0, 0, 0, 0, 0, 0, 1, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x41, { 0, 0, 0, 0, 0, 1, 1, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x5a, { 0, 0, 0, 0, 0, 1, 1, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x61, { 0, 0, 0, 0, 1, 0, 1, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x7a, { 0, 0, 0, 0, 1, 0, 1, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x7e, { 0, 0, 0, 0, 0, 0, 1, 1, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x7f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xa1, { 0, 0, 0, 0, 0, 0, 1, 1, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xdf, { 0, 0, 0, 0, 1, 0, 1, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8100, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x813f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8140, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8141, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x815f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8160, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x817e, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x817f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8180, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x81ff, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8200, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x824f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8258, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8260, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8279, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8281, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x829a, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x829f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8340, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x889d, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x889e, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x889f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x88a0, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x88ff, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x8900, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x9871, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x9872, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x9873, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x989e, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x989f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x98a0, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x98ff, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0x9900, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xea9d, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xea9e, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xea9f, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xeaa4, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xeaa5, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xe0a4, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
    { 0xffff, { 0, 0, 0, 0, 0, 0, 0, 0, 0 }, { 7, 7, 7, 7, 7, 7, 7, 7, 7 } },
};

typedef int (__cdecl *PFN_PLAIN_CLASSIFY)(unsigned int);

static void CheckOne(unsigned int Row, unsigned int Function, PFN_PLAIN_CLASSIFY Callback,
                     unsigned int Input, int Expected, int ExpectedError)
{
    int Result;
    int Error;

    errno = 7;
    Result = Callback(Input);
    Error = errno;
    ok(Result == Expected, "row %u function %u result %d expected %d\n", Row, Function, Result, Expected);
    ok(Error == ExpectedError, "row %u function %u errno %d expected %d\n", Row, Function, Error, ExpectedError);
}

START_TEST(mbstring_plainclass)
{
    static const PFN_PLAIN_CLASSIFY Functions[9] =
    {
        _ismbcl0, _ismbcl1, _ismbcl2, _ismbclegal,
        _ismbclower, _ismbcupper, _ismbcprint, _ismbcpunct, _ismbcblank
    };
    const char *LocaleName;
    unsigned int Index;
    unsigned int Function;

    LocaleName = setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(LocaleName != NULL, "Japanese locale is unavailable\n");
    ok(_getmbcp() == 0, "_getmbcp returned %d\n", _getmbcp());
    ok(_ismbblead(0x82) == 0, "plain lead classification changed\n");
    for (Index = 0; Index < sizeof(Rows) / sizeof(Rows[0]); ++Index)
        for (Function = 0; Function < sizeof(Functions) / sizeof(Functions[0]); ++Function)
            CheckOne(Index, Function, Functions[Function], Rows[Index].Input,
                     Rows[Index].Result[Function], Rows[Index].Error[Function]);
    setlocale(LC_CTYPE, "C");
}
