/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test locale-aware narrow character classification and conversion
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <ctype.h>
#include <locale.h>
#include <stdio.h>

static void CheckGermanLocale(_locale_t Locale, const char *Name)
{
    ok((_isalpha_l('A', Locale) != 0), "%s A alpha\n", Name);
    ok((_isupper_l('A', Locale) != 0), "%s A upper\n", Name);
    ok((_islower_l('a', Locale) != 0), "%s a lower\n", Name);
    ok((_isdigit_l('9', Locale) != 0), "%s 9 digit\n", Name);
    ok((_isspace_l(' ', Locale) != 0), "%s space space\n", Name);
    ok((_ispunct_l('!', Locale) != 0), "%s bang punct\n", Name);

    ok((_isalpha_l(0xc4, Locale) != 0), "%s A-umlaut alpha\n", Name);
    ok((_isupper_l(0xc4, Locale) != 0), "%s A-umlaut upper\n", Name);
    ok((_islower_l(0xc4, Locale) == 0), "%s A-umlaut not lower\n", Name);
    ok((_isalpha_l(0xe4, Locale) != 0), "%s a-umlaut alpha\n", Name);
    ok((_islower_l(0xe4, Locale) != 0), "%s a-umlaut lower\n", Name);
    ok((_isupper_l(0xe4, Locale) == 0), "%s a-umlaut not upper\n", Name);
    ok((_isalpha_l(0xdf, Locale) != 0), "%s sharp-s alpha\n", Name);
    ok((_islower_l(0xdf, Locale) != 0), "%s sharp-s lower\n", Name);

    ok(_tolower_l('A', Locale) == 'a', "%s A lower conversion\n", Name);
    ok(_toupper_l('a', Locale) == 'A', "%s a upper conversion\n", Name);
    ok(_tolower_l(0xc4, Locale) == 0xe4, "%s A-umlaut lower conversion\n", Name);
    ok(_toupper_l(0xe4, Locale) == 0xc4, "%s a-umlaut upper conversion\n", Name);
    ok(_tolower_l(EOF, Locale) == EOF, "%s EOF lower conversion\n", Name);
    ok(_toupper_l(EOF, Locale) == EOF, "%s EOF upper conversion\n", Name);
}

START_TEST(ctype_locale)
{
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t German = _create_locale(LC_CTYPE, "de-DE");
    _locale_t Cp1252 = _create_locale(LC_CTYPE, ".1252");

    ok(CLocale != NULL, "failed to create C locale\n");
    ok(German != NULL, "failed to create German locale\n");
    ok(Cp1252 != NULL, "failed to create CP1252 locale\n");

    if (CLocale != NULL)
    {
        ok((_isalpha_l(0xc4, CLocale) == 0), "C A-umlaut alpha\n");
        ok((_isalpha_l(0xe4, CLocale) == 0), "C a-umlaut alpha\n");
        ok((_isalpha_l(0xdf, CLocale) == 0), "C sharp-s alpha\n");
        ok(_tolower_l(0xc4, CLocale) == 0xc4, "C A-umlaut lower conversion\n");
        ok(_toupper_l(0xe4, CLocale) == 0xe4, "C a-umlaut upper conversion\n");
        ok(_tolower_l('A', NULL) == 'a', "null locale lower conversion\n");
        ok(_toupper_l('a', NULL) == 'A', "null locale upper conversion\n");
        ok((_isalpha_l('A', NULL) != 0), "null locale alpha\n");
    }
    if (German != NULL)
        CheckGermanLocale(German, "de-DE");
    if (Cp1252 != NULL)
        CheckGermanLocale(Cp1252, "CP1252");

    if (CLocale != NULL)
        _free_locale(CLocale);
    if (German != NULL)
        _free_locale(German);
    if (Cp1252 != NULL)
        _free_locale(Cp1252);
}
