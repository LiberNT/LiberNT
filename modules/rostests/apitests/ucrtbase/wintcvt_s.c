/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cover secure wide integer conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define BUFFER_SIZE 24

typedef errno_t (__cdecl *ConvertFn)(long long, wchar_t *, size_t, int);

static unsigned InvalidParameters;
static volatile size_t ZeroSize;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static errno_t __cdecl CallItow(long long Value, wchar_t *Buffer, size_t Count, int Radix)
{
    return _itow_s((int)Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallLtow(long long Value, wchar_t *Buffer, size_t Count, int Radix)
{
    return _ltow_s((long)Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallUltow(long long Value, wchar_t *Buffer, size_t Count, int Radix)
{
    return _ultow_s((unsigned long)Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallI64tow(long long Value, wchar_t *Buffer, size_t Count, int Radix)
{
    return _i64tow_s(Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallUi64tow(long long Value, wchar_t *Buffer, size_t Count, int Radix)
{
    return _ui64tow_s((unsigned long long)Value, Buffer, Count, Radix);
}

static void FillBuffer(wchar_t *Buffer)
{
    memset(Buffer, 0x55, BUFFER_SIZE * sizeof(*Buffer));
}

static void RunSuccess(const char *Name,
                       ConvertFn Convert,
                       long long Value,
                       size_t Count,
                       int Radix,
                       const wchar_t *Expected)
{
    wchar_t Buffer[BUFFER_SIZE];
    size_t Length = wcslen(Expected);
    errno_t Result;
    int Error;

    FillBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(Value, Buffer, Count, Radix);
    Error = errno;

    ok(Result == 0, "%s result %d expected 0\n", Name, Result);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(InvalidParameters == 0, "%s handlers %u expected 0\n", Name, InvalidParameters);
    ok(wcscmp(Buffer, Expected) == 0, "%s wide result differs\n", Name);
    ok((unsigned int)Buffer[Length + 1] == 0x5555,
       "%s trailing word %04x\n", Name, (unsigned int)Buffer[Length + 1]);
    ok(Count >= BUFFER_SIZE || (unsigned int)Buffer[Count] == 0x5555,
       "%s capacity neighbor %04x\n", Name, Count < BUFFER_SIZE ? (unsigned int)Buffer[Count] : 0);
}

static void RunTruncated(const char *Name,
                         ConvertFn Convert,
                         long long Value,
                         size_t Count,
                         int Radix,
                         const wchar_t *ExpectedResidue)
{
    wchar_t Buffer[BUFFER_SIZE];
    size_t Length = wcslen(ExpectedResidue);
    errno_t Result;
    int Error;

    FillBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(Value, Buffer, Count, Radix);
    Error = errno;

    ok(Result == ERANGE, "%s result %d expected %d\n", Name, Result, ERANGE);
    ok(Error == ERANGE, "%s errno %d expected %d\n", Name, Error, ERANGE);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
    ok(Buffer[0] == 0, "%s first word %04x\n", Name, (unsigned int)Buffer[0]);
    ok(memcmp(Buffer + 1, ExpectedResidue, Length * sizeof(*Buffer)) == 0,
       "%s residue %04x %04x %04x %04x\n",
       Name, (unsigned int)Buffer[1], (unsigned int)Buffer[2], (unsigned int)Buffer[3], (unsigned int)Buffer[4]);
    ok((unsigned int)Buffer[Length + 1] == 0x5555,
       "%s residue neighbor %04x\n", Name, (unsigned int)Buffer[Length + 1]);
}

static void RunError(const char *Name,
                     ConvertFn Convert,
                     long long Value,
                     size_t Count,
                     int Radix,
                     errno_t ExpectedResult,
                     int ExpectReset)
{
    wchar_t Buffer[BUFFER_SIZE];
    size_t Index;
    int TailIntact = 1;
    errno_t Result;
    int Error;

    FillBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(Value, Buffer, Count, Radix);
    Error = errno;

    for (Index = 1; Index < 8; ++Index)
        if ((unsigned int)Buffer[Index] != 0x5555)
            TailIntact = 0;

    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedResult, "%s errno %d expected %d\n", Name, Error, ExpectedResult);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
    if (ExpectReset)
        ok(Buffer[0] == 0 && TailIntact, "%s reset words %04x %04x %04x %04x\n",
           Name, (unsigned int)Buffer[0], (unsigned int)Buffer[1], (unsigned int)Buffer[2], (unsigned int)Buffer[3]);
    else
        ok((unsigned int)Buffer[0] == 0x5555 && TailIntact, "%s unchanged words %04x %04x %04x %04x\n",
           Name, (unsigned int)Buffer[0], (unsigned int)Buffer[1], (unsigned int)Buffer[2], (unsigned int)Buffer[3]);
}

static void RunNull(const char *Name, ConvertFn Convert)
{
    errno_t Result;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = Convert(123, NULL, 8, 10);
    Error = errno;

    ok(Result == EINVAL, "%s result %d expected %d\n", Name, Result, EINVAL);
    ok(Error == EINVAL, "%s errno %d expected %d\n", Name, Error, EINVAL);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
}

START_TEST(wintcvt_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    long long I64Min = -9223372036854775807LL - 1;

    RunSuccess("itow-neg10-exact", CallItow, -123, 5, 10, L"-123");
    RunSuccess("itow-neg16", CallItow, -123, 12, 16, L"ffffff85");
    RunSuccess("itow-bin", CallItow, 5, 4, 2, L"101");
    RunSuccess("itow-z", CallItow, 35, 2, 36, L"z");
    RunSuccess("ltow-zero", CallLtow, 0, 2, 10, L"0");
    RunSuccess("ltow-min", CallLtow, -2147483647LL - 1, 12, 10, L"-2147483648");
    RunSuccess("ultow-max16", CallUltow, 0xffffffffLL, 9, 16, L"ffffffff");
    RunSuccess("ultow-max36", CallUltow, 0xffffffffLL, 8, 36, L"1z141z3");
    RunSuccess("i64-min", CallI64tow, I64Min, 21, 10, L"-9223372036854775808");
    RunSuccess("i64-neg16", CallI64tow, -1, 17, 16, L"ffffffffffffffff");
    RunSuccess("ui64-z", CallUi64tow, 35, 2, 36, L"z");
    RunSuccess("ui64-max36", CallUi64tow, -1, 14, 36, L"3w5e11264sgsf");

    RunTruncated("itow-trunc", CallItow, -123, 4, 10, L"321");
    RunTruncated("ltow-trunc", CallLtow, 123456, 6, 10, L"54321");
    RunTruncated("ultow-trunc36", CallUltow, 0xffffffffLL, 7, 36, L"z141z1");
    RunTruncated("i64-trunc", CallI64tow, I64Min, 20, 10, L"8085774586302733229");
    RunTruncated("ui64-trunc", CallUi64tow, -1, 16, 16, L"fffffffffffffff");

    RunError("radix1", CallItow, 123, 8, 1, EINVAL, 1);
    RunError("radix37", CallI64tow, 123, 8, 37, EINVAL, 1);
    RunError("radixneg", CallUi64tow, 123, 8, -1, EINVAL, 1);
    RunError("ultow-radix1", CallUltow, 123, 8, 1, EINVAL, 1);
    RunError("size0", CallItow, 123, ZeroSize, 10, EINVAL, 0);
    RunError("size0-ui64", CallUi64tow, 123, ZeroSize, 10, EINVAL, 0);
    RunError("size1", CallItow, 123, 1, 10, ERANGE, 1);
    RunError("negsize2", CallItow, -123, 2, 10, ERANGE, 1);
    RunNull("null-itow", CallItow);
    RunNull("null-ultow", CallUltow);
    RunNull("null-ui64", CallUi64tow);

    _set_thread_local_invalid_parameter_handler(Previous);
}
