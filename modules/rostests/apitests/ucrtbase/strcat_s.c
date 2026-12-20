/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for strcat_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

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

static unsigned int HexValue(char Value)
{
    if (Value >= '0' && Value <= '9')
        return Value - '0';
    return Value - 'a' + 10;
}

static void CheckBytes(const char *Name, const unsigned char *Got, const char *ExpectedHex)
{
    unsigned char Expected[10];
    size_t Index;

    for (Index = 0; Index < ARRAYSIZE(Expected); ++Index)
        Expected[Index] = (unsigned char)((HexValue(ExpectedHex[Index * 2]) << 4) |
                                          HexValue(ExpectedHex[Index * 2 + 1]));

    ok(memcmp(Got, Expected, sizeof(Expected)) == 0,
       "%s bytes got=%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x expected=%s\n",
       Name, Got[0], Got[1], Got[2], Got[3], Got[4], Got[5], Got[6], Got[7], Got[8], Got[9],
       ExpectedHex);
}

static void CheckAppend(const char *Name,
                        int NullDestination,
                        size_t Size,
                        int NullSource,
                        const char *Source,
                        int NoTerminator,
                        int ExpectedResult,
                        int ExpectedErrno,
                        unsigned ExpectedInvalidParameters,
                        const char *ExpectedHex)
{
    unsigned char Destination[12];
    int Result;
    int Error;

    memset(Destination, 0x55, sizeof(Destination));
    memcpy(Destination, "ab", 2);
    if (!NoTerminator)
        Destination[2] = 0;

    InvalidParameters = 0;
    errno = 7;
    Result = strcat_s(NullDestination ? NULL : (char *)Destination,
                      Size,
                      NullSource ? NULL : Source);
    Error = errno;

    ok_int(Result, ExpectedResult);
    ok(Error == ExpectedErrno, "%s errno=%d expected=%d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedInvalidParameters,
       "%s invalid parameter count=%u expected=%u\n",
       Name, InvalidParameters, ExpectedInvalidParameters);
    CheckBytes(Name, Destination, ExpectedHex);
}

START_TEST(strcat_s)
{
    _invalid_parameter_handler Previous =
        _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    CheckAppend("basic", 0, 7, 0, "cd", 0, 0, 7, 0, "61626364005555555555");
    CheckAppend("exact", 0, 5, 0, "cd", 0, 0, 7, 0, "61626364005555555555");
    CheckAppend("tight", 0, 4, 0, "cd", 0, ERANGE, ERANGE, 1, "00626364555555555555");
    CheckAppend("noterm", 0, 4, 0, "cd", 1, EINVAL, EINVAL, 1, "00625555555555555555");
    CheckAppend("size0", 0, ZeroSize, 0, "cd", 0, EINVAL, EINVAL, 1, "61620055555555555555");
    CheckAppend("nulldest", 1, 6, 0, "cd", 0, EINVAL, EINVAL, 1, "61620055555555555555");
    CheckAppend("nullsrc", 0, 6, 1, "cd", 0, EINVAL, EINVAL, 1, "00620055555555555555");
    CheckAppend("empty", 0, 6, 0, "", 0, 0, 7, 0, "61620055555555555555");

    _set_thread_local_invalid_parameter_handler(Previous);
}
