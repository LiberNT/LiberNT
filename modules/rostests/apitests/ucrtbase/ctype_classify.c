/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test narrow character classification in the initial locale
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>

#define CLASS_ALPHA    0x0001
#define CLASS_UPPER    0x0002
#define CLASS_LOWER    0x0004
#define CLASS_DIGIT    0x0008
#define CLASS_XDIGIT   0x0010
#define CLASS_SPACE    0x0020
#define CLASS_PUNCT    0x0040
#define CLASS_BLANK    0x0080
#define CLASS_ALNUM    0x0100
#define CLASS_PRINT    0x0200
#define CLASS_GRAPH    0x0400
#define CLASS_CNTRL    0x0800

static void CheckClasses(int C, unsigned int Expected)
{
    ok((isalpha(C) != 0) == ((Expected & CLASS_ALPHA) != 0), "%d isalpha\n", C);
    ok((isupper(C) != 0) == ((Expected & CLASS_UPPER) != 0), "%d isupper\n", C);
    ok((islower(C) != 0) == ((Expected & CLASS_LOWER) != 0), "%d islower\n", C);
    ok((isdigit(C) != 0) == ((Expected & CLASS_DIGIT) != 0), "%d isdigit\n", C);
    ok((isxdigit(C) != 0) == ((Expected & CLASS_XDIGIT) != 0), "%d isxdigit\n", C);
    ok((isspace(C) != 0) == ((Expected & CLASS_SPACE) != 0), "%d isspace\n", C);
    ok((ispunct(C) != 0) == ((Expected & CLASS_PUNCT) != 0), "%d ispunct\n", C);
    ok((isblank(C) != 0) == ((Expected & CLASS_BLANK) != 0), "%d isblank\n", C);
    ok((isalnum(C) != 0) == ((Expected & CLASS_ALNUM) != 0), "%d isalnum\n", C);
    ok((isprint(C) != 0) == ((Expected & CLASS_PRINT) != 0), "%d isprint\n", C);
    ok((isgraph(C) != 0) == ((Expected & CLASS_GRAPH) != 0), "%d isgraph\n", C);
    ok((iscntrl(C) != 0) == ((Expected & CLASS_CNTRL) != 0), "%d iscntrl\n", C);
}

START_TEST(ctype_classify)
{
    static const struct
    {
        int C;
        unsigned int Classes;
    } Cases[] =
    {
        { -2, 0 },
        { -1, 0 },
        { 0, CLASS_CNTRL },
        { '\t', CLASS_CNTRL | CLASS_SPACE | CLASS_BLANK },
        { '\n', CLASS_CNTRL | CLASS_SPACE },
        { '\r', CLASS_CNTRL | CLASS_SPACE },
        { ' ', CLASS_SPACE | CLASS_BLANK | CLASS_PRINT },
        { '!', CLASS_PUNCT | CLASS_PRINT | CLASS_GRAPH },
        { '0', CLASS_DIGIT | CLASS_XDIGIT | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { '9', CLASS_DIGIT | CLASS_XDIGIT | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { '@', CLASS_PUNCT | CLASS_PRINT | CLASS_GRAPH },
        { 'A', CLASS_ALPHA | CLASS_UPPER | CLASS_XDIGIT | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { 'F', CLASS_ALPHA | CLASS_UPPER | CLASS_XDIGIT | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { 'G', CLASS_ALPHA | CLASS_UPPER | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { 'Z', CLASS_ALPHA | CLASS_UPPER | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { '_', CLASS_PUNCT | CLASS_PRINT | CLASS_GRAPH },
        { 'a', CLASS_ALPHA | CLASS_LOWER | CLASS_XDIGIT | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { 'f', CLASS_ALPHA | CLASS_LOWER | CLASS_XDIGIT | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { 'g', CLASS_ALPHA | CLASS_LOWER | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { 'z', CLASS_ALPHA | CLASS_LOWER | CLASS_ALNUM | CLASS_PRINT | CLASS_GRAPH },
        { 0x7f, CLASS_CNTRL },
        { 0x80, 0 },
        { 0xc4, 0 },
        { 0xdf, 0 },
        { 0xe4, 0 },
        { 256, 0 },
        { 300, 0 },
    };

    for (unsigned int i = 0; i < _countof(Cases); ++i)
        CheckClasses(Cases[i].C, Cases[i].Classes);
}
