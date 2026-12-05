#include <apitest.h>
#include <locale.h>
#include <mbctype.h>

START_TEST(_ismbbgraph_l)
{
    static const struct
    {
        unsigned int Byte;
        BOOL Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0x09, FALSE, TRUE},
        {0x20, FALSE, TRUE},
        {0x21, TRUE, TRUE},
        {0x41, TRUE, TRUE},
        {0x7f, FALSE, TRUE},
        {0xa1, TRUE, TRUE},
        {0xdf, TRUE, TRUE},
        {0x20, FALSE, FALSE},
        {0xa1, FALSE, FALSE},
        {0xdf, FALSE, FALSE},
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
        int Result = _ismbbgraph_l(Cases[Index].Byte, Locale);

        ok((Result != 0) == Cases[Index].Expected,
           "Case %Iu, byte %#x: expected %d, got %d\n",
           Index, Cases[Index].Byte, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
