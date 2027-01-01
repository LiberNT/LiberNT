/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate locale-aware ctype masks and lead-byte classification
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>

static void RunMask(int C, int Mask, _locale_t Locale, int Expected, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Result = _isctype_l(C, Mask, Locale);
    Error = errno;
    ok(Result == Expected, "%s(%d, %d) result %d expected %d\n", Name, C, Mask, Result, Expected);
    ok(Error == 7, "%s(%d, %d) errno %d expected 7\n", Name, C, Mask, Error);
}

static void RunLead(int C, _locale_t Locale, int Expected, const char *Name)
{
    int Result;
    int Error;

    errno = 7;
    Result = _isleadbyte_l(C, Locale);
    Error = errno;
    ok(Result == Expected, "%s(%d) result %d expected %d\n", Name, C, Result, Expected);
    ok(Error == 7, "%s(%d) errno %d expected 7\n", Name, C, Error);
}

START_TEST(ctype_l_mask_lead)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");

    if (CLocale != NULL)
    {
        RunMask('A', 1, CLocale, 1, "c-mask-A-upper");
        RunMask('A', 2, CLocale, 0, "c-mask-A-lower");
        RunMask('A', 0x103, CLocale, 1, "c-mask-A-alpha");
        RunMask('a', 0x103, CLocale, 2, "c-mask-a-alpha");
        RunMask('0', 4, CLocale, 4, "c-mask-0-digit");
        RunMask('0', 0x84, CLocale, 132, "c-mask-0-digit-hex");
        RunMask('\t', 8, CLocale, 8, "c-mask-tab-space");
        RunMask('!', 16, CLocale, 16, "c-mask-bang-punct");
        RunMask(EOF, 0xffff, CLocale, 0, "c-mask-eof");
        RunMask(256, 0xffff, CLocale, 544, "c-mask-256");
        RunMask('A', 0, CLocale, 0, "c-mask-zero");

        RunLead(0x81, CLocale, 0, "c-lead-81");
        RunLead('A', CLocale, 0, "c-lead-A");
        RunLead(EOF, CLocale, 0, "c-lead-eof");
    }
    RunMask('A', 1, NULL, 1, "null-mask-A-upper");

    if (Japanese != NULL)
    {
        RunLead(0x81, Japanese, 0x8000, "cp932-lead-81");
        RunLead(0x9f, Japanese, 0x8000, "cp932-lead-9f");
        RunLead(0xe0, Japanese, 0x8000, "cp932-lead-e0");
        RunLead(0xfc, Japanese, 0x8000, "cp932-lead-fc");
        RunLead(0x80, Japanese, 0, "cp932-lead-80");
        RunLead(0xa0, Japanese, 0, "cp932-lead-a0");
        RunLead(0xdf, Japanese, 0, "cp932-lead-df");
        RunLead(0xfd, Japanese, 0, "cp932-lead-fd");
        RunLead('A', Japanese, 0, "cp932-lead-A");
        RunLead(EOF, Japanese, 0, "cp932-lead-eof");
    }

    if (CLocale != NULL)
        _free_locale(CLocale);
    if (Japanese != NULL)
        _free_locale(Japanese);
}
