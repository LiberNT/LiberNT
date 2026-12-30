#include <apitest.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

START_TEST(_wcstombs_s_l)
{
    static const wchar_t Wide[] = {L'A', 0x00e9, 0x20ac, 0};
    static const wchar_t Supplementary[] = {0xd83d, 0xde00, 0};
    static const wchar_t Latin[] = {0x00e9, 0};
    static const char Encoded[] = "A\xc3\xa9\xe2\x82\xac";
    char Output[8] = {'?', '?', '?', '?', '?', '?', '?', '!'};
    size_t Count = 0;
    errno_t Result;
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

    Result = _wcstombs_s_l(&Count, NULL, 0, Wide, 0, Utf8);
    ok(Result == 0 && Count == 7, "Expected seven bytes including the terminator, got %d and %Iu\n", Result, Count);
    Result = _wcstombs_s_l(&Count, Output, 7, Wide, _TRUNCATE, Utf8);
    ok(Result == 0 && Count == 7 && memcmp(Output, Encoded, sizeof(Encoded)) == 0 && Output[7] == '!',
       "Expected the complete string to fit exactly, got %d and %Iu\n", Result, Count);

    memset(Output, '?', sizeof(Output));
    Result = _wcstombs_s_l(&Count, Output, sizeof(Output), Wide, 3, Utf8);
    ok(Result == 0 && Count == 4 && memcmp(Output, "A\xc3\xa9", 4) == 0,
       "Expected the three-byte prefix plus a terminator, got %d and %Iu\n", Result, Count);
    memset(Output, '?', sizeof(Output));
    Result = _wcstombs_s_l(&Count, Output, 5, Supplementary, _TRUNCATE, Utf8);
    ok(Result == 0 && Count == 5 && memcmp(Output, "\xf0\x9f\x98\x80", 5) == 0 && Output[5] == '?',
       "Expected a four-byte encoding plus a terminator, got %d and %Iu\n", Result, Count);

    memset(Output, '?', sizeof(Output));
    Result = _wcstombs_s_l(&Count, Output, sizeof(Output), Wide, 1, Utf8);
    ok(Result == 0 && Count == 2 && Output[0] == 'A' && Output[1] == 0,
       "Expected the one-byte limit to be followed by a terminator, got %d and %Iu\n", Result, Count);
    Output[0] = '?';
    Result = _wcstombs_s_l(&Count, Output, 1, L"", _TRUNCATE, Utf8);
    ok(Result == 0 && Count == 1 && Output[0] == 0, "Expected a one-byte empty result, got %d and %Iu\n", Result, Count);
    Result = _wcstombs_s_l(&Count, Output, 2, Latin, _TRUNCATE, CLocale);
    ok(Result == 0 && Count == 2 && (unsigned char)Output[0] == 0xe9 && Output[1] == 0,
       "Expected a high byte and terminator through the C locale, got %d and %Iu\n", Result, Count);

    _free_locale(CLocale);
    _free_locale(Utf8);
}
