/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test character case conversion behavior
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>

#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

static void CheckNarrowResult(const char *Label, int Result, int Expected)
{
    int Error = errno;

    ok(Result == Expected, "%s returned %x, expected %x\n",
       Label, (unsigned int)Result, (unsigned int)Expected);
    ok(Error == 7, "%s left errno %d\n", Label, Error);
}

static void CheckWideResult(const char *Label, wint_t Result, wint_t Expected)
{
    int Error = errno;

    ok(Result == Expected, "%s returned %x, expected %x\n",
       Label, (unsigned int)Result, (unsigned int)Expected);
    ok(Error == 7, "%s left errno %d\n", Label, Error);
}

#define CHECK_NARROW(Call, Expected) \
    do { errno = 7; CheckNarrowResult(#Call, (Call), (Expected)); } while (0)
#define CHECK_WIDE(Call, Expected) \
    do { errno = 7; CheckWideResult(#Call, (Call), (Expected)); } while (0)

static char *SaveCTypeLocale(void)
{
    const char *Current = setlocale(LC_CTYPE, NULL);
    char *Copy;

    if (!Current)
        return NULL;
    Copy = malloc(strlen(Current) + 1);
    if (Copy)
        strcpy(Copy, Current);
    return Copy;
}

static int RestoreCTypeLocale(const char *Saved)
{
    return setlocale(LC_CTYPE, Saved) != NULL;
}

static void CheckNarrowC(_locale_t CLocale, _locale_t Cp1252)
{
    CHECK_NARROW(tolower('A'), 'a');
    CHECK_NARROW(tolower('Z'), 'z');
    CHECK_NARROW(tolower('a'), 'a');
    CHECK_NARROW(tolower(0xc4), 0xc4);
    CHECK_NARROW(tolower('0'), '0');

    CHECK_NARROW(toupper('a'), 'A');
    CHECK_NARROW(toupper('z'), 'Z');
    CHECK_NARROW(toupper('A'), 'A');
    CHECK_NARROW(toupper(0xe4), 0xe4);
    CHECK_NARROW(toupper('!'), '!');

    CHECK_NARROW(_tolower('A'), 'a');
    CHECK_NARROW(_tolower('Z'), 'z');
    CHECK_NARROW(_toupper('a'), 'A');
    CHECK_NARROW(_toupper('z'), 'Z');

    CHECK_NARROW(_tolower_l('A', CLocale), 'a');
    CHECK_NARROW(_tolower_l(0xc4, CLocale), 0xc4);
    CHECK_NARROW(_tolower_l('0', CLocale), '0');
    CHECK_NARROW(_tolower_l(EOF, CLocale), EOF);
    CHECK_NARROW(_toupper_l('a', CLocale), 'A');
    CHECK_NARROW(_toupper_l(0xe4, CLocale), 0xe4);
    CHECK_NARROW(_toupper_l('!', CLocale), '!');
    CHECK_NARROW(_toupper_l(EOF, CLocale), EOF);

    CHECK_NARROW(_tolower_l('A', Cp1252), 'a');
    CHECK_NARROW(_tolower_l(0xc4, Cp1252), 0xe4);
    CHECK_NARROW(_tolower_l('0', Cp1252), '0');
    CHECK_NARROW(_tolower_l(EOF, Cp1252), EOF);
    CHECK_NARROW(_toupper_l('a', Cp1252), 'A');
    CHECK_NARROW(_toupper_l(0xe4, Cp1252), 0xc4);
    CHECK_NARROW(_toupper_l('!', Cp1252), '!');
    CHECK_NARROW(_toupper_l(EOF, Cp1252), EOF);
}

static void CheckNarrowCp1252(void)
{
    CHECK_NARROW(tolower('A'), 'a');
    CHECK_NARROW(tolower(0xc4), 0xe4);
    CHECK_NARROW(tolower('0'), '0');
    CHECK_NARROW(toupper('a'), 'A');
    CHECK_NARROW(toupper(0xe4), 0xc4);
    CHECK_NARROW(toupper('!'), '!');

    CHECK_NARROW(_tolower('A'), 'a');
    CHECK_NARROW(_toupper('a'), 'A');
}

static void CheckWideC(_locale_t CLocale, _locale_t Cp1252)
{
    CHECK_WIDE(towlower(L'A'), L'a');
    CHECK_WIDE(towlower(L'Z'), L'z');
    CHECK_WIDE(towlower(0x00c4), 0x00c4);
    CHECK_WIDE(towlower(0x03a3), 0x03a3);
    CHECK_WIDE(towlower(L'0'), L'0');
    CHECK_WIDE(towlower(WEOF), WEOF);

    CHECK_WIDE(towupper(L'a'), L'A');
    CHECK_WIDE(towupper(L'z'), L'Z');
    CHECK_WIDE(towupper(0x00e4), 0x00e4);
    CHECK_WIDE(towupper(0x03c3), 0x03c3);
    CHECK_WIDE(towupper(L'!'), L'!');
    CHECK_WIDE(towupper(WEOF), WEOF);

    CHECK_WIDE(_towlower_l(L'A', CLocale), L'a');
    CHECK_WIDE(_towlower_l(0x00c4, CLocale), 0x00c4);
    CHECK_WIDE(_towlower_l(0x03a3, CLocale), 0x03a3);
    CHECK_WIDE(_towlower_l(WEOF, CLocale), WEOF);
    CHECK_WIDE(_towupper_l(L'a', CLocale), L'A');
    CHECK_WIDE(_towupper_l(0x00e4, CLocale), 0x00e4);
    CHECK_WIDE(_towupper_l(0x03c3, CLocale), 0x03c3);
    CHECK_WIDE(_towupper_l(WEOF, CLocale), WEOF);

    CHECK_WIDE(_towlower_l(L'A', Cp1252), L'a');
    CHECK_WIDE(_towlower_l(0x00c4, Cp1252), 0x00e4);
    CHECK_WIDE(_towlower_l(0x0130, Cp1252), 0x0130);
    CHECK_WIDE(_towlower_l(0x03a3, Cp1252), 0x03c3);
    CHECK_WIDE(_towlower_l(WEOF, Cp1252), WEOF);
    CHECK_WIDE(_towupper_l(L'a', Cp1252), L'A');
    CHECK_WIDE(_towupper_l(0x00e4, Cp1252), 0x00c4);
    CHECK_WIDE(_towupper_l(0x0131, Cp1252), 0x0131);
    CHECK_WIDE(_towupper_l(0x03c3, Cp1252), 0x03a3);
    CHECK_WIDE(_towupper_l(WEOF, Cp1252), WEOF);
}

static void CheckWideCp1252(void)
{
    CHECK_WIDE(towlower(L'A'), L'a');
    CHECK_WIDE(towlower(0x00c4), 0x00e4);
    CHECK_WIDE(towlower(0x03a3), 0x03c3);
    CHECK_WIDE(towlower(WEOF), WEOF);
    CHECK_WIDE(towupper(L'a'), L'A');
    CHECK_WIDE(towupper(0x00e4), 0x00c4);
    CHECK_WIDE(towupper(0x03c3), 0x03a3);
    CHECK_WIDE(towupper(WEOF), WEOF);
}

START_TEST(character_case)
{
    char *SavedLocale = SaveCTypeLocale();
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Cp1252 = _create_locale(LC_CTYPE, ".1252");
    int Cp1252Selected;

    ok(SavedLocale != NULL, "failed to save the incoming LC_CTYPE locale\n");
    ok(CLocale != NULL, "failed to create the C locale\n");
    ok(Cp1252 != NULL, "failed to create the cp1252 locale\n");
    if (CLocale && Cp1252)
    {
        CheckNarrowC(CLocale, Cp1252);
        CheckWideC(CLocale, Cp1252);
    }

    if (SavedLocale)
    {
        Cp1252Selected = setlocale(LC_CTYPE, ".1252") != NULL;
        ok(Cp1252Selected, "failed to select cp1252\n");
        if (Cp1252Selected)
        {
            CheckNarrowCp1252();
            CheckWideCp1252();
        }
        ok(RestoreCTypeLocale(SavedLocale), "incoming LC_CTYPE locale restoration failed\n");
        free(SavedLocale);
    }

    if (CLocale)
        _free_locale(CLocale);
    if (Cp1252)
        _free_locale(Cp1252);
}
