/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ecvt
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef char *(__cdecl *PFN_ECVT)(double, int, int *, int *);

typedef struct _ECVT_CASE {
    double Value;
    int Digits;
    const char *Expected;
    int DecimalPoint;
    int Sign;
} ECVT_CASE;

static const ECVT_CASE Cases[] =
{
    { 0.0, 0, "", 0, 0 },
    { 0.0, 1, "0", 0, 0 },
    { -0.0, 2, "00", 0, 1 },
    { 1.0, 0, "", 1, 0 },
    { 1.0, 1, "1", 1, 0 },
    { 1.0, 5, "10000", 1, 0 },
    { -1.0, 3, "100", 1, 1 },
    { 1.5, 0, "", 1, 0 },
    { 1.5, 1, "2", 1, 0 },
    { 0.5, 0, "", 1, 0 },
    { 0.5, 1, "5", 0, 0 },
    { 123.456, 1, "1", 3, 0 },
    { 123.456, 4, "1235", 3, 0 },
    { 123.456, 8, "12345600", 3, 0 },
    { -123.456, 4, "1235", 3, 1 },
    { 9.99, 1, "1", 2, 0 },
    { 9.99, 2, "10", 2, 0 },
    { 9.99, 3, "999", 1, 0 },
    { 99.9, 2, "10", 3, 0 },
    { 999.5, 3, "100", 4, 0 },
    { 0.0012345, 2, "12", -2, 0 },
    { 1.0e-20, 2, "10", -19, 0 },
    { 1.0e20, 2, "10", 21, 0 },
    { 1.7976931348623157e308, 3, "180", 309, 0 },
    { 2.2250738585072014e-308, 3, "223", -307, 0 },
    { 4.9406564584124654e-324, 2, "49", -323, 0 },
    { 1.5, -1, "", 1, 0 },
    { 123.456, -2, "", 3, 0 },
    { 1.2345678901234567, 17, NULL, 1, 0 },
    { 1.2345678901234567, 30, NULL, 1, 0 },
    { 1.2345678901234567, 72, NULL, 1, 0 },
    { 1.2345678901234567, 100, NULL, 1, 0 },
    { 1.2345678901234567, 346, NULL, 1, 0 },
    { 1.2345678901234567, 347, NULL, 1, 0 },
    { 1.2345678901234567, 348, NULL, 1, 0 },
    { 1.2345678901234567, 400, NULL, 1, 0 },
    { -1.2345678901234567, 400, NULL, 1, 1 },
};

static void HighPrecisionExpected(char *Buffer, int Digits)
{
    int Length = Digits > 347 ? 347 : Digits;

    memcpy(Buffer, "12345678901234567", 17);
    if (Length > 17)
        memset(Buffer + 17, '0', Length - 17);
    Buffer[Length] = '\0';
}

START_TEST(_ecvt)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ECVT p_ecvt = (PFN_ECVT)GetProcAddress(Msvcrt, "_ecvt");

    ok(p_ecvt != NULL, "_ecvt is not exported\n");
    if (!p_ecvt)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char ExpectedBuffer[512];
        const char *Expected = Cases[i].Expected;
        int DecimalPoint = -999;
        int Sign = -999;
        char *Result;

        if (!Expected)
        {
            HighPrecisionExpected(ExpectedBuffer, Cases[i].Digits);
            Expected = ExpectedBuffer;
        }

        errno = 0;
        Result = p_ecvt(Cases[i].Value, Cases[i].Digits, &DecimalPoint, &Sign);
        ok(Result != NULL && strcmp(Result, Expected) == 0 &&
           DecimalPoint == Cases[i].DecimalPoint && Sign == Cases[i].Sign && errno == 0,
           "case %u result <%s> decpt %d sign %d errno %d, expected <%s> decpt %d sign %d\n",
           i + 1, Result ? Result : "<null>", DecimalPoint, Sign, errno,
           Expected, Cases[i].DecimalPoint, Cases[i].Sign);
    }
}
