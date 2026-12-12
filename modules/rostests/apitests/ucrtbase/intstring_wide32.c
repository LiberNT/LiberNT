/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for 32-bit wide integer string conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define BUFFER_SIZE 80

typedef wchar_t *(__cdecl *PFN_ITOW)(int, wchar_t *, int);
typedef wchar_t *(__cdecl *PFN_LTOW)(long, wchar_t *, int);
typedef wchar_t *(__cdecl *PFN_ULTOW)(unsigned long, wchar_t *, int);

typedef struct
{
    int Value;
    int Radix;
    const wchar_t *Expected;
} INT_CASE;

typedef struct
{
    long Value;
    int Radix;
    const wchar_t *Expected;
} LONG_CASE;

typedef struct
{
    unsigned long Value;
    int Radix;
    const wchar_t *Expected;
} ULONG_CASE;

static const INT_CASE ItowCases[] =
{
    { 0, 2, L"0" },
    { 12345678, 10, L"12345678" },
    { 35, 36, L"z" },
    { -123, 10, L"-123" },
    { -123, 16, L"ffffff85" },
    { -2147483647 - 1, 10, L"-2147483648" }
};

static const LONG_CASE LtowCases[] =
{
    { 152345671L, 36, L"2ipao7" },
    { -2147483000L, 10, L"-2147483000" },
    { -1L, 16, L"ffffffff" }
};

static const ULONG_CASE UltowCases[] =
{
    { 4000000000UL, 10, L"4000000000" },
    { 0xffffffffUL, 16, L"ffffffff" },
    { 0xffffffffUL, 36, L"1z141z3" }
};

static void FillBuffer(wchar_t *Buffer)
{
    memset(Buffer, 0x55, BUFFER_SIZE * sizeof(*Buffer));
}

static void CheckResult(const char *Name,
                        wchar_t *Result,
                        wchar_t *Buffer,
                        const wchar_t *Expected,
                        int Error)
{
    size_t Length = wcslen(Expected);
    int TerminatorMatches = Buffer[Length] == 0;
    int StringMatches = TerminatorMatches;
    size_t Index;

    if (TerminatorMatches)
    {
        for (Index = 0; Index < Length; ++Index)
        {
            if (Buffer[Index] != Expected[Index])
            {
                StringMatches = 0;
                break;
            }
        }
    }

    ok(Result == Buffer && StringMatches && Error == 7 &&
       (unsigned int)Buffer[Length + 1] == 0x5555,
       "%s: expected same wide result/7, got %s/%d, tail %04x %04x\n",
       Name, Result == Buffer ? "same" : Result ? "other" : "null", Error,
       (unsigned int)Buffer[Length], (unsigned int)Buffer[Length + 1]);
}

START_TEST(intstring_wide32)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_ITOW Itow;
    PFN_LTOW Ltow;
    PFN_ULTOW Ultow;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Itow = (PFN_ITOW)GetProcAddress(Ucrtbase, "_itow");
    Ltow = (PFN_LTOW)GetProcAddress(Ucrtbase, "_ltow");
    Ultow = (PFN_ULTOW)GetProcAddress(Ucrtbase, "_ultow");
    ok(Itow != NULL, "_itow is not exported\n");
    ok(Ltow != NULL, "_ltow is not exported\n");
    ok(Ultow != NULL, "_ultow is not exported\n");
    if (Itow == NULL || Ltow == NULL || Ultow == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(ItowCases); ++Index)
    {
        wchar_t Buffer[BUFFER_SIZE];
        wchar_t *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Itow(ItowCases[Index].Value, Buffer, ItowCases[Index].Radix);
        CheckResult("_itow", Result, Buffer, ItowCases[Index].Expected, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(LtowCases); ++Index)
    {
        wchar_t Buffer[BUFFER_SIZE];
        wchar_t *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Ltow(LtowCases[Index].Value, Buffer, LtowCases[Index].Radix);
        CheckResult("_ltow", Result, Buffer, LtowCases[Index].Expected, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(UltowCases); ++Index)
    {
        wchar_t Buffer[BUFFER_SIZE];
        wchar_t *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Ultow(UltowCases[Index].Value, Buffer, UltowCases[Index].Radix);
        CheckResult("_ultow", Result, Buffer, UltowCases[Index].Expected, errno);
    }
}
