#include <apitest.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

START_TEST(_wctomb_l)
{
    static const struct
    {
        wchar_t Character;
        BOOL UseUtf8;
        int Count;
        char Expected[3];
    } Cases[] =
    {
        {L'A', TRUE, 1, {'A'}},
        {0x00e9, TRUE, 2, {(char)0xc3, (char)0xa9}},
        {0x20ac, TRUE, 3, {(char)0xe2, (char)0x82, (char)0xac}},
        {0, TRUE, 1, {0}},
        {L'A', FALSE, 1, {'A'}},
        {0x00e9, FALSE, 1, {(char)0xe9}},
        {0x20ac, FALSE, -1, {0}},
    };
    _locale_t Utf8 = _create_locale(LC_CTYPE, ".UTF8");
    _locale_t CLocale = _create_locale(LC_CTYPE, "C");

    if (!Utf8 || !CLocale)
    {
        ok(FALSE, "Could not create both UTF-8 and C character locales\n");
        if (Utf8)
            _free_locale(Utf8);
        if (CLocale)
            _free_locale(CLocale);
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        char Output[8] = {'?', '?', '?', '?'};
        _locale_t Locale = Cases[Index].UseUtf8 ? Utf8 : CLocale;
        int Expected = Cases[Index].Count;
        int Count = _wctomb_l(Output, Cases[Index].Character, Locale);

        ok(Count == Expected && (Expected < 0 ||
           (memcmp(Output, Cases[Index].Expected, Expected) == 0 && Output[Expected] == '?')),
           "Case %Iu: expected %d output bytes and an unchanged following byte, got %d\n",
           Index, Expected, Count);
    }

    _free_locale(CLocale);
    _free_locale(Utf8);
}
