/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain multibyte byte classification
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

typedef struct { unsigned int Byte; int Alnum; int Alpha; int Blank; int Graph; int Print; int Punct; int Kalnum; int Kprint; int Kpunct; int Kana; int Error; } PB_ROW;
static const PB_ROW Rows[] =
{
    { 0x00, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0x09, 0, 0, 64, 0, 1, 0, 0, 0, 0, 0, 7 },
    { 0x0a, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0x0d, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0x1f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0x20, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 7 },
    { 0x21, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 7 },
    { 0x2f, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 7 },
    { 0x30, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0x39, 1, 0, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0x3a, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 7 },
    { 0x40, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 7 },
    { 0x41, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0x5a, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0x5f, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 7 },
    { 0x61, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0x7a, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0x7e, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 7 },
    { 0x7f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0x81, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0x9f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0xa0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0xa1, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 7 },
    { 0xb1, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0xdf, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 7 },
    { 0xe0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0xfc, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0xfd, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
    { 0xff, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7 },
};

START_TEST(mbstring_plainbyteclass)
{
    const char *LocaleName;
    int i;

    LocaleName = setlocale(LC_CTYPE, "Japanese_Japan.932");
    ok(LocaleName != NULL, "Japanese locale is unavailable\n");
    ok(_getmbcp() == 0, "_getmbcp returned %d\n", _getmbcp());
    ok(_ismbblead(0x82) == 0, "plain lead classification changed\n");
    for (i = 0; i < (int)(sizeof(Rows) / sizeof(Rows[0])); ++i)
    {
        unsigned int Byte;
        int Alnum, Alpha, Blank, Graph, Print, Punct;
        int Kalnum, Kprint, Kpunct, Kana;

        Byte = Rows[i].Byte;
        errno = 7;
        Alnum = _ismbbalnum(Byte);
        Alpha = _ismbbalpha(Byte);
        Blank = _ismbbblank(Byte);
        Graph = _ismbbgraph(Byte);
        Print = _ismbbprint(Byte);
        Punct = _ismbbpunct(Byte);
        Kalnum = _ismbbkalnum(Byte);
        Kprint = _ismbbkprint(Byte);
        Kpunct = _ismbbkpunct(Byte);
        Kana = _ismbbkana(Byte);
        ok(Alnum == Rows[i].Alnum, "row %d byte 0x%02x alnum %d expected %d\n", i, Byte, Alnum, Rows[i].Alnum);
        ok(Alpha == Rows[i].Alpha, "row %d byte 0x%02x alpha %d expected %d\n", i, Byte, Alpha, Rows[i].Alpha);
        ok(Blank == Rows[i].Blank, "row %d byte 0x%02x blank %d expected %d\n", i, Byte, Blank, Rows[i].Blank);
        ok(Graph == Rows[i].Graph, "row %d byte 0x%02x graph %d expected %d\n", i, Byte, Graph, Rows[i].Graph);
        ok(Print == Rows[i].Print, "row %d byte 0x%02x print %d expected %d\n", i, Byte, Print, Rows[i].Print);
        ok(Punct == Rows[i].Punct, "row %d byte 0x%02x punct %d expected %d\n", i, Byte, Punct, Rows[i].Punct);
        ok(Kalnum == Rows[i].Kalnum, "row %d byte 0x%02x kalnum %d expected %d\n", i, Byte, Kalnum, Rows[i].Kalnum);
        ok(Kprint == Rows[i].Kprint, "row %d byte 0x%02x kprint %d expected %d\n", i, Byte, Kprint, Rows[i].Kprint);
        ok(Kpunct == Rows[i].Kpunct, "row %d byte 0x%02x kpunct %d expected %d\n", i, Byte, Kpunct, Rows[i].Kpunct);
        ok(Kana == Rows[i].Kana, "row %d byte 0x%02x kana %d expected %d\n", i, Byte, Kana, Rows[i].Kana);
        ok(errno == Rows[i].Error, "row %d byte 0x%02x errno %d expected %d\n", i, Byte, errno, Rows[i].Error);
    }
    setlocale(LC_CTYPE, "C");
}
