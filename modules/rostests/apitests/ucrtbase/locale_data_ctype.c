/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate narrow and wide ctype table accessors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <errno.h>
#include <locale.h>

static void CheckNarrowInitial(const unsigned short *Table, const char *Name)
{
    ok(Table[-1] == 0, "%s eof %u\n", Name, Table[-1]);
    ok(Table[0] == 32, "%s nul %u\n", Name, Table[0]);
    ok(Table['\t'] == 40, "%s tab %u\n", Name, Table['\t']);
    ok(Table[' '] == 72, "%s space %u\n", Name, Table[' ']);
    ok(Table['!'] == 16, "%s bang %u\n", Name, Table['!']);
    ok(Table['0'] == 132, "%s zero %u\n", Name, Table['0']);
    ok(Table['A'] == 129, "%s A %u\n", Name, Table['A']);
    ok(Table['G'] == 1, "%s G %u\n", Name, Table['G']);
    ok(Table['a'] == 130, "%s a %u\n", Name, Table['a']);
    ok(Table['g'] == 2, "%s g %u\n", Name, Table['g']);
    ok(Table[0x7f] == 32, "%s delete %u\n", Name, Table[0x7f]);
}

static void CheckWideInitial(const unsigned short *Table, const char *Name)
{
    ok(Table[-1] == 0, "%s eof %u\n", Name, Table[-1]);
    ok(Table[0] == 32, "%s nul %u\n", Name, Table[0]);
    ok(Table['\t'] == 40, "%s tab %u\n", Name, Table['\t']);
    ok(Table[' '] == 72, "%s space %u\n", Name, Table[' ']);
    ok(Table['!'] == 16, "%s bang %u\n", Name, Table['!']);
    ok(Table['0'] == 132, "%s zero %u\n", Name, Table['0']);
    ok(Table['A'] == 385, "%s A %u\n", Name, Table['A']);
    ok(Table['G'] == 257, "%s G %u\n", Name, Table['G']);
    ok(Table['a'] == 386, "%s a %u\n", Name, Table['a']);
    ok(Table['g'] == 258, "%s g %u\n", Name, Table['g']);
    ok(Table[0x7f] == 32, "%s delete %u\n", Name, Table[0x7f]);
}

START_TEST(locale_data_ctype)
{
    const unsigned short *Narrow = __pctype_func();
    const unsigned short *Wide = __pwctype_func();
    int Error;

    ok(Narrow != NULL, "narrow table null\n");
    ok(Wide != NULL, "wide table null\n");
    if (Narrow == NULL || Wide == NULL)
        return;

    errno = 7;
    ok(__pctype_func() == Narrow, "narrow pointer stable\n");
    ok(__pwctype_func() == Wide, "wide pointer stable\n");
    Error = errno;
    ok(Error == 7, "pointer errno %d\n", Error);

    CheckNarrowInitial(Narrow, "narrow-c");
    CheckWideInitial(Wide, "wide-c");

    ok(setlocale(LC_CTYPE, ".1252") != NULL, "set cp1252 locale\n");
    Narrow = __pctype_func();
    ok(Narrow != NULL, "cp1252 narrow table null\n");
    if (Narrow != NULL)
    {
        ok(Narrow[0xc4] == 769, "cp1252 A-umlaut %u\n", Narrow[0xc4]);
        ok(Narrow[0xe4] == 770, "cp1252 a-umlaut %u\n", Narrow[0xe4]);
        ok(Narrow[0xdf] == 770, "cp1252 sharp-s %u\n", Narrow[0xdf]);
        ok(Narrow['A'] == 897, "cp1252 A %u\n", Narrow['A']);
    }
    ok(setlocale(LC_CTYPE, "C") != NULL, "restore C locale\n");
}
