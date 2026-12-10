/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test Japanese multibyte byte classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef struct { unsigned int Locale; unsigned int Byte; int Kalnum; int Kprint; int Kpunct; int Kana; int Error; } KB_ROW;
static const KB_ROW Rows[] =
{
    { 0, 0x00, 0, 0, 0, 0, 7 },
    { 0, 0x09, 0, 0, 0, 0, 7 },
    { 0, 0x0a, 0, 0, 0, 0, 7 },
    { 0, 0x0d, 0, 0, 0, 0, 7 },
    { 0, 0x1f, 0, 0, 0, 0, 7 },
    { 0, 0x20, 0, 0, 0, 0, 7 },
    { 0, 0x21, 0, 0, 0, 0, 7 },
    { 0, 0x2f, 0, 0, 0, 0, 7 },
    { 0, 0x30, 0, 0, 0, 0, 7 },
    { 0, 0x39, 0, 0, 0, 0, 7 },
    { 0, 0x3a, 0, 0, 0, 0, 7 },
    { 0, 0x40, 0, 0, 0, 0, 7 },
    { 0, 0x41, 0, 0, 0, 0, 7 },
    { 0, 0x5a, 0, 0, 0, 0, 7 },
    { 0, 0x5f, 0, 0, 0, 0, 7 },
    { 0, 0x61, 0, 0, 0, 0, 7 },
    { 0, 0x7a, 0, 0, 0, 0, 7 },
    { 0, 0x7e, 0, 0, 0, 0, 7 },
    { 0, 0x7f, 0, 0, 0, 0, 7 },
    { 0, 0x80, 0, 0, 0, 0, 7 },
    { 0, 0x81, 0, 0, 0, 0, 7 },
    { 0, 0x9f, 0, 0, 0, 0, 7 },
    { 0, 0xa0, 0, 0, 0, 0, 7 },
    { 0, 0xa1, 0, 0, 0, 0, 7 },
    { 0, 0xb1, 0, 0, 0, 0, 7 },
    { 0, 0xdf, 0, 0, 0, 0, 7 },
    { 0, 0xe0, 0, 0, 0, 0, 7 },
    { 0, 0xfc, 0, 0, 0, 0, 7 },
    { 0, 0xfd, 0, 0, 0, 0, 7 },
    { 0, 0xff, 0, 0, 0, 0, 7 },
    { 1, 0x00, 0, 0, 0, 0, 7 },
    { 1, 0x09, 0, 0, 0, 0, 7 },
    { 1, 0x0a, 0, 0, 0, 0, 7 },
    { 1, 0x0d, 0, 0, 0, 0, 7 },
    { 1, 0x1f, 0, 0, 0, 0, 7 },
    { 1, 0x20, 0, 0, 0, 0, 7 },
    { 1, 0x21, 0, 0, 0, 0, 7 },
    { 1, 0x2f, 0, 0, 0, 0, 7 },
    { 1, 0x30, 0, 0, 0, 0, 7 },
    { 1, 0x39, 0, 0, 0, 0, 7 },
    { 1, 0x3a, 0, 0, 0, 0, 7 },
    { 1, 0x40, 0, 0, 0, 0, 7 },
    { 1, 0x41, 0, 0, 0, 0, 7 },
    { 1, 0x5a, 0, 0, 0, 0, 7 },
    { 1, 0x5f, 0, 0, 0, 0, 7 },
    { 1, 0x61, 0, 0, 0, 0, 7 },
    { 1, 0x7a, 0, 0, 0, 0, 7 },
    { 1, 0x7e, 0, 0, 0, 0, 7 },
    { 1, 0x7f, 0, 0, 0, 0, 7 },
    { 1, 0x80, 0, 0, 0, 0, 7 },
    { 1, 0x81, 0, 0, 0, 0, 7 },
    { 1, 0x9f, 0, 0, 0, 0, 7 },
    { 1, 0xa0, 0, 0, 0, 0, 7 },
    { 1, 0xa1, 0, 1, 1, 1, 7 },
    { 1, 0xb1, 1, 1, 0, 1, 7 },
    { 1, 0xdf, 1, 1, 0, 1, 7 },
    { 1, 0xe0, 0, 0, 0, 0, 7 },
    { 1, 0xfc, 0, 0, 0, 0, 7 },
    { 1, 0xfd, 0, 0, 0, 0, 7 },
    { 1, 0xff, 0, 0, 0, 0, 7 },
};

START_TEST(mbstring_kanabyteclass)
{
    _locale_t CLocale;
    _locale_t Japanese;
    int i;

    CLocale = _create_locale(LC_CTYPE, "C");
    Japanese = _create_locale(LC_CTYPE, ".932");
    ok(CLocale != NULL, "C locale is null\n");
    ok(Japanese != NULL, "Japanese locale is null\n");
    if (!CLocale || !Japanese)
        return;
    for (i = 0; i < (int)(sizeof(Rows) / sizeof(Rows[0])); ++i)
    {
        _locale_t Locale;
        unsigned int Byte;
        int Kalnum, Kprint, Kpunct, Kana;

        Locale = Rows[i].Locale ? Japanese : CLocale;
        Byte = Rows[i].Byte;
        errno = 7;
        Kalnum = _ismbbkalnum_l(Byte, Locale);
        Kprint = _ismbbkprint_l(Byte, Locale);
        Kpunct = _ismbbkpunct_l(Byte, Locale);
        Kana = _ismbbkana_l(Byte, Locale);
        ok(Kalnum == Rows[i].Kalnum, "row %d byte 0x%02x kalnum %d expected %d\n", i, Byte, Kalnum, Rows[i].Kalnum);
        ok(Kprint == Rows[i].Kprint, "row %d byte 0x%02x kprint %d expected %d\n", i, Byte, Kprint, Rows[i].Kprint);
        ok(Kpunct == Rows[i].Kpunct, "row %d byte 0x%02x kpunct %d expected %d\n", i, Byte, Kpunct, Rows[i].Kpunct);
        ok(Kana == Rows[i].Kana, "row %d byte 0x%02x kana %d expected %d\n", i, Byte, Kana, Rows[i].Kana);
        ok(errno == Rows[i].Error, "row %d byte 0x%02x errno %d expected %d\n", i, Byte, errno, Rows[i].Error);
    }
    _free_locale(Japanese);
    _free_locale(CLocale);
}
