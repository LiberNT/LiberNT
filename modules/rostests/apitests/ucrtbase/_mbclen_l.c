#include <apitest.h>
#include <locale.h>
#include <mbstring.h>

START_TEST(_mbclen_l)
{
    static const unsigned char Text[] = {'A', 0x82, 0xa0, 0xa6, 0x82, 0xa2, 'B', 0};
    static const struct
    {
        size_t Offset;
        size_t Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0, 1, TRUE},
        {1, 2, TRUE},
        {3, 1, TRUE},
        {4, 2, TRUE},
        {6, 1, TRUE},
        {0, 1, FALSE},
        {6, 1, FALSE},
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
        size_t Result = _mbclen_l(Text + Cases[Index].Offset, Locale);

        ok(Result == Cases[Index].Expected,
           "Case %Iu: expected %Iu bytes, got %Iu\n", Index, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
