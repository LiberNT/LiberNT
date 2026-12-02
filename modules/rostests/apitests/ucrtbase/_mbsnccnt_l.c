#include <apitest.h>
#include <locale.h>
#include <mbstring.h>

START_TEST(_mbsnccnt_l)
{
    static const unsigned char Text[] = {'A', 0x82, 0xa0, 0xa6, 'B', 0x82, 0xa2, 0};
    static const struct
    {
        size_t Limit;
        size_t Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {1, 1, TRUE},
        {2, 1, TRUE},
        {3, 2, TRUE},
        {5, 4, TRUE},
        {6, 4, TRUE},
        {8, 5, TRUE},
        {2, 2, FALSE},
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
        size_t Result = _mbsnccnt_l(Text, Cases[Index].Limit, Locale);

        ok(Result == Cases[Index].Expected,
           "Case %Iu, limit %Iu: expected %Iu, got %Iu\n",
           Index, Cases[Index].Limit, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
