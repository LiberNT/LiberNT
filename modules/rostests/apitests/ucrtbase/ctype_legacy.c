/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate legacy ctype entry points
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define _CRT_OBSOLETE_NO_WARNINGS
#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <string.h>
#include <wctype.h>

#undef isleadbyte

typedef int (__cdecl *ISLEADBYTE)(int);
typedef int (__cdecl *IS_WCTYPE)(wint_t, wctype_t);
typedef int (__cdecl *CONFIGTHREADLOCALE)(int);

static void CheckLead(ISLEADBYTE Function, int Input, int Expected, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Result = Function(Input);
    Error = errno;
    ok(Result == Expected, "%s(%d) result %x expected %x\n", Name, Input, Result, Expected);
    ok(Error == 7, "%s(%d) errno %d expected 7\n", Name, Input, Error);
}

static void CheckWideType(IS_WCTYPE Function, wint_t Input, wctype_t Mask, int Expected, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Result = Function(Input, Mask);
    Error = errno;
    ok(Result == Expected, "%s U+%04X mask %x result %x expected %x\n",
       Name, (unsigned int)Input, (unsigned int)Mask, Result, Expected);
    ok(Error == 7, "%s U+%04X mask %x errno %d expected 7\n",
       Name, (unsigned int)Input, (unsigned int)Mask, Error);
}

static void RunCtypeLegacy(void)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    ISLEADBYTE IsLeadByte = (ISLEADBYTE)GetProcAddress(Ucrt, "isleadbyte");
    IS_WCTYPE IsWctype = (IS_WCTYPE)GetProcAddress(Ucrt, "is_wctype");
    const char *Japanese;
    const char *Restore;

    ok(IsLeadByte != NULL, "isleadbyte export is missing\n");
    ok(IsWctype != NULL, "is_wctype export is missing\n");
    if (!IsLeadByte || !IsWctype)
        return;

    CheckLead(IsLeadByte, 0x81, 0, "direct-c-lead");
    CheckLead(IsLeadByte, 0x9f, 0, "direct-c-lead");
    CheckLead(IsLeadByte, 0xe0, 0, "direct-c-lead");
    CheckLead(IsLeadByte, 0xfc, 0, "direct-c-lead");
    CheckLead(IsLeadByte, 'A', 0, "direct-c-lead");
    CheckLead(IsLeadByte, EOF, 0, "direct-c-lead");

    Japanese = setlocale(LC_CTYPE, ".932");
    ok(Japanese != NULL, "CP932 setlocale failed\n");
    if (Japanese != NULL)
    {
        CheckLead(IsLeadByte, 0x81, 0x8000, "direct-cp932-lead");
        CheckLead(IsLeadByte, 0x9f, 0x8000, "direct-cp932-lead");
        CheckLead(IsLeadByte, 0xe0, 0x8000, "direct-cp932-lead");
        CheckLead(IsLeadByte, 0xfc, 0x8000, "direct-cp932-lead");
        CheckLead(IsLeadByte, 0x80, 0, "direct-cp932-lead");
        CheckLead(IsLeadByte, 0xa0, 0, "direct-cp932-lead");
        CheckLead(IsLeadByte, 'A', 0, "direct-cp932-lead");
        CheckLead(IsLeadByte, EOF, 0, "direct-cp932-lead");

        Restore = setlocale(LC_CTYPE, "C");
        ok(Restore != NULL, "C locale restore failed\n");
    }

    CheckWideType(IsWctype, L'A', _ALPHA, 0x101, "is-wctype");
    CheckWideType(IsWctype, L'a', _LOWER, 2, "is-wctype");
    CheckWideType(IsWctype, L'0', _DIGIT, 4, "is-wctype");
    CheckWideType(IsWctype, L'0', _HEX, 0x80, "is-wctype");
    CheckWideType(IsWctype, L'_', _PUNCT, 0x10, "is-wctype");
    CheckWideType(IsWctype, L' ', _BLANK, 0x40, "is-wctype");
    CheckWideType(IsWctype, WEOF, (wctype_t)(_ALPHA | _DIGIT | _SPACE | _PUNCT | _CONTROL | _BLANK | _HEX), 0, "is-wctype");
}

START_TEST(ctype_legacy)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    CONFIGTHREADLOCALE ConfigThreadLocale = (CONFIGTHREADLOCALE)GetProcAddress(Ucrt, "_configthreadlocale");
    char IncomingLocale[256];
    const char *CurrentLocale;
    const char *Restore;
    int PreviousConfig;
    int EnableResult;

    ok(ConfigThreadLocale != NULL, "_configthreadlocale export is missing\n");
    if (!ConfigThreadLocale)
        return;
    CurrentLocale = setlocale(LC_CTYPE, NULL);
    ok(CurrentLocale != NULL, "incoming LC_CTYPE query failed\n");
    if (!CurrentLocale)
        return;
    ok(strlen(CurrentLocale) < sizeof(IncomingLocale), "incoming LC_CTYPE is too long\n");
    if (strlen(CurrentLocale) >= sizeof(IncomingLocale))
        return;
    strcpy(IncomingLocale, CurrentLocale);

    PreviousConfig = ConfigThreadLocale(0);
    ok(PreviousConfig == _ENABLE_PER_THREAD_LOCALE || PreviousConfig == _DISABLE_PER_THREAD_LOCALE,
       "initial thread locale state %d\n", PreviousConfig);
    if (PreviousConfig != _ENABLE_PER_THREAD_LOCALE && PreviousConfig != _DISABLE_PER_THREAD_LOCALE)
        return;
    EnableResult = ConfigThreadLocale(_ENABLE_PER_THREAD_LOCALE);
    ok(EnableResult == PreviousConfig,
       "enable per-thread locale failed\n");
    if (EnableResult != PreviousConfig)
        return;
    Restore = setlocale(LC_CTYPE, "C");
    ok(Restore != NULL, "C locale setup failed\n");
    if (Restore == NULL)
    {
        ConfigThreadLocale(PreviousConfig);
        return;
    }

    RunCtypeLegacy();

    Restore = setlocale(LC_CTYPE, IncomingLocale);
    ok(Restore != NULL, "incoming LC_CTYPE restore failed\n");
    ok(ConfigThreadLocale(PreviousConfig) == _ENABLE_PER_THREAD_LOCALE,
       "thread locale state restore failed\n");
}
