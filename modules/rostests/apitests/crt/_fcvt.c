/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _fcvt
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef char *(__cdecl *PFN_FCVT)(double, int, int *, int *);

typedef struct _FCVT_CASE {
    double Value;
    int Digits;
    const char *Expected;
    const char *Prefix;
    int ExpectedLength;
    int DecimalPoint;
    int Sign;
} FCVT_CASE;

static const FCVT_CASE Cases[] =
{
    { 0.0, 0, "", NULL, 0, 0, 0 },
    { 0.0, 1, "0", NULL, 0, 0, 0 },
    { -0.0, 2, "00", NULL, 0, 0, 1 },
    { 1.0, 0, "1", NULL, 0, 1, 0 },
    { 1.0, 1, "10", NULL, 0, 1, 0 },
    { 1.0, 5, "100000", NULL, 0, 1, 0 },
    { -1.0, 3, "1000", NULL, 0, 1, 1 },
    { 1.5, 0, "2", NULL, 0, 1, 0 },
    { 1.5, 1, "15", NULL, 0, 1, 0 },
    { 0.5, 0, "1", NULL, 0, 1, 0 },
    { 0.5, 1, "5", NULL, 0, 0, 0 },
    { 0.4, 0, "", NULL, 0, 0, 0 },
    { 123.456, 0, "123", NULL, 0, 3, 0 },
    { 123.456, 1, "1235", NULL, 0, 3, 0 },
    { 123.456, 2, "12346", NULL, 0, 3, 0 },
    { 123.456, 3, "123456", NULL, 0, 3, 0 },
    { 123.456, 8, "12345600000", NULL, 0, 3, 0 },
    { -123.456, 2, "12346", NULL, 0, 3, 1 },
    { 9.99, 0, "10", NULL, 0, 2, 0 },
    { 9.99, 1, "100", NULL, 0, 2, 0 },
    { 99.9, 0, "100", NULL, 0, 3, 0 },
    { 999.5, 0, "1000", NULL, 0, 4, 0 },
    { 0.0012345, 2, "", NULL, 0, -2, 0 },
    { 0.0012345, 4, "12", NULL, 0, -2, 0 },
    { 0.0012345, 6, "1234", NULL, 0, -2, 0 },
    { 1.0e-20, 2, "", NULL, 0, -20, 0 },
    { 1.0e-20, 20, "1", NULL, 0, -19, 0 },
    { 1.0e-20, 22, "100", NULL, 0, -19, 0 },
    { 1.0e20, 0, NULL, "1", 21, 21, 0 },
    { 1.0e20, 2, NULL, "1", 23, 21, 0 },
    { 2.2250738585072014e-308, 3, "", NULL, 0, -307, 0 },
    { 4.9406564584124654e-324, 2, "", NULL, 0, -323, 0 },
    { 1.5, -1, "", NULL, 0, 1, 0 },
    { 15.0, -1, "2", NULL, 0, 2, 0 },
    { 123.456, -2, "1", NULL, 0, 3, 0 },
    { 150.0, -2, "2", NULL, 0, 3, 0 },
    { 149.0, -2, "1", NULL, 0, 3, 0 },
    { 5.0, -1, "1", NULL, 0, 2, 0 },
    { 25.0, -1, "3", NULL, 0, 2, 0 },
    { 35.0, -1, "4", NULL, 0, 2, 0 },
    { 45.0, -1, "5", NULL, 0, 2, 0 },
    { 50.0, -1, "5", NULL, 0, 2, 0 },
    { 499.0, -2, "5", NULL, 0, 3, 0 },
    { 449.0, -2, "4", NULL, 0, 3, 0 },
    { 450.0, -2, "5", NULL, 0, 3, 0 },
    { 500.0, -2, "5", NULL, 0, 3, 0 },
    { 0.004, 2, "", NULL, 0, -2, 0 },
    { 0.005, 2, "1", NULL, 0, -1, 0 },
    { 0.015, 2, "1", NULL, 0, -1, 0 },
    { 0.025, 2, "3", NULL, 0, -1, 0 },
    { 2.5, 0, "3", NULL, 0, 1, 0 },
    { 3.5, 0, "4", NULL, 0, 1, 0 },
    { 4.5, 0, "5", NULL, 0, 1, 0 },
    { -0.5, 0, "1", NULL, 0, 1, 1 },
    { -2.5, 0, "3", NULL, 0, 1, 1 },
    { 1.7976931348623157e308, 0, NULL, "17976931348623157", 309, 309, 0 },
    { 1.7976931348623157e308, 2, NULL, "17976931348623157", 311, 309, 0 },
    { 1.7976931348623157e308, 100, NULL, "17976931348623157", 347, 309, 0 },
    { 1.0e300, 100, NULL, "10000000000000001", 347, 301, 0 },
    { 1.0e-300, 350, NULL, "1", 51, -299, 0 },
    { 1.0e-300, 400, NULL, "1", 101, -299, 0 },
    { 1.2345678901234567, 17, NULL, "12345678901234567", 18, 1, 0 },
    { 1.2345678901234567, 30, NULL, "12345678901234567", 31, 1, 0 },
    { 1.2345678901234567, 72, NULL, "12345678901234567", 73, 1, 0 },
    { 1.2345678901234567, 100, NULL, "12345678901234567", 101, 1, 0 },
    { 1.2345678901234567, 346, NULL, "12345678901234567", 347, 1, 0 },
    { 1.2345678901234567, 347, NULL, "12345678901234567", 347, 1, 0 },
    { 1.2345678901234567, 348, NULL, "12345678901234567", 347, 1, 0 },
    { 1.2345678901234567, 400, NULL, "12345678901234567", 347, 1, 0 },
    { 1.2345678901234567, 1000, NULL, "12345678901234567", 347, 1, 0 },
    { -1.2345678901234567, 400, NULL, "12345678901234567", 347, 1, 1 },
    { 123456789012345.67, 17, NULL, "12345678901234567", 32, 15, 0 },
    { 123456789012345.67, 100, NULL, "12345678901234567", 115, 15, 0 },
};

