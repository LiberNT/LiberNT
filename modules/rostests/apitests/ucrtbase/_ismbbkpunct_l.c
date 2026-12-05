#include <apitest.h>
#include <locale.h>
#include <mbctype.h>

START_TEST(_ismbbkpunct_l)
{
    static const struct
    {
        unsigned int Byte;
        BOOL Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0x2e, FALSE, TRUE},
        {0xa0, FALSE, TRUE},
        {0xa1, TRUE, TRUE},
        {0xa2, TRUE, TRUE},
        {0xa5, TRUE, TRUE},
        {0xa6, FALSE, TRUE},
        {0xdf, FALSE, TRUE},
        {0xe0, FALSE, TRUE},
        {0xa1, FALSE, FALSE},
        {0xa5, FALSE, FALSE},
    };
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t Japanese = _create_locale(LC_CTYPE, ".932");

    if (!CLocale || !Japanese)
    {
        ok(FALSE, "Could not create both character locales\n");
        if (Japanese)
            _free_locale(Japanese);
        if (CLocale)
            _free_locale(CLocale);
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        _locale_t Locale = Cases[Index].UseJapanese ? Japanese : CLocale;
        int Result = _ismbbkpunct_l(Cases[Index].Byte, Locale);

        ok((Result != 0) == Cases[Index].Expected,
           "Case %Iu, byte %#x: expected %d, got %d\n",
           Index, Cases[Index].Byte, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
