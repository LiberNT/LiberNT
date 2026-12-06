#include <apitest.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>

START_TEST(_wcslwr_s_l)
{
    static const struct
    {
        wchar_t Input[4];
        wchar_t Expected[4];
        size_t Size;
        BOOL UseEnglish;
    } Cases[] =
    {
        {L"", L"", 1, TRUE},
        {L"Ab", L"ab", 3, FALSE},
        {L"aB", L"ab", 3, TRUE},
        {{0x00c9, L'A', 0}, {0x00c9, L'a', 0}, 3, FALSE},
        {{0x00c9, L'A', 0}, {0x00e9, L'a', 0}, 3, TRUE},
        {{0x00e9, 0}, {0x00e9, 0}, 2, TRUE},
        {L"A-9", L"a-9", 4, TRUE},
    };
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");
    _locale_t English = _create_locale(LC_CTYPE, "en-US");

    if (!CLocale || !English)
    {
        ok(FALSE, "Could not create both character locales\n");
        if (English)
            _free_locale(English);
        if (CLocale)
            _free_locale(CLocale);
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        wchar_t Text[5];
        size_t Size = Cases[Index].Size;
        _locale_t Locale = Cases[Index].UseEnglish ? English : CLocale;
        errno_t Result;

        memcpy(Text, Cases[Index].Input, sizeof(Cases[Index].Input));
        Text[Size] = L'!';
        Result = _wcslwr_s_l(Text, Size, Locale);
        ok(Result == 0 && memcmp(Text, Cases[Index].Expected, Size * sizeof(Text[0])) == 0 && Text[Size] == L'!',
           "Case %Iu: unexpected lowercasing, result %d, first unit U+%04x\n",
           Index, Result, (unsigned int)Text[0]);
    }

    _free_locale(English);
    _free_locale(CLocale);
}
