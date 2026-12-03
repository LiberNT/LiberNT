/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tests for _strtoi64 and _strtoui64
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

typedef __int64 (__cdecl *PFN_STRTOI64)(const char *, char **, int);
typedef unsigned __int64 (__cdecl *PFN_STRTOUI64)(const char *, char **, int);

typedef struct _STRTOI64_CASE {
    const char *Input;
    int Base;
    __int64 Expected;
    size_t EndOffset;
    int Errno;
} STRTOI64_CASE;

typedef struct _STRTOUI64_CASE {
    const char *Input;
    int Base;
    unsigned __int64 Expected;
    size_t EndOffset;
    int Errno;
} STRTOUI64_CASE;

static const STRTOI64_CASE SignedCases[] =
{
    { "", 10, 0, 0, 0 },
    { "abc", 10, 0, 0, 0 },
    { " \t\r\n42", 10, 42, 6, 0 },
    { "+42", 10, 42, 3, 0 },
    { "-42", 10, -42, 3, 0 },
    { "42abc", 10, 42, 2, 0 },
    { "010", 0, 8, 3, 0 },
    { "08", 0, 0, 1, 0 },
    { "0x10", 0, 16, 4, 0 },
    { "0Xff", 0, 255, 4, 0 },
    { "-0x10", 0, -16, 5, 0 },
    { "0x", 0, 0, 0, 0 },
    { "0xg", 0, 0, 0, 0 },
    { "ff", 16, 255, 2, 0 },
    { "0xff", 16, 255, 4, 0 },
    { "102", 2, 2, 2, 0 },
    { "zZ", 36, 1295, 2, 0 },
    { "9223372036854775807", 10, 9223372036854775807i64, 19, 0 },
    { "9223372036854775808", 10, 9223372036854775807i64, 19, ERANGE },
    { "92233720368547758070", 10, 9223372036854775807i64, 20, ERANGE },
    { "-9223372036854775808", 10, (-9223372036854775807i64 - 1), 20, 0 },
    { "-9223372036854775809", 10, (-9223372036854775807i64 - 1), 20, ERANGE },
    { "9223372036854775808x", 10, 9223372036854775807i64, 19, ERANGE },
    { "+", 10, 0, 0, 0 },
    { "-", 10, 0, 0, 0 },
    { "--1", 10, 0, 0, 0 },
    { "0b101", 0, 0, 1, 0 },
};

static const STRTOUI64_CASE UnsignedCases[] =
{
    { "", 10, 0, 0, 0 },
    { "abc", 10, 0, 0, 0 },
    { " \t\r\n42", 10, 42, 6, 0 },
    { "+42", 10, 42, 3, 0 },
    { "-42", 10, (unsigned __int64)-42, 3, 0 },
    { "42abc", 10, 42, 2, 0 },
    { "010", 0, 8, 3, 0 },
    { "08", 0, 0, 1, 0 },
    { "0x10", 0, 16, 4, 0 },
    { "0Xff", 0, 255, 4, 0 },
    { "-0x10", 0, (unsigned __int64)-16, 5, 0 },
    { "0x", 0, 0, 0, 0 },
    { "0xg", 0, 0, 0, 0 },
    { "ff", 16, 255, 2, 0 },
    { "0xff", 16, 255, 4, 0 },
    { "102", 2, 2, 2, 0 },
    { "zZ", 36, 1295, 2, 0 },
    { "18446744073709551615", 10, (unsigned __int64)-1, 20, 0 },
    { "18446744073709551616", 10, (unsigned __int64)-1, 20, ERANGE },
    { "184467440737095516160", 10, (unsigned __int64)-1, 21, ERANGE },
    { "-1", 10, (unsigned __int64)-1, 2, 0 },
    { "-18446744073709551615", 10, 1, 21, 0 },
    { "-18446744073709551616", 10, 1, 21, ERANGE },
    { "-18446744073709551617", 10, 1, 21, ERANGE },
    { "18446744073709551616x", 10, (unsigned __int64)-1, 20, ERANGE },
    { "+", 10, 0, 0, 0 },
    { "-", 10, 0, 0, 0 },
    { "--1", 10, 0, 0, 0 },
    { "0b101", 0, 0, 1, 0 },
};

