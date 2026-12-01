#include <apitest.h>
#include <locale.h>
#include <mbstring.h>

START_TEST(_mbsdec_l)
{
    static const unsigned char Text[] = {'A', 0x82, 0xa0, 'B', 0x82, 0xa2, 0};
    static const struct
    {
        size_t Offset;
        size_t Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {1, 0, TRUE},
        {3, 1, TRUE},
        {4, 3, TRUE},
        {6, 4, TRUE},
        {3, 2, FALSE},
        {6, 5, FALSE},
        {4, 3, FALSE},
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
        const unsigned char *Result = _mbsdec_l(Text, Text + Cases[Index].Offset, Locale);

        ok(Result == Text + Cases[Index].Expected,
           "Case %Iu: expected the previous character at offset %Iu, got %p\n",
           Index, Cases[Index].Expected, (const void *)Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
