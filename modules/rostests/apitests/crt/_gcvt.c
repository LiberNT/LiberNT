/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _gcvt
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef char *(__cdecl *PFN_GCVT)(double, int, char *);

static PFN_GCVT p_gcvt;

typedef struct _GCVT_CASE {
    double Value;
    int Digits;
    const char *Expected;
} GCVT_CASE;

static const GCVT_CASE Cases[] =
{
    { 123.456, 6, "123.456" },
    { 123.456, 3, "123" },
    { 123.456, 2, "1.2e+002" },
    { 0.12345, 2, "0.12" },
    { 0.012345, 2, "1.2e-002" },
    { 0.0012345, 4, "1.234e-003" },
    { 123456.0, 3, "1.23e+005" },
    { 1.2345, 1, "1" },
    { 9.99, 2, "10." },
    { 0.999, 2, "1." },
    { 0.0, 1, "0." },
    { 0.0, 5, "0." },
    { -0.0, 3, "-0." },
    { -123.456, 4, "-123.5" },
    { -0.012345, 2, "-1.2e-002" },
    { 1.0e-20, 2, "1.e-020" },
    { 1.0e20, 2, "1.e+020" },
    { 1.7976931348623157e308, 3, "1.8e+308" },
    { 2.2250738585072014e-308, 3, "2.23e-308" },
    { 1.5, 0, "e+000" },
    { 999.5, 3, "1000" },
    { 0.09995, 3, "9.99e-002" },
    { 100.0, 3, "100" },
    { 12.3, 2, "12" },
    { 12.0, 2, "12" },
    { 10.0, 2, "10" },
    { 1.0, 1, "1" },
    { 1.0, 2, "1." },
    { 1.0, 3, "1." },
    { 1.2, 2, "1.2" },
    { 1.2, 3, "1.2" },
    { 123.0, 3, "123" },
    { 123.0, 4, "123." },
    { 123.0, 6, "123." },
    { 1000.0, 4, "1000" },
    { 1000.0, 3, "1.e+003" },
    { 99.9, 2, "100" },
    { 9.95, 2, "9.9" },
    { 0.9999, 3, "1." },
    { 0.9999, 2, "1." },
    { 0.009999, 2, "1.e-002" },
    { 100.0, 1, "1e+002" },
    { 0.1, 0, "0" },
    { 0.5, 0, "1" },
    { -0.5, 0, "-1" },
    { 9.0, 0, "e+001" },
    { 0.09, 0, "e-001" },
    { 0.0, 0, "0" },
    { -1.5, 0, "-e+000" },
    { 123.0, 0, "e+002" },
    { 0.012, 0, "e-002" },
    { 1.2345678901234567, 17, "1.2345678901234567" },
    { 1.2345678901234567, 30, "1.2345678901234567" },
    { 4.9406564584124654e-324, 2, "4.9e-324" },
};

START_TEST(_gcvt)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");

    p_gcvt = (PFN_GCVT)GetProcAddress(Msvcrt, "_gcvt");
    ok(p_gcvt != NULL, "_gcvt is not exported\n");
    if (!p_gcvt)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char Buffer[256];
        char *Result;

        memset(Buffer, 'X', sizeof(Buffer));
        errno = 0;
        Result = p_gcvt(Cases[i].Value, Cases[i].Digits, Buffer);
        trace("case %u result <%s> expected <%s>\n",
              i + 1, Result ? Buffer : "<null>", Cases[i].Expected);
        ok(Result == Buffer && strcmp(Buffer, Cases[i].Expected) == 0,
           "case %u result <%s>, expected <%s>\n",
           i + 1, Result ? Buffer : "<null>", Cases[i].Expected);
    }

    {
        char Buffer[256];
        char *Result;

        memset(Buffer, 'X', sizeof(Buffer));
        errno = 0;
        Result = p_gcvt(1.5, -1, Buffer);
        ok(Result == NULL && errno == ERANGE,
           "negative digits result %p errno %d\n", Result, errno);
    }
}
