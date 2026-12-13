#include <apitest.h>
#include <locale.h>
#include <stdlib.h>

START_TEST(_mbstowcs_s_l)
{
    static const char Supplementary[] = "A\xf0\x9f\x98\x80";
    wchar_t Output[5] = {L'?', L'?', L'?', L'?', L'!'};
    size_t Count = 0;
    errno_t Result;
    _locale_t Utf8 = _create_locale(LC_CTYPE, ".UTF8");

    if (!Utf8)
    {
        ok(FALSE, "Could not create the UTF-8 character locale\n");
        return;
    }

    Result = _mbstowcs_s_l(&Count, NULL, 0, Supplementary, 0, Utf8);
    ok(Result == 0 && Count == 4, "Expected four wide units including the terminator, got %d and %Iu\n", Result, Count);
    Result = _mbstowcs_s_l(&Count, Output, 4, Supplementary, 3, Utf8);
    ok(Result == 0 && Count == 4 && Output[0] == L'A' && Output[1] == 0xd83d &&
       Output[2] == 0xde00 && Output[3] == 0 && Output[4] == L'!',
       "Expected the complete exact-fit conversion, got %d and %Iu\n", Result, Count);

    Output[0] = Output[1] = Output[2] = Output[3] = L'?';
    Result = _mbstowcs_s_l(&Count, Output, 4, Supplementary, _TRUNCATE, Utf8);
    ok(Result == 0 && Count == 4 && Output[0] == L'A' && Output[1] == 0xd83d &&
       Output[2] == 0xde00 && Output[3] == 0,
       "Expected an exact fit with _TRUNCATE, got %d and %Iu\n", Result, Count);

    Output[0] = Output[1] = L'?';
    Result = _mbstowcs_s_l(&Count, Output, 4, Supplementary, 1, Utf8);
    ok(Result == 0 && Count == 2 && Output[0] == L'A' && Output[1] == 0,
       "Expected a single-unit prefix and a terminator, got %d and %Iu\n", Result, Count);

    Output[0] = Output[1] = Output[2] = L'?';
    Result = _mbstowcs_s_l(&Count, Output, 4, "A\xc3\xa9Z", 2, Utf8);
    ok(Result == 0 && Count == 3 && Output[0] == L'A' && Output[1] == 0x00e9 && Output[2] == 0,
       "Expected a two-unit prefix and a terminator, got %d and %Iu\n", Result, Count);

    Output[0] = Output[1] = L'?';
    Result = _mbstowcs_s_l(&Count, Output, 2, "\xe2\x82\xac", 1, Utf8);
    ok(Result == 0 && Count == 2 && Output[0] == 0x20ac && Output[1] == 0,
       "Expected U+20AC and a terminator, got %d and %Iu\n", Result, Count);

    Output[0] = L'?';
    Result = _mbstowcs_s_l(&Count, Output, 1, "", _TRUNCATE, Utf8);
    ok(Result == 0 && Count == 1 && Output[0] == 0,
       "Expected one wide terminator, got %d and %Iu\n", Result, Count);

    _free_locale(Utf8);
}
