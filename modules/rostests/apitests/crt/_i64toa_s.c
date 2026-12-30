/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _i64toa_s and _i64tow_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef int (__cdecl *PFN_I64TOA_S)(__int64, char *, size_t, int);
typedef int (__cdecl *PFN_I64TOW_S)(__int64, wchar_t *, size_t, int);

typedef struct _I64TOA_S_CASE {
    __int64 Value;
    int Radix;
    size_t ExactSize;
    const char *ExpectedNarrow;
    const wchar_t *ExpectedWide;
} I64TOA_S_CASE;

static const I64TOA_S_CASE Cases[] =
{
    { 0, 10, 2, "0", L"0" },
    { 123, 10, 4, "123", L"123" },
    { -123, 10, 5, "-123", L"-123" },
    { 9223372036854775807LL, 10, 20, "9223372036854775807", L"9223372036854775807" },
    { -9223372036854775807LL - 1LL, 10, 21, "-9223372036854775808", L"-9223372036854775808" },
    { 255, 16, 3, "ff", L"ff" },
    { -1, 16, 17, "ffffffffffffffff", L"ffffffffffffffff" },
    { -9223372036854775807LL - 1LL, 16, 17, "8000000000000000", L"8000000000000000" },
    { 5, 2, 4, "101", L"101" },
    { -1, 2, 65, "1111111111111111111111111111111111111111111111111111111111111111", L"1111111111111111111111111111111111111111111111111111111111111111" },
    { 35, 36, 2, "z", L"z" },
    { 123, 7, 4, "234", L"234" },
};

START_TEST(_i64toa_s)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_I64TOA_S p_i64toa_s = (PFN_I64TOA_S)GetProcAddress(Msvcrt, "_i64toa_s");
    PFN_I64TOW_S p_i64tow_s = (PFN_I64TOW_S)GetProcAddress(Msvcrt, "_i64tow_s");

    ok(p_i64toa_s != NULL, "_i64toa_s is not exported\n");
    ok(p_i64tow_s != NULL, "_i64tow_s is not exported\n");
    if (!p_i64toa_s || !p_i64tow_s)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char Narrow[80];
        wchar_t Wide[80];
        int NarrowStatus;
        int WideStatus;

        memset(Narrow, 'X', sizeof(Narrow));
        memset(Wide, 'X', sizeof(Wide));
        NarrowStatus = p_i64toa_s(Cases[i].Value, Narrow, Cases[i].ExactSize, Cases[i].Radix);
        WideStatus = p_i64tow_s(Cases[i].Value, Wide, Cases[i].ExactSize, Cases[i].Radix);

        ok(NarrowStatus == 0, "case %u _i64toa_s status %d\n", i + 1, NarrowStatus);
        ok(strcmp(Narrow, Cases[i].ExpectedNarrow) == 0,
           "case %u _i64toa_s produced %s, expected %s\n",
           i + 1, Narrow, Cases[i].ExpectedNarrow);
        ok(WideStatus == 0, "case %u _i64tow_s status %d\n", i + 1, WideStatus);
        ok(wcscmp(Wide, Cases[i].ExpectedWide) == 0,
           "case %u _i64tow_s mismatch for radix %d\n", i + 1, Cases[i].Radix);
    }

    {
        char Narrow[8] = { '1', '2', '3', '4', '5', '6', '7', '8' };
        wchar_t Wide[8] = { L'1', L'2', L'3', L'4', L'5', L'6', L'7', L'8' };

        ok(p_i64toa_s(7, Narrow, sizeof(Narrow), 10) == 0, "large narrow status mismatch\n");
        ok(strcmp(Narrow, "7") == 0 && Narrow[2] == '3' && Narrow[7] == '8',
           "large narrow output or tail mismatch: <%s> tail %c %c\n", Narrow, Narrow[2], Narrow[7]);
        ok(p_i64tow_s(7, Wide, ARRAY_SIZE(Wide), 10) == 0, "large wide status mismatch\n");
        ok(wcscmp(Wide, L"7") == 0 && Wide[2] == L'3' && Wide[7] == L'8',
           "large wide output or tail mismatch\n");
    }

    *_errno() = 0;
    ok(p_i64toa_s(123, NULL, 10, 10) == EINVAL, "null narrow status mismatch\n");
    ok(*_errno() == EINVAL, "null narrow errno %d\n", *_errno());
    *_errno() = 0;
    ok(p_i64tow_s(123, NULL, 10, 10) == EINVAL, "null wide status mismatch\n");
    ok(*_errno() == EINVAL, "null wide errno %d\n", *_errno());

    {
        char Narrow[2] = { 'x', 'y' };
        wchar_t Wide[2] = { L'x', L'y' };

        *_errno() = 0;
        ok(p_i64toa_s(123, Narrow, 0, 10) == EINVAL, "zero-size narrow status mismatch\n");
        ok(*_errno() == EINVAL && Narrow[0] == 'x' && Narrow[1] == 'y',
           "zero-size narrow errno/output mismatch: %d %c %c\n", *_errno(), Narrow[0], Narrow[1]);
        *_errno() = 0;
        ok(p_i64tow_s(123, Wide, 0, 10) == EINVAL, "zero-size wide status mismatch\n");
        ok(*_errno() == EINVAL && Wide[0] == L'x' && Wide[1] == L'y',
           "zero-size wide errno/output mismatch: %d\n", *_errno());
    }

    {
        char Narrow[8];
        wchar_t Wide[8];

        memset(Narrow, 'x', sizeof(Narrow));
        memset(Wide, 'x', sizeof(Wide));
        *_errno() = 0;
        ok(p_i64toa_s(123, Narrow, 3, 10) == ERANGE, "short narrow status mismatch\n");
        ok(*_errno() == ERANGE && Narrow[0] == '\0',
           "short narrow errno/output mismatch: %d %02x\n", *_errno(), (unsigned char)Narrow[0]);
        *_errno() = 0;
        ok(p_i64tow_s(123, Wide, 3, 10) == ERANGE, "short wide status mismatch\n");
        ok(*_errno() == ERANGE && Wide[0] == L'\0',
           "short wide errno/output mismatch: %d %04x\n", *_errno(), Wide[0]);
    }

    {
        char Narrow[8];
        wchar_t Wide[8];

        memset(Narrow, 'x', sizeof(Narrow));
        memset(Wide, 'x', sizeof(Wide));
        *_errno() = 0;
        ok(p_i64toa_s(123, Narrow, sizeof(Narrow), 1) == EINVAL, "radix narrow status mismatch\n");
        ok(*_errno() == EINVAL && Narrow[0] == '\0',
           "radix narrow errno/output mismatch: %d %02x\n", *_errno(), (unsigned char)Narrow[0]);
        *_errno() = 0;
        ok(p_i64tow_s(123, Wide, ARRAY_SIZE(Wide), 37) == EINVAL, "radix wide status mismatch\n");
        ok(*_errno() == EINVAL && Wide[0] == L'\0',
           "radix wide errno/output mismatch: %d %04x\n", *_errno(), Wide[0]);
    }
}
