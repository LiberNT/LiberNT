/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test general multibyte byte classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef struct { unsigned int Locale; unsigned int Byte; int Alnum; int Alpha; int Blank; int Graph; int Print; int Punct; int Error; } BC_ROW;
static const BC_ROW Rows[] =
{
    { 0, 0x00, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0x09, 0, 0, 64, 0, 0, 0, 7 },
    { 0, 0x0a, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0x0d, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0x1f, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0x20, 0, 0, 1, 0, 1, 0, 7 },
    { 0, 0x21, 0, 0, 0, 1, 1, 1, 7 },
    { 0, 0x2f, 0, 0, 0, 1, 1, 1, 7 },
    { 0, 0x30, 1, 0, 0, 1, 1, 0, 7 },
    { 0, 0x39, 1, 0, 0, 1, 1, 0, 7 },
    { 0, 0x3a, 0, 0, 0, 1, 1, 1, 7 },
    { 0, 0x40, 0, 0, 0, 1, 1, 1, 7 },
    { 0, 0x41, 1, 1, 0, 1, 1, 0, 7 },
    { 0, 0x5a, 1, 1, 0, 1, 1, 0, 7 },
    { 0, 0x5f, 0, 0, 0, 1, 1, 1, 7 },
    { 0, 0x61, 1, 1, 0, 1, 1, 0, 7 },
    { 0, 0x7a, 1, 1, 0, 1, 1, 0, 7 },
    { 0, 0x7e, 0, 0, 0, 1, 1, 1, 7 },
    { 0, 0x7f, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0x80, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0x81, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0x9f, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xa0, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xa1, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xb1, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xdf, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xe0, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xfc, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xfd, 0, 0, 0, 0, 0, 0, 7 },
    { 0, 0xff, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x00, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x09, 0, 0, 64, 0, 1, 0, 7 },
    { 1, 0x0a, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x0d, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x1f, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x20, 0, 0, 1, 0, 1, 0, 7 },
    { 1, 0x21, 0, 0, 0, 1, 1, 1, 7 },
    { 1, 0x2f, 0, 0, 0, 1, 1, 1, 7 },
    { 1, 0x30, 1, 0, 0, 1, 1, 0, 7 },
    { 1, 0x39, 1, 0, 0, 1, 1, 0, 7 },
    { 1, 0x3a, 0, 0, 0, 1, 1, 1, 7 },
    { 1, 0x40, 0, 0, 0, 1, 1, 1, 7 },
    { 1, 0x41, 1, 1, 0, 1, 1, 0, 7 },
    { 1, 0x5a, 1, 1, 0, 1, 1, 0, 7 },
    { 1, 0x5f, 0, 0, 0, 1, 1, 1, 7 },
    { 1, 0x61, 1, 1, 0, 1, 1, 0, 7 },
    { 1, 0x7a, 1, 1, 0, 1, 1, 0, 7 },
    { 1, 0x7e, 0, 0, 0, 1, 1, 1, 7 },
    { 1, 0x7f, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x80, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x81, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0x9f, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0xa0, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0xa1, 0, 0, 1, 1, 1, 1, 7 },
    { 1, 0xb1, 1, 1, 0, 1, 1, 0, 7 },
    { 1, 0xdf, 1, 1, 0, 1, 1, 0, 7 },
    { 1, 0xe0, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0xfc, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0xfd, 0, 0, 0, 0, 0, 0, 7 },
    { 1, 0xff, 0, 0, 0, 0, 0, 0, 7 },
};

START_TEST(mbstring_byteclass)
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
        int Alnum, Alpha, Blank, Graph, Print, Punct;

        Locale = Rows[i].Locale ? Japanese : CLocale;
        Byte = Rows[i].Byte;
        errno = 7;
        Alnum = _ismbbalnum_l(Byte, Locale);
        Alpha = _ismbbalpha_l(Byte, Locale);
        Blank = _ismbbblank_l(Byte, Locale);
        Graph = _ismbbgraph_l(Byte, Locale);
        Print = _ismbbprint_l(Byte, Locale);
        Punct = _ismbbpunct_l(Byte, Locale);
        ok(Alnum == Rows[i].Alnum, "row %d byte 0x%02x alnum %d expected %d\n", i, Byte, Alnum, Rows[i].Alnum);
        ok(Alpha == Rows[i].Alpha, "row %d byte 0x%02x alpha %d expected %d\n", i, Byte, Alpha, Rows[i].Alpha);
        ok(Blank == Rows[i].Blank, "row %d byte 0x%02x blank %d expected %d\n", i, Byte, Blank, Rows[i].Blank);
        ok(Graph == Rows[i].Graph, "row %d byte 0x%02x graph %d expected %d\n", i, Byte, Graph, Rows[i].Graph);
        ok(Print == Rows[i].Print, "row %d byte 0x%02x print %d expected %d\n", i, Byte, Print, Rows[i].Print);
        ok(Punct == Rows[i].Punct, "row %d byte 0x%02x punct %d expected %d\n", i, Byte, Punct, Rows[i].Punct);
        ok(errno == Rows[i].Error, "row %d byte 0x%02x errno %d expected %d\n", i, Byte, errno, Rows[i].Error);
    }
    _free_locale(Japanese);
    _free_locale(CLocale);
}
