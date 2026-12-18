/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Cover secure narrow integer conversion validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define BUFFER_SIZE 24

typedef errno_t (__cdecl *ConvertFn)(long long, char *, size_t, int);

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

static errno_t __cdecl CallItoa(long long Value, char *Buffer, size_t Count, int Radix)
{
    return _itoa_s((int)Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallLtoa(long long Value, char *Buffer, size_t Count, int Radix)
{
    return _ltoa_s((long)Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallUltoa(long long Value, char *Buffer, size_t Count, int Radix)
{
    return _ultoa_s((unsigned long)Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallI64toa(long long Value, char *Buffer, size_t Count, int Radix)
{
    return _i64toa_s(Value, Buffer, Count, Radix);
}

static errno_t __cdecl CallUi64toa(long long Value, char *Buffer, size_t Count, int Radix)
{
    return _ui64toa_s((unsigned long long)Value, Buffer, Count, Radix);
}

static void FillBuffer(unsigned char *Buffer)
{
    memset(Buffer, 0x55, BUFFER_SIZE);
}

static void RunSuccess(const char *Name,
                       ConvertFn Convert,
                       long long Value,
                       size_t Count,
                       int Radix,
                       const char *Expected)
{
    unsigned char Buffer[BUFFER_SIZE];
    size_t Length = strlen(Expected);
    errno_t Result;
    int Error;

    FillBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(Value, (char *)Buffer, Count, Radix);
    Error = errno;

    ok(Result == 0, "%s result %d expected 0\n", Name, Result);
    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(InvalidParameters == 0, "%s handlers %u expected 0\n", Name, InvalidParameters);
    ok(strcmp((char *)Buffer, Expected) == 0, "%s got %s expected %s\n", Name, (char *)Buffer, Expected);
    ok(Buffer[Length + 1] == 0x55, "%s trailing byte %02x\n", Name, Buffer[Length + 1]);
    ok(Count >= BUFFER_SIZE || Buffer[Count] == 0x55,
       "%s capacity neighbor %02x\n", Name, Count < BUFFER_SIZE ? Buffer[Count] : 0);
}

static void RunTruncated(const char *Name,
                         ConvertFn Convert,
                         long long Value,
                         size_t Count,
                         int Radix,
                         const char *ExpectedResidue)
{
    unsigned char Buffer[BUFFER_SIZE];
    size_t Length = strlen(ExpectedResidue);
    errno_t Result;
    int Error;

    FillBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(Value, (char *)Buffer, Count, Radix);
    Error = errno;

    ok(Result == ERANGE, "%s result %d expected %d\n", Name, Result, ERANGE);
    ok(Error == ERANGE, "%s errno %d expected %d\n", Name, Error, ERANGE);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
    ok(Buffer[0] == 0, "%s first byte %02x\n", Name, Buffer[0]);
    ok(memcmp(Buffer + 1, ExpectedResidue, Length) == 0,
       "%s residue %02x %02x %02x %02x expected %s\n",
       Name, Buffer[1], Buffer[2], Buffer[3], Buffer[4], ExpectedResidue);
    ok(Buffer[Length + 1] == 0x55, "%s residue neighbor %02x\n", Name, Buffer[Length + 1]);
}

static void RunError(const char *Name,
                     ConvertFn Convert,
                     long long Value,
                     size_t Count,
                     int Radix,
                     errno_t ExpectedResult,
                     int ExpectReset)
{
    unsigned char Buffer[BUFFER_SIZE];
    size_t Index;
    int TailIntact = 1;
    errno_t Result;
    int Error;

    FillBuffer(Buffer);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(Value, (char *)Buffer, Count, Radix);
    Error = errno;

    for (Index = 1; Index < 8; ++Index)
        if (Buffer[Index] != 0x55)
            TailIntact = 0;

    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedResult, "%s errno %d expected %d\n", Name, Error, ExpectedResult);
    ok(InvalidParameters == 1, "%s handlers %u expected 1\n", Name, InvalidParameters);
    if (ExpectReset)
        ok(Buffer[0] == 0 && TailIntact, "%s reset bytes %02x %02x %02x %02x\n",
           Name, Buffer[0], Buffer[1], Buffer[2], Buffer[3]);
    else
        ok(Buffer[0] == 0x55 && TailIntact, "%s unchanged bytes %02x %02x %02x %02x\n",
           Name, Buffer[0], Buffer[1], Buffer[2], Buffer[3]);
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

START_TEST(intcvt_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    long long I64Min = -9223372036854775807LL - 1;

    RunSuccess("itoa-neg10-exact", CallItoa, -123, 5, 10, "-123");
    RunSuccess("itoa-neg16", CallItoa, -123, 12, 16, "ffffff85");
    RunSuccess("itoa-bin", CallItoa, 5, 4, 2, "101");
    RunSuccess("itoa-z", CallItoa, 35, 2, 36, "z");
    RunSuccess("ltoa-zero", CallLtoa, 0, 2, 10, "0");
    RunSuccess("ltoa-min", CallLtoa, -2147483647LL - 1, 12, 10, "-2147483648");
    RunSuccess("ultoa-max16", CallUltoa, 0xffffffffLL, 9, 16, "ffffffff");
    RunSuccess("ultoa-max36", CallUltoa, 0xffffffffLL, 8, 36, "1z141z3");
    RunSuccess("i64-min", CallI64toa, I64Min, 21, 10, "-9223372036854775808");
    RunSuccess("i64-neg16", CallI64toa, -1, 17, 16, "ffffffffffffffff");
    RunSuccess("ui64-z", CallUi64toa, 35, 2, 36, "z");
    RunSuccess("ui64-max36", CallUi64toa, -1, 14, 36, "3w5e11264sgsf");

    RunTruncated("itoa-trunc", CallItoa, -123, 4, 10, "321");
    RunTruncated("ltoa-trunc", CallLtoa, 123456, 6, 10, "54321");
    RunTruncated("ultoa-trunc36", CallUltoa, 0xffffffffLL, 7, 36, "z141z1");
    RunTruncated("i64-trunc", CallI64toa, I64Min, 20, 10, "8085774586302733229");
    RunTruncated("ui64-trunc", CallUi64toa, -1, 16, 16, "fffffffffffffff");

    RunError("radix1", CallItoa, 123, 8, 1, EINVAL, 1);
    RunError("radix37", CallI64toa, 123, 8, 37, EINVAL, 1);
    RunError("radixneg", CallUi64toa, 123, 8, -1, EINVAL, 1);
    RunError("ultoa-radix1", CallUltoa, 123, 8, 1, EINVAL, 1);
    RunError("size0", CallItoa, 123, ZeroSize, 10, EINVAL, 0);
    RunError("size0-ui64", CallUi64toa, 123, ZeroSize, 10, EINVAL, 0);
    RunError("size1", CallItoa, 123, 1, 10, ERANGE, 1);
    RunError("negsize2", CallItoa, -123, 2, 10, ERANGE, 1);
    RunNull("null-itoa", CallItoa);
    RunNull("null-ultoa", CallUltoa);
    RunNull("null-ui64", CallUi64toa);

    _set_thread_local_invalid_parameter_handler(Previous);
}
