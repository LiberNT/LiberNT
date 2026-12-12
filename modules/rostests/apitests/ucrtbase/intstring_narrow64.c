/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for 64-bit narrow integer string conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define BUFFER_SIZE 80

typedef char *(__cdecl *PFN_I64TOA)(long long, char *, int);
typedef char *(__cdecl *PFN_UI64TOA)(unsigned long long, char *, int);

typedef struct
{
    long long Value;
    int Radix;
    const char *Expected;
} I64_CASE;

typedef struct
{
    unsigned long long Value;
    int Radix;
    const char *Expected;
} UI64_CASE;

static const I64_CASE I64toaCases[] =
{
    { 0LL, 10, "0" },
    { 9223372036854775807LL, 36, "1y2p0ij32e8e7" },
    { -123456789012345LL, 10, "-123456789012345" },
    { -1LL, 16, "ffffffffffffffff" },
    { -9223372036854775807LL - 1LL, 10, "-9223372036854775808" },
    { -9223372036854775807LL - 1LL, 2, "1000000000000000000000000000000000000000000000000000000000000000" }
};

static const UI64_CASE Ui64toaCases[] =
{
    { 0ULL, 10, "0" },
    { 1234567890123456789ULL, 36, "9do1sj396nf9" },
    { 18446744073709551615ULL, 10, "18446744073709551615" },
    { 18446744073709551615ULL, 16, "ffffffffffffffff" },
    { 18446744073709551615ULL, 36, "3w5e11264sgsf" }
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

START_TEST(intstring_narrow64)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_I64TOA I64toa;
    PFN_UI64TOA Ui64toa;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    I64toa = (PFN_I64TOA)GetProcAddress(Ucrtbase, "_i64toa");
    Ui64toa = (PFN_UI64TOA)GetProcAddress(Ucrtbase, "_ui64toa");
    ok(I64toa != NULL, "_i64toa is not exported\n");
    ok(Ui64toa != NULL, "_ui64toa is not exported\n");
    if (I64toa == NULL || Ui64toa == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(I64toaCases); ++Index)
    {
        char Buffer[BUFFER_SIZE];
        char *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = I64toa(I64toaCases[Index].Value, Buffer, I64toaCases[Index].Radix);
        CheckResult("_i64toa", Result, Buffer, I64toaCases[Index].Expected, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(Ui64toaCases); ++Index)
    {
        char Buffer[BUFFER_SIZE];
        char *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Ui64toa(Ui64toaCases[Index].Value, Buffer, Ui64toaCases[Index].Radix);
        CheckResult("_ui64toa", Result, Buffer, Ui64toaCases[Index].Expected, errno);
    }
}
