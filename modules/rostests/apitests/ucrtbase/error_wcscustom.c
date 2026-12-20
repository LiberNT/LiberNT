/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for __wcserror
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <wchar.h>
#include "error_string_cases.h"

typedef wchar_t *(__cdecl *PFN_WCSERROR_CUSTOM)(const wchar_t *);

START_TEST(error_wcscustom)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_WCSERROR_CUSTOM WcsError;
    size_t ErrorIndex, PrefixIndex;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    WcsError = (PFN_WCSERROR_CUSTOM)GetProcAddress(Ucrtbase, "__wcserror");
    ok(WcsError != NULL, "__wcserror is not exported\n");
    if (WcsError == NULL)
        return;

    for (ErrorIndex = 0; ErrorIndex < ARRAYSIZE(CustomErrorValues); ++ErrorIndex)
    {
        for (PrefixIndex = 0; PrefixIndex < ARRAYSIZE(CustomErrorWidePrefixes); ++PrefixIndex)
        {
            wchar_t Expected[160];
            const wchar_t *Prefix = CustomErrorWidePrefixes[PrefixIndex];
            const wchar_t *Text;
            int ErrorAfterCall;
            int Error = CustomErrorValues[ErrorIndex];

            Expected[0] = 0;
            if (Prefix != NULL && Prefix[0] != 0)
            {
                wcscat(Expected, Prefix);
                wcscat(Expected, L": ");
            }
            wcscat(Expected, CustomErrorWideText(Error));
            wcscat(Expected, L"\n");

            errno = Error;
            Text = WcsError(Prefix);
            ErrorAfterCall = errno;
            ok(Text != NULL && wcscmp(Text, Expected) == 0 && ErrorAfterCall == Error,
               "__wcserror errno %d prefix %u: expected <%ls>/%d, got <%ls>/%d\n",
               Error, (unsigned)PrefixIndex, Expected, Error, Text ? Text : L"(null)", ErrorAfterCall);
        }
    }
}
