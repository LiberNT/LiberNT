/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for 64-bit wide integer string conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define BUFFER_SIZE 80

typedef wchar_t *(__cdecl *PFN_I64TOW)(long long, wchar_t *, int);
typedef wchar_t *(__cdecl *PFN_UI64TOW)(unsigned long long, wchar_t *, int);

typedef struct
{
    long long Value;
    int Radix;
    const wchar_t *Expected;
} I64_CASE;

typedef struct
{
    unsigned long long Value;
    int Radix;
    const wchar_t *Expected;
} UI64_CASE;

static const I64_CASE I64towCases[] =
{
    { 9223372036854775807LL, 36, L"1y2p0ij32e8e7" },
    { -123456789012345LL, 10, L"-123456789012345" },
    { -1LL, 16, L"ffffffffffffffff" },
    { -9223372036854775807LL - 1LL, 10, L"-9223372036854775808" }
};

static const UI64_CASE Ui64towCases[] =
{
    { 1234567890123456789ULL, 36, L"9do1sj396nf9" },
    { 18446744073709551615ULL, 10, L"18446744073709551615" },
    { 18446744073709551615ULL, 16, L"ffffffffffffffff" },
    { 18446744073709551615ULL, 36, L"3w5e11264sgsf" }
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

START_TEST(intstring_wide64)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_I64TOW I64tow;
    PFN_UI64TOW Ui64tow;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    I64tow = (PFN_I64TOW)GetProcAddress(Ucrtbase, "_i64tow");
    Ui64tow = (PFN_UI64TOW)GetProcAddress(Ucrtbase, "_ui64tow");
    ok(I64tow != NULL, "_i64tow is not exported\n");
    ok(Ui64tow != NULL, "_ui64tow is not exported\n");
    if (I64tow == NULL || Ui64tow == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(I64towCases); ++Index)
    {
        wchar_t Buffer[BUFFER_SIZE];
        wchar_t *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = I64tow(I64towCases[Index].Value, Buffer, I64towCases[Index].Radix);
        CheckResult("_i64tow", Result, Buffer, I64towCases[Index].Expected, errno);
    }

    for (Index = 0; Index < ARRAYSIZE(Ui64towCases); ++Index)
    {
        wchar_t Buffer[BUFFER_SIZE];
        wchar_t *Result;

        FillBuffer(Buffer);
        errno = 7;
        Result = Ui64tow(Ui64towCases[Index].Value, Buffer, Ui64towCases[Index].Radix);
        CheckResult("_ui64tow", Result, Buffer, Ui64towCases[Index].Expected, errno);
    }
}
