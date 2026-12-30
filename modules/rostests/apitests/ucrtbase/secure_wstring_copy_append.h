/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for secure wide string copy/append tests
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#ifndef UCRTBASE_SECURE_WSTRING_COPY_APPEND_H
#define UCRTBASE_SECURE_WSTRING_COPY_APPEND_H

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

static unsigned int HexValue(char Value)
{
    if (Value >= '0' && Value <= '9')
        return Value - '0';
    return Value - 'a' + 10;
}

static void CheckWords(const char *Name, const wchar_t *Got, const char *ExpectedHex)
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

#endif
