#include <apitest.h>
#include <locale.h>
#include <mbstring.h>

START_TEST(_mbctokata_l)
{
    static const struct
    {
        unsigned int Character;
        unsigned int Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0x829f, 0x8340, TRUE},
        {0x82a0, 0x8341, TRUE},
        {0x82aa, 0x834b, TRUE},
        {0x82cc, 0x836d, TRUE},
        {0x82ee, 0x8390, TRUE},
        {0x82f1, 0x8393, TRUE},
        {0x8341, 0x8341, TRUE},
        {0x41, 0x41, TRUE},
        {0xb6, 0xb6, TRUE},
        {0x82a0, 0x82a0, FALSE},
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
        unsigned int Result = _mbctokata_l(Cases[Index].Character, Locale);

        ok(Result == Cases[Index].Expected,
           "Case %Iu, character %#x: expected %#x, got %#x\n",
           Index, Cases[Index].Character, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
