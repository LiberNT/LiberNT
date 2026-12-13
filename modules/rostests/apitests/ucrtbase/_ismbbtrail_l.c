#include <apitest.h>
#include <locale.h>
#include <mbctype.h>

START_TEST(_ismbbtrail_l)
{
    static const struct
    {
        unsigned int Byte;
        BOOL Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0x3f, FALSE, TRUE},
        {0x40, TRUE, TRUE},
        {0x7e, TRUE, TRUE},
        {0x7f, FALSE, TRUE},
        {0x80, TRUE, TRUE},
        {0xed, TRUE, TRUE},
        {0xfc, TRUE, TRUE},
        {0xfd, FALSE, TRUE},
        {0x40, FALSE, FALSE},
        {0x80, FALSE, FALSE},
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
        int Result = _ismbbtrail_l(Cases[Index].Byte, Locale);

        ok((Result != 0) == Cases[Index].Expected,
           "Case %Iu, byte %#x: expected %d, got %d\n",
           Index, Cases[Index].Byte, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
