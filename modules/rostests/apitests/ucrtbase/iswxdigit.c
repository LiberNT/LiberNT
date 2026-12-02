/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover wide character classification with iswxdigit
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <locale.h>
#include <string.h>
#include <wctype.h>

START_TEST(iswxdigit)
{
    static const struct
    {
        wint_t value;
        BOOL digit;
    } cases[] =
    {
        {L'0', TRUE},
        {L'9', TRUE},
        {L'A', TRUE},
        {L'F', TRUE},
        {L'a', TRUE},
        {L'f', TRUE},
        {L'/', FALSE},
        {L':', FALSE},
        {L'@', FALSE},
        {L'G', FALSE},
        {L'`', FALSE},
        {L'g', FALSE},
        {0xff10, TRUE},
        {0xff21, TRUE},
        {0xff41, TRUE},
        {WEOF, FALSE},
    };

    const char *locale = setlocale(LC_CTYPE, NULL);
    BOOL cLocale = locale && !strcmp(locale, "C");
    ok(cLocale, "Expected the C character classification locale\n");
    if (!cLocale)
        return;

    for (unsigned int i = 0; i < _countof(cases); ++i)
    {
        int result = (iswxdigit)(cases[i].value);
        ok((result != 0) == cases[i].digit, "Case %u returned %#x\n", i, (unsigned int)result);
    }
}
