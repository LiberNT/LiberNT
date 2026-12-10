/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for secure narrow string replacement tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_SECURE_STRING_SET_H
#define UCRTBASE_SECURE_STRING_SET_H

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define SECURE_STRING_SET_BUFFER_SIZE 12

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

static char HexDigit(unsigned int Value)
{
    return (char)(Value < 10 ? '0' + Value : 'a' + Value - 10);
}

static void FillInitial(unsigned char *Destination, const char *Initial, int Terminate)
{
    size_t Index;

    memset(Destination, 0x55, SECURE_STRING_SET_BUFFER_SIZE);
    for (Index = 0; Initial[Index] != '\0'; ++Index)
        Destination[Index] = (unsigned char)Initial[Index];
    if (Terminate)
        Destination[Index] = 0;
}

static void CheckBytes(const char *Name, const unsigned char *Got, const char *ExpectedHex)
{
    unsigned char Expected[SECURE_STRING_SET_BUFFER_SIZE];
    char GotHex[SECURE_STRING_SET_BUFFER_SIZE * 2 + 1];
    size_t Index;

    for (Index = 0; Index < SECURE_STRING_SET_BUFFER_SIZE; ++Index)
    {
        Expected[Index] = (unsigned char)((HexValue(ExpectedHex[Index * 2]) << 4) |
                                          HexValue(ExpectedHex[Index * 2 + 1]));
        GotHex[Index * 2] = HexDigit(Got[Index] >> 4);
        GotHex[Index * 2 + 1] = HexDigit(Got[Index] & 15);
    }
    GotHex[SECURE_STRING_SET_BUFFER_SIZE * 2] = '\0';

    ok(memcmp(Got, Expected, sizeof(Expected)) == 0,
       "%s bytes got=%s expected=%s\n", Name, GotHex, ExpectedHex);
}

#endif
