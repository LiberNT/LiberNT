#include <apitest.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>

START_TEST(_wcsncoll_l)
{
    _locale_t CLocale = _create_locale(LC_COLLATE, "C");
    _locale_t English = _create_locale(LC_COLLATE, "en-US");
    _locale_t Swedish = _create_locale(LC_COLLATE, "sv-SE");
    const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
        size_t Count;
        _locale_t Locale;
        int Expected;
    } Cases[] =
    {
        {L"a", L"B", 1, CLocale, 1},
        {L"\x00e5", L"z", 1, English, -1},
        {L"\x00e5", L"z", 1, Swedish, 1},
        {L"z", L"\x00e5", 1, Swedish, -1},
        {L"\x00e5", L"z", 0, Swedish, 0},
        {L"az", L"ax", 1, English, 0},
        {L"az", L"ax", 2, English, 1},
    };

    if (!CLocale || !English || !Swedish)
    {
        ok(FALSE, "Could not create all three collation locales\n");
        if (Swedish)
            _free_locale(Swedish);
        if (English)
            _free_locale(English);
        if (CLocale)
            _free_locale(CLocale);
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = _wcsncoll_l(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count, Cases[Index].Locale);
        int Sign = (Result > 0) - (Result < 0);

        ok(Result != _NLSCMPERROR && Sign == Cases[Index].Expected,
           "Case %Iu: expected sign %d, got %d\n", Index, Cases[Index].Expected, Result);
    }

    _free_locale(Swedish);
    _free_locale(English);
    _free_locale(CLocale);
}
