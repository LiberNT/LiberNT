#include <apitest.h>
#include <locale.h>
#include <mbstring.h>

START_TEST(_ismbchira_l)
{
    static const struct
    {
        unsigned int Character;
        BOOL Expected;
        BOOL UseJapanese;
    } Cases[] =
    {
        {0x829f, TRUE, TRUE},
        {0x82a0, TRUE, TRUE},
        {0x82aa, TRUE, TRUE},
        {0x82cc, TRUE, TRUE},
        {0x82f1, TRUE, TRUE},
        {0x8341, FALSE, TRUE},
        {0x93fa, FALSE, TRUE},
        {0xb6, FALSE, TRUE},
        {0x41, FALSE, TRUE},
        {0x82a0, FALSE, FALSE},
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
        int Result = _ismbchira_l(Cases[Index].Character, Locale);

        ok((Result != 0) == Cases[Index].Expected,
           "Case %Iu, character %#x: expected %d, got %d\n",
           Index, Cases[Index].Character, Cases[Index].Expected, Result);
    }

    _free_locale(Japanese);
    _free_locale(CLocale);
}
