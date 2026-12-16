/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure formatted stream output validation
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

static void CheckFile(const char *Name, FILE *File, size_t ExpectedCount,
                      const unsigned char *ExpectedBytes)
{
    unsigned char Bytes[17];
    size_t Count;

    memset(Bytes, 0x5a, sizeof(Bytes));
    fflush(File);
    rewind(File);
    Count = fread(Bytes, 1, sizeof(Bytes), File);
    fclose(File);
    remove("secure-streamout.tmp");
    ok(Count == ExpectedCount, "%s byte count %u expected %u\n",
       Name, (unsigned int)Count, (unsigned int)ExpectedCount);
    ok(!memcmp(Bytes, ExpectedBytes, 16), "%s bytes differ\n", Name);
}

static int CallV8I(int *Error, FILE *File, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    errno = 7;
    Result = vfprintf_s(File, Format, Args);
    *Error = errno;
    va_end(Args);
    return Result;
}

static int CallV8P(int *Error, FILE *File, const char *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    errno = 7;
    Result = vfprintf_s(File, Format, Args);
    *Error = errno;
    va_end(Args);
    return Result;
}

static int CallVWI(int *Error, FILE *File, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    errno = 7;
    Result = vfwprintf_s(File, Format, Args);
    *Error = errno;
    va_end(Args);
    return Result;
}

static int CallVWP(int *Error, FILE *File, const wchar_t *Format, ...)
{
    va_list Args;
    int Result;

    va_start(Args, Format);
    errno = 7;
    Result = vfwprintf_s(File, Format, Args);
    *Error = errno;
    va_end(Args);
    return Result;
}

static void Run8(const char *Name, int NullFile, const char *Format, int Kind,
                 intptr_t Argument, int UseV, int ExpectedResult, int ExpectedError,
                 unsigned ExpectedHandlers, size_t ExpectedCount,
                 const unsigned char *ExpectedBytes)
{
    FILE *File = fopen("secure-streamout.tmp", "wb+");
    int Result, Error;

    ok(File != NULL, "%s could not create scratch file\n", Name);
    if (!File)
        return;
    InvalidParameters = 0;
    errno = 7;
    if (UseV)
        Result = Kind ? CallV8P(&Error, NullFile ? NULL : File, Format, (const void *)Argument) :
                        CallV8I(&Error, NullFile ? NULL : File, Format, (int)Argument);
    else if (Kind == 1)
        Result = fprintf_s(NullFile ? NULL : File, Format, (const char *)Argument);
    else if (Kind == 2)
        Result = fprintf_s(NullFile ? NULL : File, Format, (int *)Argument);
    else
        Result = fprintf_s(NullFile ? NULL : File, Format, (int)Argument);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    if (Kind == 2)
        ok(*(int *)Argument == 0, "%s percent-n target %d expected 0\n", Name, *(int *)Argument);
    CheckFile(Name, File, ExpectedCount, ExpectedBytes);
}

static void RunW(const char *Name, int NullFile, const wchar_t *Format, int Kind,
                 intptr_t Argument, int UseV, int ExpectedResult, int ExpectedError,
                 unsigned ExpectedHandlers, size_t ExpectedCount,
                 const unsigned char *ExpectedBytes)
{
    FILE *File = fopen("secure-streamout.tmp", "wb+");
    int Result, Error;

    ok(File != NULL, "%s could not create scratch file\n", Name);
    if (!File)
        return;
    InvalidParameters = 0;
    errno = 7;
    if (UseV)
        Result = Kind ? CallVWP(&Error, NullFile ? NULL : File, Format, (const void *)Argument) :
                        CallVWI(&Error, NullFile ? NULL : File, Format, (int)Argument);
    else if (Kind == 1)
        Result = fwprintf_s(NullFile ? NULL : File, Format, (const wchar_t *)Argument);
    else if (Kind == 2)
        Result = fwprintf_s(NullFile ? NULL : File, Format, (int *)Argument);
    else
        Result = fwprintf_s(NullFile ? NULL : File, Format, (int)Argument);
    Error = errno;
    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedError, "%s errno %d expected %d\n", Name, Error, ExpectedError);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    if (Kind == 2)
        ok(*(int *)Argument == 0, "%s percent-n target %d expected 0\n", Name, *(int *)Argument);
    CheckFile(Name, File, ExpectedCount, ExpectedBytes);
}

