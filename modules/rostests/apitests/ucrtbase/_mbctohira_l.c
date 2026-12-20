#include <apitest.h>
#include <locale.h>
#include <mbstring.h>

START_TEST(_mbctohira_l)
{
    static const struct
    {
        unsigned int Character;
        unsigned int Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0x8340, 0x829f, TRUE},
        {0x8341, 0x82a0, TRUE},
        {0x834b, 0x82aa, TRUE},
        {0x836d, 0x82cc, TRUE},
        {0x8390, 0x82ee, TRUE},
        {0x8393, 0x82f1, TRUE},
        {0x82a0, 0x82a0, TRUE},
        {0x41, 0x41, TRUE},
        {0xb6, 0xb6, TRUE},
        {0x8341, 0x8341, FALSE},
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
        unsigned int Result = _mbctohira_l(Cases[Index].Character, Locale);

        ok(Result == Cases[Index].Expected,
           "Case %Iu, character %#x: expected %#x, got %#x\n",
           Index, Cases[Index].Character, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
