/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for strerror
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include "error_string_cases.h"

typedef char *(__cdecl *PFN_STRERROR)(int);

START_TEST(error_strerror)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_STRERROR StrError;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    StrError = (PFN_STRERROR)GetProcAddress(Ucrtbase, "strerror");
    ok(StrError != NULL, "strerror is not exported\n");
    if (StrError == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(ErrorStringCases); ++Index)
    {
        const char *Text;
        int ErrorAfterCall;

        errno = 7;
        Text = StrError(ErrorStringCases[Index].Error);
        ErrorAfterCall = errno;
        ok(Text != NULL && strcmp(Text, ErrorStringCases[Index].Text) == 0 && ErrorAfterCall == 7,
           "strerror(%d): expected <%s>/7, got <%s>/%d\n",
           ErrorStringCases[Index].Error, ErrorStringCases[Index].Text,
           Text ? Text : "(null)", ErrorAfterCall);
    }
}
