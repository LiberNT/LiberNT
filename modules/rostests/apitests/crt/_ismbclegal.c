#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>

static void
Check(unsigned int Ch, int ExpectedJapanese, int ExpectedC,
      _locale_t JapaneseLocale, _locale_t CLocale)
{
    ok_int(_ismbclegal_l(Ch, JapaneseLocale), ExpectedJapanese);
    ok_int(_ismbclegal_l(Ch, CLocale), ExpectedC);
}

START_TEST(_ismbclegal)
{
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int OriginalCodePage;

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    Check(0x8140, 1, 0, JapaneseLocale, CLocale);
    Check(0x817e, 1, 0, JapaneseLocale, CLocale);
    Check(0x8180, 1, 0, JapaneseLocale, CLocale);
    Check(0x81fc, 1, 0, JapaneseLocale, CLocale);
    Check(0x9f40, 1, 0, JapaneseLocale, CLocale);
    Check(0x9ffc, 1, 0, JapaneseLocale, CLocale);
    Check(0xe040, 1, 0, JapaneseLocale, CLocale);
    Check(0xe0fc, 1, 0, JapaneseLocale, CLocale);
    Check(0xfc40, 1, 0, JapaneseLocale, CLocale);
    Check(0xfcfc, 1, 0, JapaneseLocale, CLocale);

    Check(0x8040, 0, 0, JapaneseLocale, CLocale);
    Check(0xa040, 0, 0, JapaneseLocale, CLocale);
    Check(0xdf40, 0, 0, JapaneseLocale, CLocale);
    Check(0xfd40, 0, 0, JapaneseLocale, CLocale);
    Check(0x0040, 0, 0, JapaneseLocale, CLocale);

    Check(0x813f, 0, 0, JapaneseLocale, CLocale);
    Check(0x817f, 0, 0, JapaneseLocale, CLocale);
    Check(0x81fd, 0, 0, JapaneseLocale, CLocale);
    Check(0x81ff, 0, 0, JapaneseLocale, CLocale);
    Check(0x8100, 0, 0, JapaneseLocale, CLocale);
    Check(0x8200, 0, 0, JapaneseLocale, CLocale);

    Check(0x0081, 0, 0, JapaneseLocale, CLocale);
    Check(0x0000, 0, 0, JapaneseLocale, CLocale);
    Check(0xffff, 0, 0, JapaneseLocale, CLocale);
    Check(0x18140, 1, 0, JapaneseLocale, CLocale);
    Check(0x1008140, 1, 0, JapaneseLocale, CLocale);

    OriginalCodePage = _getmbcp();
    ok_int(_ismbclegal(0x8140), 0);
    ok_int(_setmbcp(932), 0);
    ok_int(_ismbclegal(0x8140), 1);
    ok_int(_ismbclegal(0x813f), 0);
    _setmbcp(OriginalCodePage);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
