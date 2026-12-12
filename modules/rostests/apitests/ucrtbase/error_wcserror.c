/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _wcserror
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <wchar.h>
#include "error_string_cases.h"

typedef wchar_t *(__cdecl *PFN_WCSERROR)(int);

START_TEST(error_wcserror)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");
    PFN_WCSERROR WcsError;
    size_t Index;

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    WcsError = (PFN_WCSERROR)GetProcAddress(Ucrtbase, "_wcserror");
    ok(WcsError != NULL, "_wcserror is not exported\n");
    if (WcsError == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(ErrorStringCases); ++Index)
    {
        const wchar_t *Text;
        int ErrorAfterCall;

        errno = 7;
        Text = WcsError(ErrorStringCases[Index].Error);
        ErrorAfterCall = errno;
        ok(Text != NULL && wcscmp(Text, ErrorStringCases[Index].WideText) == 0 && ErrorAfterCall == 7,
           "_wcserror(%d): expected <%ls>/7, got <%ls>/%d\n",
           ErrorStringCases[Index].Error, ErrorStringCases[Index].WideText,
           Text ? Text : L"(null)", ErrorAfterCall);
    }
}
