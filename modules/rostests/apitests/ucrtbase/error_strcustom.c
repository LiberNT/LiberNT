/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _strerror
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "error_string_cases.h"

typedef char *(__cdecl *PFN_STRERROR_CUSTOM)(const char *);

START_TEST(error_strcustom)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_STRERROR_CUSTOM StrError;
    size_t ErrorIndex, PrefixIndex;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    StrError = (PFN_STRERROR_CUSTOM)GetProcAddress(Ucrtbase, "_strerror");
    ok(StrError != NULL, "_strerror is not exported\n");
    if (StrError == NULL)
        return;

    for (ErrorIndex = 0; ErrorIndex < ARRAYSIZE(CustomErrorValues); ++ErrorIndex)
    {
        for (PrefixIndex = 0; PrefixIndex < ARRAYSIZE(CustomErrorPrefixes); ++PrefixIndex)
        {
            char Expected[160];
            const char *Prefix = CustomErrorPrefixes[PrefixIndex];
            const char *Text;
            int ErrorAfterCall;
            int Error = CustomErrorValues[ErrorIndex];

            if (Prefix == NULL || Prefix[0] == 0)
                snprintf(Expected, sizeof(Expected), "%s\n", CustomErrorText(Error));
            else
                snprintf(Expected, sizeof(Expected), "%s: %s\n", Prefix, CustomErrorText(Error));

            errno = Error;
            Text = StrError(Prefix);
            ErrorAfterCall = errno;
            ok(Text != NULL && strcmp(Text, Expected) == 0 && ErrorAfterCall == Error,
               "_strerror errno %d prefix %u: expected <%s>/%d, got <%s>/%d\n",
               Error, (unsigned)PrefixIndex, Expected, Error, Text ? Text : "(null)", ErrorAfterCall);
        }
    }
}