static void Matrix8(const char *Name, int UseV)
{
    static const unsigned char Empty[16] = {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    static const unsigned char Basic[16] = {0x61,0x62,0x31,0x32,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    static const unsigned char NullArg[16] = {0x78,0x28,0x6e,0x75,0x6c,0x6c,0x29,0x79,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    static const unsigned char BadFmt[16] = {0x61,0x62,0x63,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    static const unsigned char PercentN[16] = {0x61,0x62,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    int Written = 0;
    char Label[64];

#define M8(suffix, nullfile, format, kind, arg, result, error, handler, count, bytes) do { \
    strcpy(Label, Name); strcat(Label, suffix); \
    Run8(Label, nullfile, format, kind, (intptr_t)(arg), UseV, result, error, handler, count, bytes); } while (0)
    M8("-basic", 0, "ab%d", 0, 12, 4, 7, 0, 4, Basic);
    M8("-empty", 0, "", 0, 0, 0, 7, 0, 0, Empty);
    M8("-nullfile", 1, "ab%d", 0, 12, -1, EINVAL, 1, 0, Empty);
    M8("-nullfmt", 0, NULL, 0, 0, -1, EINVAL, 1, 0, Empty);
    M8("-nullarg", 0, "x%sy", 1, NULL, 8, 7, 0, 8, NullArg);
    M8("-badfmt", 0, "abc%", 0, 0, -1, EINVAL, 1, 3, BadFmt);
    Written = 0;
    M8("-percentn", 0, "ab%n", 2, &Written, -1, EINVAL, 1, 2, PercentN);
#undef M8
}

static void MatrixW(const char *Name, int UseV)
{
    static const unsigned char Empty[16] = {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    static const unsigned char Basic[16] = {0x61,0x00,0x62,0x00,0x31,0x00,0x32,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    static const unsigned char NullArg[16] = {0x78,0x00,0x28,0x00,0x6e,0x00,0x75,0x00,0x6c,0x00,0x6c,0x00,0x29,0x00,0x79,0x00};
    static const unsigned char BadFmt[16] = {0x61,0x00,0x62,0x00,0x63,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    static const unsigned char PercentN[16] = {0x61,0x00,0x62,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a};
    int Written = 0;
    char Label[64];

#define MW(suffix, nullfile, format, kind, arg, result, error, handler, count, bytes) do { \
    strcpy(Label, Name); strcat(Label, suffix); \
    RunW(Label, nullfile, format, kind, (intptr_t)(arg), UseV, result, error, handler, count, bytes); } while (0)
    MW("-basic", 0, L"ab%d", 0, 12, 4, 7, 0, 8, Basic);
    MW("-empty", 0, L"", 0, 0, 0, 7, 0, 0, Empty);
    MW("-nullfile", 1, L"ab%d", 0, 12, -1, EINVAL, 1, 0, Empty);
    MW("-nullfmt", 0, NULL, 0, 0, -1, EINVAL, 1, 0, Empty);
    MW("-nullarg", 0, L"x%sy", 1, NULL, 8, 7, 0, 16, NullArg);
    MW("-badfmt", 0, L"abc%", 0, 0, -1, EINVAL, 1, 6, BadFmt);
    Written = 0;
    MW("-percentn", 0, L"ab%n", 2, &Written, -1, EINVAL, 1, 4, PercentN);
#undef MW
}

START_TEST(secure_streamout)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    Matrix8("f8", 0);
    MatrixW("fw", 0);
    Matrix8("vf8", 1);
    MatrixW("vfw", 1);
    _set_thread_local_invalid_parameter_handler(Previous);
}
