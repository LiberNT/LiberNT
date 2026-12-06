/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for secure case conversion tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_SECURE_STRING_CASE_H
#define UCRTBASE_SECURE_STRING_CASE_H

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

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

static inline unsigned int HexValue(char Value)
{
    if (Value >= '0' && Value <= '9')
        return Value - '0';
    return Value - 'a' + 10;
}

static inline void FillBytes(unsigned char *Destination, const unsigned char *Initial, int Terminate)
{
    size_t Index;

    for (Index = 0; Index < 12; ++Index)
        Destination[Index] = 0x55;
    for (Index = 0; Initial[Index] != '\0'; ++Index)
        Destination[Index] = Initial[Index];
    if (Terminate)
        Destination[Index] = '\0';
}

static inline void FillWords(wchar_t *Destination, const wchar_t *Initial, int Terminate)
{
    size_t Index;

    for (Index = 0; Index < 12; ++Index)
        Destination[Index] = 0x5555;
    for (Index = 0; Initial[Index] != L'\0'; ++Index)
        Destination[Index] = Initial[Index];
    if (Terminate)
        Destination[Index] = L'\0';
}

static inline void CheckBytes(const char *Name, const unsigned char *Got, const char *ExpectedHex)
{
    unsigned char Expected[8];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Expected); ++Index)
        Expected[Index] = (unsigned char)((HexValue(ExpectedHex[Index * 2]) << 4) |
                                          HexValue(ExpectedHex[Index * 2 + 1]));

    ok(memcmp(Got, Expected, sizeof(Expected)) == 0,
       "%s bytes got=%02x%02x%02x%02x%02x%02x%02x%02x expected=%s\n",
       Name, Got[0], Got[1], Got[2], Got[3], Got[4], Got[5], Got[6], Got[7], ExpectedHex);
}

static inline void CheckWords(const char *Name, const wchar_t *Got, const char *ExpectedHex)
{
    wchar_t Expected[8];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Expected); ++Index)
        Expected[Index] = (wchar_t)((HexValue(ExpectedHex[Index * 4]) << 12) |
                                    (HexValue(ExpectedHex[Index * 4 + 1]) << 8) |
                                    (HexValue(ExpectedHex[Index * 4 + 2]) << 4) |
                                    HexValue(ExpectedHex[Index * 4 + 3]));

    ok(memcmp(Got, Expected, sizeof(Expected)) == 0,
       "%s words got=%04x%04x%04x%04x%04x%04x%04x%04x expected=%s\n",
       Name, (unsigned int)Got[0], (unsigned int)Got[1], (unsigned int)Got[2], (unsigned int)Got[3],
       (unsigned int)Got[4], (unsigned int)Got[5], (unsigned int)Got[6], (unsigned int)Got[7],
       ExpectedHex);
}

typedef errno_t (__cdecl *NarrowCaseFunction)(char *, size_t);
typedef errno_t (__cdecl *WideCaseFunction)(wchar_t *, size_t);

static inline void RunNarrowCase(const char *Name,
                                 int NullDestination,
                                 const unsigned char *Initial,
                                 size_t Size,
                                 int Terminate,
                                 NarrowCaseFunction Convert,
                                 errno_t ExpectedResult,
                                 int ExpectedErrno,
                                 unsigned ExpectedHandlers,
                                 const char *ExpectedHex)
{
    unsigned char Destination[12];
    errno_t Result;
    int Error;

    FillBytes(Destination, Initial, Terminate);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(NullDestination ? NULL : (char *)Destination, Size);
    Error = errno;

    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    CheckBytes(Name, Destination, ExpectedHex);
}

static inline void RunWideCase(const char *Name,
                               int NullDestination,
                               const wchar_t *Initial,
                               size_t Size,
                               int Terminate,
                               WideCaseFunction Convert,
                               errno_t ExpectedResult,
                               int ExpectedErrno,
                               unsigned ExpectedHandlers,
                               const char *ExpectedHex)
{
    wchar_t Destination[12];
    errno_t Result;
    int Error;

    FillWords(Destination, Initial, Terminate);
    InvalidParameters = 0;
    errno = 7;
    Result = Convert(NullDestination ? NULL : Destination, Size);
    Error = errno;

    ok(Result == ExpectedResult, "%s result %d expected %d\n", Name, Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    CheckWords(Name, Destination, ExpectedHex);
}

static inline void RunNarrowCases(NarrowCaseFunction Convert,
                                  const char *ConvertedHex,
                                  const char *ConvertedHighBitsHex)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunNarrowCase("basic", 0, (const unsigned char *)"aBc09-!", 12, 1, Convert, 0, 7, 0,
                  ConvertedHex);
    RunNarrowCase("exact", 0, (const unsigned char *)"aBc09-!", 8, 1, Convert, 0, 7, 0,
                  ConvertedHex);
    RunNarrowCase("empty", 0, (const unsigned char *)"", 4, 1, Convert, 0, 7, 0,
                  "0055555555555555");
    RunNarrowCase("size0", 0, (const unsigned char *)"abc", ZeroSize, 1, Convert, EINVAL, EINVAL, 1,
                  "0062630055555555");
    RunNarrowCase("short", 0, (const unsigned char *)"abc", 3, 1, Convert, EINVAL, EINVAL, 1,
                  "0062630055555555");
    RunNarrowCase("rawnoterm", 0, (const unsigned char *)"abc", 3, 0, Convert, EINVAL, EINVAL, 1,
                  "0062635555555555");
    RunNarrowCase("nulldest", 1, (const unsigned char *)"abc", 4, 1, Convert, EINVAL, EINVAL, 1,
                  "6162630055555555");
    RunNarrowCase("highbits", 0, (const unsigned char *)"\x80\xe9" "Abc", 8, 1, Convert, 0, 7, 0,
                  ConvertedHighBitsHex);

    _set_thread_local_invalid_parameter_handler(Previous);
}

static inline void RunWideCases(WideCaseFunction Convert,
                                const char *ConvertedHex,
                                const char *ConvertedUnicodeHex)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunWideCase("basic", 0, L"aBc09-!", 12, 1, Convert, 0, 7, 0,
                ConvertedHex);
    RunWideCase("exact", 0, L"aBc09-!", 8, 1, Convert, 0, 7, 0,
                ConvertedHex);
    RunWideCase("empty", 0, L"", 4, 1, Convert, 0, 7, 0,
                "00005555555555555555555555555555");
    RunWideCase("size0", 0, L"abc", ZeroSize, 1, Convert, EINVAL, EINVAL, 1,
                "00000062006300005555555555555555");
    RunWideCase("short", 0, L"abc", 3, 1, Convert, EINVAL, EINVAL, 1,
                "00000062006300005555555555555555");
    RunWideCase("rawnoterm", 0, L"abc", 3, 0, Convert, EINVAL, EINVAL, 1,
                "00000062006355555555555555555555");
    RunWideCase("nulldest", 1, L"abc", 4, 1, Convert, EINVAL, EINVAL, 1,
                "00610062006300005555555555555555");
    RunWideCase("unicode", 0, L"\x00e9" L"Abc\x03b1", 8, 1, Convert, 0, 7, 0,
                ConvertedUnicodeHex);

    _set_thread_local_invalid_parameter_handler(Previous);
}

#endif