static void PaddedExpected(char *Buffer, const char *Prefix, int Length)
{
    int PrefixLength = strlen(Prefix);

    memcpy(Buffer, Prefix, PrefixLength);
    memset(Buffer + PrefixLength, '0', Length - PrefixLength);
    Buffer[Length] = '\0';
}

static double DoubleFromBits(unsigned long long Bits)
{
    double Value;

    memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

static void CheckFcvt(PFN_FCVT p_fcvt, unsigned int CaseNumber, double Value, int Digits,
                      const char *Expected, int ExpectedDecimalPoint, int ExpectedSign)
{
    int DecimalPoint = -999;
    int Sign = -999;
    char *Result;

    errno = 0;
    Result = p_fcvt(Value, Digits, &DecimalPoint, &Sign);
    ok(Result != NULL && strcmp(Result, Expected) == 0 &&
       DecimalPoint == ExpectedDecimalPoint && Sign == ExpectedSign && errno == 0,
       "case %u result <%s> decpt %d sign %d errno %d, expected <%s> decpt %d sign %d\n",
       CaseNumber, Result ? Result : "<null>", DecimalPoint, Sign, errno,
       Expected, ExpectedDecimalPoint, ExpectedSign);
}

START_TEST(_fcvt)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_FCVT p_fcvt = (PFN_FCVT)GetProcAddress(Msvcrt, "_fcvt");

    ok(p_fcvt != NULL, "_fcvt is not exported\n");
    if (!p_fcvt)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char ExpectedBuffer[512];
        const char *Expected = Cases[i].Expected;

        if (!Expected)
        {
            PaddedExpected(ExpectedBuffer, Cases[i].Prefix, Cases[i].ExpectedLength);
            Expected = ExpectedBuffer;
        }

        CheckFcvt(p_fcvt, i + 1, Cases[i].Value, Cases[i].Digits, Expected,
                  Cases[i].DecimalPoint, Cases[i].Sign);
    }

    CheckFcvt(p_fcvt, ARRAY_SIZE(Cases) + 1, DoubleFromBits(0x7ff0000000000000ULL),
              2, "1#J", 1, 0);
    CheckFcvt(p_fcvt, ARRAY_SIZE(Cases) + 2, DoubleFromBits(0x7ff8000000000000ULL),
              2, "1#R", 1, 0);
    CheckFcvt(p_fcvt, ARRAY_SIZE(Cases) + 3, DoubleFromBits(0xfff0000000000000ULL),
              2, "1#J", 1, 1);
}
