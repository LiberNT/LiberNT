/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for ucrtbase _gcvt
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

typedef char *(__cdecl *PFN_GCVT)(double, int, char *);

static PFN_GCVT p_gcvt;

static char *SaveNumericLocale(void)
{
    const char *Current = setlocale(LC_NUMERIC, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static int RestoreNumericLocale(const char *Saved)
{
    return setlocale(LC_NUMERIC, Saved) != NULL;
}

static void CopyBounded(const char *Input, char *Output, size_t OutputSize)
{
    size_t i;

    if (!OutputSize)
        return;
    for (i = 0; i + 1 < OutputSize; ++i)
    {
        Output[i] = Input[i];
        if (!Input[i])
        {
            ++i;
            break;
        }
    }
    Output[i < OutputSize ? i : OutputSize - 1] = '\0';
}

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
    { 4.9406564584124654e-324, 2, "4.9e-324" },
};

START_TEST(fltcvt_gcvt)
{
    HMODULE Msvcrt = GetModuleHandleA("ucrtbase.dll");
    char *SavedLocale = SaveNumericLocale();
    int NumericLocaleSet = 0;

    p_gcvt = (PFN_GCVT)GetProcAddress(Msvcrt, "_gcvt");
    ok(p_gcvt != NULL, "_gcvt is not exported\n");
    ok(SavedLocale != NULL, "failed to save the incoming LC_NUMERIC locale\n");
    if (SavedLocale)
    {
        NumericLocaleSet = setlocale(LC_NUMERIC, "C") != NULL;
        ok(NumericLocaleSet, "C numeric locale selection failed\n");
    }
    if (p_gcvt && SavedLocale && NumericLocaleSet)
    {
        for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
        {
            char Buffer[256];
            char Display[32];
            char *Result;
            size_t ExpectedLength = strlen(Cases[i].Expected);
            int Terminated;

            memset(Buffer, 'X', sizeof(Buffer));
            errno = 0;
            Result = p_gcvt(Cases[i].Value, Cases[i].Digits, Buffer);
            CopyBounded(Buffer, Display, sizeof(Display));
            Terminated = Result == Buffer && Buffer[ExpectedLength] == '\0';
            ok(Result == Buffer, "case %u returned %p, expected %p\n",
               i + 1, Result, Buffer);
            ok(Terminated, "case %u result terminator missing at length %u\n",
               i + 1, (unsigned int)ExpectedLength);
            if (Terminated)
            {
                ok(strcmp(Buffer, Cases[i].Expected) == 0,
                   "case %u result <%s>, expected <%s>\n",
                   i + 1, Display, Cases[i].Expected);
            }
            else
            {
                trace("case %u unterminated result prefix <%s>\n", i + 1, Display);
            }
        }
    }
    if (SavedLocale)
    {
        ok(RestoreNumericLocale(SavedLocale), "incoming LC_NUMERIC locale restoration failed\n");
        free(SavedLocale);
    }
}
