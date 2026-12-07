/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _ultoa_s and _ultow_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <wchar.h>

typedef int (__cdecl *PFN_ULTOA_S)(unsigned long, char *, size_t, int);
typedef int (__cdecl *PFN_ULTOW_S)(unsigned long, wchar_t *, size_t, int);

typedef struct _ULTOA_S_CASE {
    unsigned long Value;
    int Radix;
    size_t ExactSize;
    const char *ExpectedNarrow;
    const wchar_t *ExpectedWide;
} ULTOA_S_CASE;

static const ULTOA_S_CASE Cases[] =
{
    { 0, 10, 2, "0", L"0" },
    { 123, 10, 4, "123", L"123" },
    { 2147483647UL, 10, 11, "2147483647", L"2147483647" },
    { 4294967295UL, 10, 11, "4294967295", L"4294967295" },
    { 255, 16, 3, "ff", L"ff" },
    { 4294967295UL, 16, 9, "ffffffff", L"ffffffff" },
    { 5, 2, 4, "101", L"101" },
    { 4294967295UL, 2, 33, "11111111111111111111111111111111", L"11111111111111111111111111111111" },
    { 35, 36, 2, "z", L"z" },
    { 36, 36, 3, "10", L"10" },
    { 123, 7, 4, "234", L"234" },
};

START_TEST(_ultoa_s)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_ULTOA_S p_ultoa_s = (PFN_ULTOA_S)GetProcAddress(Msvcrt, "_ultoa_s");
    PFN_ULTOW_S p_ultow_s = (PFN_ULTOW_S)GetProcAddress(Msvcrt, "_ultow_s");

    ok(p_ultoa_s != NULL, "_ultoa_s is not exported\n");
    ok(p_ultow_s != NULL, "_ultow_s is not exported\n");
    if (!p_ultoa_s || !p_ultow_s)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(Cases); i++)
    {
        char Narrow[80];
        wchar_t Wide[80];
        int NarrowStatus;
        int WideStatus;

        memset(Narrow, 'X', sizeof(Narrow));
        memset(Wide, 'X', sizeof(Wide));
        NarrowStatus = p_ultoa_s(Cases[i].Value, Narrow, Cases[i].ExactSize, Cases[i].Radix);
        WideStatus = p_ultow_s(Cases[i].Value, Wide, Cases[i].ExactSize, Cases[i].Radix);

        ok(NarrowStatus == 0, "case %u _ultoa_s status %d\n", i + 1, NarrowStatus);
        ok(strcmp(Narrow, Cases[i].ExpectedNarrow) == 0,
           "case %u _ultoa_s produced %s, expected %s\n",
           i + 1, Narrow, Cases[i].ExpectedNarrow);
        ok(WideStatus == 0, "case %u _ultow_s status %d\n", i + 1, WideStatus);
        ok(wcscmp(Wide, Cases[i].ExpectedWide) == 0,
           "case %u _ultow_s mismatch for value %lu radix %d\n",
           i + 1, Cases[i].Value, Cases[i].Radix);
    }

    {
        char Narrow[8] = { '1', '2', '3', '4', '5', '6', '7', '8' };
        wchar_t Wide[8] = { L'1', L'2', L'3', L'4', L'5', L'6', L'7', L'8' };

        ok(p_ultoa_s(7, Narrow, sizeof(Narrow), 10) == 0, "large narrow status mismatch\n");
        ok(strcmp(Narrow, "7") == 0 && Narrow[2] == '3' && Narrow[7] == '8',
           "large narrow output or tail mismatch: <%s> tail %c %c\n", Narrow, Narrow[2], Narrow[7]);
        ok(p_ultow_s(7, Wide, ARRAY_SIZE(Wide), 10) == 0, "large wide status mismatch\n");
        ok(wcscmp(Wide, L"7") == 0 && Wide[2] == L'3' && Wide[7] == L'8',
           "large wide output or tail mismatch\n");
    }

    *_errno() = 0;
    ok(p_ultoa_s(123, NULL, 10, 10) == EINVAL, "null narrow status mismatch\n");
    ok(*_errno() == EINVAL, "null narrow errno %d\n", *_errno());
    *_errno() = 0;
    ok(p_ultow_s(123, NULL, 10, 10) == EINVAL, "null wide status mismatch\n");
    ok(*_errno() == EINVAL, "null wide errno %d\n", *_errno());

    {
        char Narrow[2] = { 'x', 'y' };
        wchar_t Wide[2] = { L'x', L'y' };

        *_errno() = 0;
        ok(p_ultoa_s(123, Narrow, 0, 10) == EINVAL, "zero-size narrow status mismatch\n");
        ok(*_errno() == EINVAL && Narrow[0] == 'x' && Narrow[1] == 'y',
           "zero-size narrow errno/output mismatch: %d %c %c\n", *_errno(), Narrow[0], Narrow[1]);
        *_errno() = 0;
        ok(p_ultow_s(123, Wide, 0, 10) == EINVAL, "zero-size wide status mismatch\n");
        ok(*_errno() == EINVAL && Wide[0] == L'x' && Wide[1] == L'y',
           "zero-size wide errno/output mismatch: %d\n", *_errno());
    }

    {
        char Narrow[8];
        wchar_t Wide[8];

        memset(Narrow, 'x', sizeof(Narrow));
        memset(Wide, 'x', sizeof(Wide));
        *_errno() = 0;
        ok(p_ultoa_s(123, Narrow, 3, 10) == ERANGE, "short narrow status mismatch\n");
        ok(*_errno() == ERANGE && Narrow[0] == '\0',
           "short narrow errno/output mismatch: %d %02x\n", *_errno(), (unsigned char)Narrow[0]);
        *_errno() = 0;
        ok(p_ultow_s(123, Wide, 3, 10) == ERANGE, "short wide status mismatch\n");
        ok(*_errno() == ERANGE && Wide[0] == L'\0',
           "short wide errno/output mismatch: %d %04x\n", *_errno(), Wide[0]);
    }

    {
        char Narrow[8];
        wchar_t Wide[8];

        memset(Narrow, 'x', sizeof(Narrow));
        memset(Wide, 'x', sizeof(Wide));
        *_errno() = 0;
        ok(p_ultoa_s(123, Narrow, sizeof(Narrow), 1) == EINVAL, "radix narrow status mismatch\n");
        ok(*_errno() == EINVAL && Narrow[0] == '\0',
           "radix narrow errno/output mismatch: %d %02x\n", *_errno(), (unsigned char)Narrow[0]);
        *_errno() = 0;
        ok(p_ultow_s(123, Wide, ARRAY_SIZE(Wide), 37) == EINVAL, "radix wide status mismatch\n");
        ok(*_errno() == EINVAL && Wide[0] == L'\0',
           "radix wide errno/output mismatch: %d %04x\n", *_errno(), Wide[0]);
    }
}