START_TEST(_strtoi64)
{
    HMODULE Msvcrt = GetModuleHandleA("msvcrt.dll");
    PFN_STRTOI64 p_strtoi64 = (PFN_STRTOI64)GetProcAddress(Msvcrt, "_strtoi64");
    PFN_STRTOUI64 p_strtoui64 = (PFN_STRTOUI64)GetProcAddress(Msvcrt, "_strtoui64");

    ok(p_strtoi64 != NULL, "_strtoi64 is not exported\n");
    ok(p_strtoui64 != NULL, "_strtoui64 is not exported\n");
    if (!p_strtoi64 || !p_strtoui64)
        return;

    for (unsigned int i = 0; i < ARRAY_SIZE(SignedCases); i++)
    {
        char *End = NULL;
        __int64 Result;

        *_errno() = 0;
        Result = p_strtoi64(SignedCases[i].Input, &End, SignedCases[i].Base);
        ok(Result == SignedCases[i].Expected,
           "signed case %u result %I64u, expected %I64u\n", i + 1,
           (unsigned __int64)Result, (unsigned __int64)SignedCases[i].Expected);
        ok(End == SignedCases[i].Input + SignedCases[i].EndOffset,
           "signed case %u end offset %ld, expected %lu\n", i + 1,
           (long)(End - SignedCases[i].Input), (long)SignedCases[i].EndOffset);
        ok(*_errno() == SignedCases[i].Errno,
           "signed case %u errno %d, expected %d\n", i + 1,
           *_errno(), SignedCases[i].Errno);
    }


    {
        const char *One = "1";
        char *End;
        __int64 SignedResult;
        unsigned __int64 UnsignedResult;

        End = (char *)1;
        *_errno() = 0;
        SignedResult = p_strtoi64(NULL, &End, 10);
        ok(SignedResult == 0 && End == NULL && *_errno() == EINVAL,
           "null signed result %I64u end %p errno %d\n",
           (unsigned __int64)SignedResult, End, *_errno());

        End = (char *)1;
        *_errno() = 0;
        UnsignedResult = p_strtoui64(NULL, &End, 10);
        ok(UnsignedResult == 0 && End == NULL && *_errno() == EINVAL,
           "null unsigned result %I64u end %p errno %d\n",
           UnsignedResult, End, *_errno());

        End = (char *)1;
        *_errno() = 0;
        SignedResult = p_strtoi64(One, &End, 1);
        ok(SignedResult == 0 && End == (char *)One && *_errno() == EINVAL,
           "base-one signed result %I64u end %p errno %d\n",
           (unsigned __int64)SignedResult, End, *_errno());

        End = (char *)1;
        *_errno() = 0;
        UnsignedResult = p_strtoui64(One, &End, 37);
        ok(UnsignedResult == 0 && End == (char *)One && *_errno() == EINVAL,
           "base-37 unsigned result %I64u end %p errno %d\n",
           UnsignedResult, End, *_errno());
    }

    for (unsigned int i = 0; i < ARRAY_SIZE(UnsignedCases); i++)
    {
        char *End = NULL;
        unsigned __int64 Result;

        *_errno() = 0;
        Result = p_strtoui64(UnsignedCases[i].Input, &End, UnsignedCases[i].Base);
        ok(Result == UnsignedCases[i].Expected,
           "unsigned case %u result %I64u, expected %I64u\n", i + 1,
           Result, UnsignedCases[i].Expected);
        ok(End == UnsignedCases[i].Input + UnsignedCases[i].EndOffset,
           "unsigned case %u end offset %ld, expected %lu\n", i + 1,
           (long)(End - UnsignedCases[i].Input), (long)UnsignedCases[i].EndOffset);
        ok(*_errno() == UnsignedCases[i].Errno,
           "unsigned case %u errno %d, expected %d\n", i + 1,
           *_errno(), UnsignedCases[i].Errno);
    }
}
