/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test multibyte lead and trail byte classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>

typedef struct { unsigned int Locale; unsigned int Byte; int Lead; int Trail; int Error; } LT_ROW;
static const LT_ROW Rows[] =
{
    { 0, 0x00, 0, 0, 7 },
    { 0, 0x01, 0, 0, 7 },
    { 0, 0x09, 0, 0, 7 },
    { 0, 0x1f, 0, 0, 7 },
    { 0, 0x20, 0, 0, 7 },
    { 0, 0x21, 0, 0, 7 },
    { 0, 0x30, 0, 0, 7 },
    { 0, 0x41, 0, 0, 7 },
    { 0, 0x61, 0, 0, 7 },
    { 0, 0x7e, 0, 0, 7 },
    { 0, 0x7f, 0, 0, 7 },
    { 0, 0x80, 0, 0, 7 },
    { 0, 0x81, 0, 0, 7 },
    { 0, 0x9f, 0, 0, 7 },
    { 0, 0xa0, 0, 0, 7 },
    { 0, 0xa1, 0, 0, 7 },
    { 0, 0xdf, 0, 0, 7 },
    { 0, 0xe0, 0, 0, 7 },
    { 0, 0xfc, 0, 0, 7 },
    { 0, 0xfd, 0, 0, 7 },
    { 0, 0xfe, 0, 0, 7 },
    { 0, 0xff, 0, 0, 7 },
    { 0, 0x3f, 0, 0, 7 },
    { 0, 0x40, 0, 0, 7 },
    { 0, 0x7d, 0, 0, 7 },
    { 0, 0x7e, 0, 0, 7 },
    { 0, 0x7f, 0, 0, 7 },
    { 0, 0x80, 0, 0, 7 },
    { 0, 0xfb, 0, 0, 7 },
    { 0, 0xfc, 0, 0, 7 },
    { 1, 0x00, 0, 0, 7 },
    { 1, 0x01, 0, 0, 7 },
    { 1, 0x09, 0, 0, 7 },
    { 1, 0x1f, 0, 0, 7 },
    { 1, 0x20, 0, 0, 7 },
    { 1, 0x21, 0, 0, 7 },
    { 1, 0x30, 0, 0, 7 },
    { 1, 0x41, 0, 1, 7 },
    { 1, 0x61, 0, 1, 7 },
    { 1, 0x7e, 0, 1, 7 },
    { 1, 0x7f, 0, 0, 7 },
    { 1, 0x80, 0, 1, 7 },
    { 1, 0x81, 1, 1, 7 },
    { 1, 0x9f, 1, 1, 7 },
    { 1, 0xa0, 0, 1, 7 },
    { 1, 0xa1, 0, 1, 7 },
    { 1, 0xdf, 0, 1, 7 },
    { 1, 0xe0, 1, 1, 7 },
    { 1, 0xfc, 1, 1, 7 },
    { 1, 0xfd, 0, 0, 7 },
    { 1, 0xfe, 0, 0, 7 },
    { 1, 0xff, 0, 0, 7 },
    { 1, 0x3f, 0, 0, 7 },
    { 1, 0x40, 0, 1, 7 },
    { 1, 0x7d, 0, 1, 7 },
    { 1, 0x7e, 0, 1, 7 },
    { 1, 0x7f, 0, 0, 7 },
    { 1, 0x80, 0, 1, 7 },
    { 1, 0xfb, 1, 1, 7 },
    { 1, 0xfc, 1, 1, 7 },
    { 2, 0x00, 0, 0, 7 },
    { 2, 0x01, 0, 0, 7 },
    { 2, 0x09, 0, 0, 7 },
    { 2, 0x1f, 0, 0, 7 },
    { 2, 0x20, 0, 0, 7 },
    { 2, 0x21, 0, 0, 7 },
    { 2, 0x30, 0, 0, 7 },
    { 2, 0x41, 0, 0, 7 },
    { 2, 0x61, 0, 0, 7 },
    { 2, 0x7e, 0, 0, 7 },
    { 2, 0x7f, 0, 0, 7 },
    { 2, 0x80, 0, 0, 7 },
    { 2, 0x81, 0, 0, 7 },
    { 2, 0x9f, 0, 0, 7 },
    { 2, 0xa0, 0, 0, 7 },
    { 2, 0xa1, 0, 0, 7 },
    { 2, 0xdf, 0, 0, 7 },
    { 2, 0xe0, 0, 0, 7 },
    { 2, 0xfc, 0, 0, 7 },
    { 2, 0xfd, 0, 0, 7 },
    { 2, 0xfe, 0, 0, 7 },
    { 2, 0xff, 0, 0, 7 },
    { 2, 0x3f, 0, 0, 7 },
    { 2, 0x40, 0, 0, 7 },
    { 2, 0x7d, 0, 0, 7 },
    { 2, 0x7e, 0, 0, 7 },
    { 2, 0x7f, 0, 0, 7 },
    { 2, 0x80, 0, 0, 7 },
    { 2, 0xfb, 0, 0, 7 },
    { 2, 0xfc, 0, 0, 7 },
};

START_TEST(mbstring_leadtrail)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");
    _locale_t Utf8 = _create_locale(LC_CTYPE, ".UTF-8");
    _locale_t Locales[3] = { CLocale, Japanese, Utf8 };
    unsigned int Index;

    ok(CLocale != NULL, "C locale creation failed\n");
    ok(Japanese != NULL, "CP932 locale creation failed\n");
    ok(Utf8 != NULL, "UTF-8 locale creation failed\n");
    if (!CLocale || !Japanese || !Utf8)
        return;

    for (Index = 0; Index < ARRAYSIZE(Rows); ++Index)
    {
        int Lead;
        int Trail;
        int Error;

        errno = 7;
        Lead = _ismbblead_l(Rows[Index].Byte, Locales[Rows[Index].Locale]);
        Trail = _ismbbtrail_l(Rows[Index].Byte, Locales[Rows[Index].Locale]);
        Error = errno;
        ok(Lead == Rows[Index].Lead, "Row %u: expected lead %d, got %d\n", Index, Rows[Index].Lead, Lead);
        ok(Trail == Rows[Index].Trail, "Row %u: expected trail %d, got %d\n", Index, Rows[Index].Trail, Trail);
        ok(Error == Rows[Index].Error, "Row %u: expected errno %d, got %d\n", Index, Rows[Index].Error, Error);
    }

    _free_locale(Utf8);
    _free_locale(Japanese);
    _free_locale(CLocale);
}
