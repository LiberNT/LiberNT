#include <apitest.h>
#include <locale.h>
#include <mbstring.h>

START_TEST(_mbsnextc_l)
{
    static const unsigned char Text[] = {'A', 0x82, 0xa0, 0xa6, 0x82, 0xa2, 0};
    static const struct
    {
        size_t Offset;
        unsigned int Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0, 'A', TRUE},
        {1, 0x82a0, TRUE},
        {3, 0xa6, TRUE},
        {4, 0x82a2, TRUE},
        {6, 0, TRUE},
        {0, 'A', FALSE},
        {1, 0x82, FALSE},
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
        unsigned int Result = _mbsnextc_l(Text + Cases[Index].Offset, Locale);

        ok(Result == Cases[Index].Expected,
           "Case %Iu: expected %#x, got %#x\n", Index, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
