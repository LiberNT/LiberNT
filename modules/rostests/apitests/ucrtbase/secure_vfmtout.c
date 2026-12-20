/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise secure variadic formatted string output validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static unsigned HexValue(char Digit)
{
    if (Digit >= '0' && Digit <= '9')
        return Digit - '0';
    return Digit - 'a' + 10;
}

static int Matches8(const char *Buffer, const char *ExpectedHex)
{
    for (size_t i = 0; i < 12; ++i)
    {
        unsigned Expected = (HexValue(ExpectedHex[i * 2]) << 4) | HexValue(ExpectedHex[i * 2 + 1]);
        if ((unsigned char)Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static int MatchesW(const wchar_t *Buffer, const char *ExpectedHex)
{
    for (size_t i = 0; i < 12; ++i)
    {
        unsigned Expected = 0;
        for (unsigned Digit = 0; Digit < 4; ++Digit)
            Expected = (Expected << 4) | HexValue(ExpectedHex[i * 4 + Digit]);
        if ((unsigned int)Buffer[i] != Expected)
            return 0;
    }
    return 1;
}

static int CallVsp8(char *Buffer, size_t Size, const char *Format, ...)
{
    va_list Args;
    int Result;
    va_start(Args, Format);
    Result = vsprintf_s(Buffer, Size, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVsn8(char *Buffer, size_t Size, size_t Count, const char *Format, ...)
{
    va_list Args;
    int Result;
    va_start(Args, Format);
    Result = _vsnprintf_s(Buffer, Size, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallStdVsn8(char *Buffer, size_t Size, size_t Count, const char *Format, ...)
{
    va_list Args;
    int Result;
    va_start(Args, Format);
    Result = vsnprintf_s(Buffer, Size, Count, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVspW(wchar_t *Buffer, size_t Size, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;
    va_start(Args, Format);
    Result = vswprintf_s(Buffer, Size, Format, Args);
    va_end(Args);
    return Result;
}

static int CallVsnW(wchar_t *Buffer, size_t Size, size_t Count, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;
    va_start(Args, Format);
    Result = _vsnwprintf_s(Buffer, Size, Count, Format, Args);
    va_end(Args);
    return Result;
}

static void RunCase8(const char *Name, int Which, int NullBuffer, size_t Size, size_t Count,
                     const char *Format, int Argument, int ExpectedResult,
                     int ExpectedErrno, unsigned ExpectedHandlers, const char *ExpectedHex)
{
    char Buffer[16];
    int Result, Error;

    memset(Buffer, 0x5a, sizeof(Buffer));
    InvalidParameters = 0;
    errno = 7;
    if (Which == 0)
        Result = CallVsp8(NullBuffer ? NULL : Buffer, Size, Format, Argument);
    else if (Which == 1)
        Result = CallVsn8(NullBuffer ? NULL : Buffer, Size, Count, Format, Argument);
    else
        Result = CallStdVsn8(NullBuffer ? NULL : Buffer, Size, Count, Format, Argument);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(Matches8(Buffer, ExpectedHex), "%s produced unexpected buffer bytes\n", Name);
}

static void RunCaseW(const char *Name, int Which, int NullBuffer, size_t Size, size_t Count,
                     const wchar_t *Format, int Argument, int ExpectedResult,
                     int ExpectedErrno, unsigned ExpectedHandlers, const char *ExpectedHex)
{
    wchar_t Buffer[16];
    int Result, Error, i;

    for (i = 0; i < 16; ++i)
        Buffer[i] = 0x5a;
    InvalidParameters = 0;
    errno = 7;
    if (Which == 0)
        Result = CallVspW(NullBuffer ? NULL : Buffer, Size, Format, Argument);
    else
        Result = CallVsnW(NullBuffer ? NULL : Buffer, Size, Count, Format, Argument);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n", Name, InvalidParameters, ExpectedHandlers);
    ok(MatchesW(Buffer, ExpectedHex), "%s produced unexpected buffer words\n", Name);
}

START_TEST(secure_vfmtout)
{
    _set_invalid_parameter_handler(CountInvalidParameter);

    RunCase8("vsp-basic", 0, 0, 16, 0, "ab%d", 12, 4, 7, 0, "61623132005a5a5a5a5a5a5a");
    RunCase8("vsp-exact", 0, 0, 5, 0, "ab%d", 12, 4, 7, 0, "61623132005a5a5a5a5a5a5a");
    RunCase8("vsp-short", 0, 0, 4, 0, "ab%d", 12, -1, ERANGE, 1, "006231005a5a5a5a5a5a5a5a");
    RunCase8("vsp-nullbuf", 0, 1, 16, 0, "ab%d", 12, -1, EINVAL, 1, "5a5a5a5a5a5a5a5a5a5a5a5a");
    RunCase8("vsp-nullfmt", 0, 0, 16, 0, NULL, 0, -1, EINVAL, 1, "5a5a5a5a5a5a5a5a5a5a5a5a");
    RunCase8("vsp-badfmt", 0, 0, 16, 0, "abc%", 0, -1, EINVAL, 1, "006263005a5a5a5a5a5a5a5a");
    RunCase8("vsn-nullquery", 1, 1, 0, 0, "ab%d", 12, 0, 7, 0, "5a5a5a5a5a5a5a5a5a5a5a5a");
    RunCase8("vsn-count2", 1, 0, 4, 2, "ab%d", 12, -1, 7, 0, "6162005a5a5a5a5a5a5a5a5a");
    RunCase8("vsn-trunc", 1, 0, 4, _TRUNCATE, "ab%d", 12, -1, 7, 0, "616231005a5a5a5a5a5a5a5a");
    RunCase8("vsn-full", 1, 0, 4, 4, "ab%d", 12, -1, ERANGE, 1, "006231005a5a5a5a5a5a5a5a");
    RunCase8("std-basic", 2, 0, 16, 16, "ab%d", 12, 4, 7, 0, "61623132005a5a5a5a5a5a5a");
    RunCase8("std-count2", 2, 0, 4, 2, "ab%d", 12, -1, 7, 0, "6162005a5a5a5a5a5a5a5a5a");
    RunCase8("std-trunc", 2, 0, 4, _TRUNCATE, "ab%d", 12, -1, 7, 0, "616231005a5a5a5a5a5a5a5a");

    RunCaseW("vsw-basic", 0, 0, 16, 0, L"ab%d", 12, 4, 7, 0, "00610062003100320000005a005a005a005a005a005a005a");
    RunCaseW("vsw-exact", 0, 0, 5, 0, L"ab%d", 12, 4, 7, 0, "00610062003100320000005a005a005a005a005a005a005a");
    RunCaseW("vsw-short", 0, 0, 4, 0, L"ab%d", 12, -1, ERANGE, 1, "0000006200310000005a005a005a005a005a005a005a005a");
    RunCaseW("vsw-nullbuf", 0, 1, 16, 0, L"ab%d", 12, -1, EINVAL, 1, "005a005a005a005a005a005a005a005a005a005a005a005a");
    RunCaseW("vsw-nullfmt", 0, 0, 16, 0, NULL, 0, -1, EINVAL, 1, "005a005a005a005a005a005a005a005a005a005a005a005a");
    RunCaseW("vsw-badfmt", 0, 0, 16, 0, L"abc%", 0, -1, EINVAL, 1, "0000006200630000005a005a005a005a005a005a005a005a");
    RunCaseW("vsnw-nullquery", 1, 1, 0, 0, L"ab%d", 12, 0, 7, 0, "005a005a005a005a005a005a005a005a005a005a005a005a");
    RunCaseW("vsnw-count2", 1, 0, 4, 2, L"ab%d", 12, -1, 7, 0, "006100620000005a005a005a005a005a005a005a005a005a");
    RunCaseW("vsnw-trunc", 1, 0, 4, _TRUNCATE, L"ab%d", 12, -1, 7, 0, "0061006200310000005a005a005a005a005a005a005a005a");
    RunCaseW("vsnw-full", 1, 0, 4, 4, L"ab%d", 12, -1, ERANGE, 1, "0000006200310000005a005a005a005a005a005a005a005a");
}
