#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
Check(unsigned int Ch, int ExpectedHira, int ExpectedKata,
      _locale_t JapaneseLocale, _locale_t CLocale)
{
    ok_int(_ismbchira_l(Ch, JapaneseLocale), ExpectedHira);
    ok_int(_ismbckata_l(Ch, JapaneseLocale), ExpectedKata);
    ok_int(_ismbchira_l(Ch, CLocale), 0);
    ok_int(_ismbckata_l(Ch, CLocale), 0);
}

static void
CheckCurrent(unsigned int Ch, int ExpectedHira, int ExpectedKata)
{
    ok_int(_ismbchira(Ch), ExpectedHira);
    ok_int(_ismbckata(Ch), ExpectedKata);
}

START_TEST(_ismbckana)
{
    static const struct {
        unsigned int Ch;
        int Hira;
        int Kata;
    } Cases[] = {
        { 'a', 0, 0 },
        { 0xa1, 0, 0 },
        { 0x829e, 0, 0 },
        { 0x829f, 1, 0 },
        { 0x82a0, 1, 0 },
        { 0x82f1, 1, 0 },
        { 0x82f2, 0, 0 },
        { 0x833f, 0, 0 },
        { 0x8340, 0, 1 },
        { 0x837e, 0, 1 },
        { 0x837f, 0, 0 },
        { 0x8380, 0, 1 },
        { 0x8396, 0, 1 },
        { 0x8397, 0, 0 },
        { 0x9f82, 0, 0 },
        { 0x4083, 0, 0 },
    };
    _locale_t JapaneseLocale, CLocale;
    int OriginalCodePage;
    size_t i;

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "Japanese _create_locale failed\n");
    ok(CLocale != NULL, "C _create_locale failed\n");
    if (!JapaneseLocale || !CLocale)
        return;

    for (i = 0; i < _countof(Cases); i++)
        Check(Cases[i].Ch, Cases[i].Hira, Cases[i].Kata, JapaneseLocale, CLocale);

    OriginalCodePage = _getmbcp();
    ok_int(_setmbcp(932), 0);
    for (i = 0; i < _countof(Cases); i++)
        CheckCurrent(Cases[i].Ch, Cases[i].Hira, Cases[i].Kata);

    _setmbcp(OriginalCodePage);
    ok(setlocale(LC_CTYPE, "C") != NULL, "setlocale failed\n");
    for (i = 0; i < _countof(Cases); i++)
        CheckCurrent(Cases[i].Ch, 0, 0);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
