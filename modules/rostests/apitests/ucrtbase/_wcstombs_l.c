#include <apitest.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

START_TEST(_wcstombs_l)
{
    static const wchar_t Wide[] = {L'A', 0x00e9, 0x20ac, 0};
    static const wchar_t Latin[] = {0x00e9, 0};
    static const char Encoded[] = "A\xc3\xa9\xe2\x82\xac";
    char Output[8];
    size_t Count;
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

    Count = _wcstombs_l(NULL, Wide, 0, Utf8);
    ok(Count == 6, "Expected six bytes excluding the terminator, got %Iu\n", Count);
    memset(Output, '?', sizeof(Output));
    Count = _wcstombs_l(Output, Wide, 7, Utf8);
    ok(Count == 6 && memcmp(Output, Encoded, sizeof(Encoded)) == 0 && Output[7] == '?',
       "Expected a six-byte transformation with a terminator in the exact-fit buffer\n");
    memset(Output, '?', sizeof(Output));
    Count = _wcstombs_l(Output, Wide, 6, Utf8);
    ok(Count == 6 && memcmp(Output, Encoded, 6) == 0 && Output[6] == '?',
       "Expected all six bytes with no room for a terminator\n");
    Count = _wcstombs_l(Output, Wide, 2, Utf8);
    ok(Count == 1 && Output[0] == 'A', "Expected only the first complete character\n");
    Count = _wcstombs_l(Output, L"", 1, Utf8);
    ok(Count == 0 && Output[0] == 0, "Expected an empty result and one terminator\n");
    Count = _wcstombs_l(Output, Latin, 2, CLocale);
    ok(Count == 1 && (unsigned char)Output[0] == 0xe9 && Output[1] == 0,
       "Expected a single byte and terminator through the C locale\n");
    Count = _wcstombs_l(Output, Wide, 0, Utf8);
    ok(Count == 0 && (unsigned char)Output[0] == 0xe9, "Expected no change with zero output bytes\n");

    _free_locale(CLocale);
    _free_locale(Utf8);
}
