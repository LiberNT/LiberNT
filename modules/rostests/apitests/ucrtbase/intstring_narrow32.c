/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for 32-bit narrow integer string conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define BUFFER_SIZE 80

typedef char *(__cdecl *PFN_ITOA)(int, char *, int);
typedef char *(__cdecl *PFN_LTOA)(long, char *, int);
typedef char *(__cdecl *PFN_ULTOA)(unsigned long, char *, int);

typedef struct
{
    int Value;
    int Radix;
    const char *Expected;
} INT_CASE;

typedef struct
{
    long Value;
    int Radix;
    const char *Expected;
} LONG_CASE;

typedef struct
{
    unsigned long Value;
    int Radix;
    const char *Expected;
} ULONG_CASE;

static const INT_CASE ItoaCases[] =
{
    { 0, 2, "0" },
    { 0, 10, "0" },
    { 12345678, 10, "12345678" },
    { 0x1234abcd, 16, "1234abcd" },
    { 35, 36, "z" },
    { -123, 10, "-123" },
    { -123, 16, "ffffff85" },
    { -2147483647 - 1, 10, "-2147483648" },
    { -2147483647 - 1, 16, "80000000" },
    { 5, 2, "101" }
};

static const LONG_CASE LtoaCases[] =
{
    { 0L, 10, "0" },
    { 152345671L, 36, "2ipao7" },
    { -2147483000L, 10, "-2147483000" },
    { -1L, 16, "ffffffff" },
    { -2147483647L - 1L, 10, "-2147483648" }
};

static const ULONG_CASE UltoaCases[] =
{
    { 0UL, 8, "0" },
    { 4000000000UL, 10, "4000000000" },
    { 0xffffffffUL, 16, "ffffffff" },
    { 0xffffffffUL, 36, "1z141z3" }
};

static void FillBuffer(char *Buffer)
{
    memset(Buffer, 0x55, BUFFER_SIZE);
}

static void CheckResult(const char *Name,
                        char *Result,
                        char *Buffer,
                        const char *Expected,
                        int Error)
{
    size_t Length = strlen(Expected);
    int TerminatorMatches = Buffer[Length] == 0;
    int StringMatches = TerminatorMatches && memcmp(Buffer, Expected, Length) == 0;

    ok(Result == Buffer && StringMatches && Error == 7 &&
       (unsigned char)Buffer[Length + 1] == 0x55,
       "%s: expected same/<%s>/7, got %s/<%.*s>/%d, tail %02x %02x\n",
       Name, Expected, Result == Buffer ? "same" : Result ? "other" : "null",
       (int)Length, Buffer, Error, (unsigned char)Buffer[Length],
       (unsigned char)Buffer[Length + 1]);
}

START_TEST(intstring_narrow32)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_ITOA Itoa;
    PFN_LTOA Ltoa;
    PFN_ULTOA Ultoa;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    Itoa = (PFN_ITOA)GetProcAddress(Ucrtbase, "_itoa");
    Ltoa = (PFN_LTOA)GetProcAddress(Ucrtbase, "_ltoa");
    Ultoa = (PFN_ULTOA)GetProcAddress(Ucrtbase, "_ultoa");
    ok(Itoa != NULL, "_itoa is not exported\n");
    ok(Ltoa != NULL, "_ltoa is not exported\n");
    ok(Ultoa != NULL, "_ultoa is not exported\n");
    if (Itoa == NULL || Ltoa == NULL || Ultoa == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(ItoaCases); ++Index)
    {
        char Buffer[BUFFER_SIZE];
        char *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Itoa(ItoaCases[Index].Value, Buffer, ItoaCases[Index].Radix);
        CheckResult("_itoa", Result, Buffer, ItoaCases[Index].Expected, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(LtoaCases); ++Index)
    {
        char Buffer[BUFFER_SIZE];
        char *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Ltoa(LtoaCases[Index].Value, Buffer, LtoaCases[Index].Radix);
        CheckResult("_ltoa", Result, Buffer, LtoaCases[Index].Expected, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(UltoaCases); ++Index)
    {
        char Buffer[BUFFER_SIZE];
        char *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Ultoa(UltoaCases[Index].Value, Buffer, UltoaCases[Index].Radix);
        CheckResult("_ultoa", Result, Buffer, UltoaCases[Index].Expected, errno);
    }
}
