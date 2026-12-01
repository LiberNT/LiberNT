#include <apitest.h>
#include <locale.h>
#include <string.h>

START_TEST(_strncoll_l)
{
    _locale_t CLocale = _create_locale(LC_COLLATE, "C");
    _locale_t English = _create_locale(LC_COLLATE, "en-US");
    const struct
    {
        const char *Left;
        const char *Right;
        size_t Count;
        _locale_t Locale;
        int Expected;
    } Cases[] =
    {
        {"a", "B", 0, CLocale, 0},
        {"a", "B", 0, English, 0},
        {"a", "B", 1, CLocale, 1},
        {"a", "B", 1, English, -1},
        {"AbX", "AbY", 2, English, 0},
        {"AbX", "AbY", 3, English, -1},
        {"ABC", "AB", 3, CLocale, 1},
    };

    if (!CLocale || !English)
    {
        ok(FALSE, "Could not create both collation locales\n");
        if (English)
            _free_locale(English);
        if (CLocale)
            _free_locale(CLocale);
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = _strncoll_l(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count, Cases[Index].Locale);
        int Sign = (Result > 0) - (Result < 0);

        ok(Result != _NLSCMPERROR && Sign == Cases[Index].Expected,
           "Case %Iu: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }

    _free_locale(English);
    _free_locale(CLocale);
}
