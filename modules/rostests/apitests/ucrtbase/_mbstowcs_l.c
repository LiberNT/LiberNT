#include <apitest.h>
#include <locale.h>
#include <stdlib.h>

START_TEST(_mbstowcs_l)
{
    static const char Mixed[] = "A\xf0\x9f\x98\x80";
    wchar_t Output[5] = {L'?', L'?', L'?', L'?', L'!'};
    size_t Count;
    _locale_t Utf8 = _create_locale(LC_CTYPE, ".UTF8");

    if (!Utf8)
    {
        ok(FALSE, "Could not create the UTF-8 character locale\n");
        return;
    }

    Count = _mbstowcs_l(NULL, Mixed, 0, Utf8);
    ok(Count == 3, "Expected three wide units excluding the terminator, got %Iu\n", Count);
    Count = _mbstowcs_l(Output, Mixed, 4, Utf8);
    ok(Count == 3 && Output[0] == L'A' && Output[1] == 0xd83d && Output[2] == 0xde00 &&
       Output[3] == 0 && Output[4] == L'!', "Expected one ASCII unit, a surrogate pair and a terminator\n");

    Output[0] = Output[1] = Output[2] = Output[3] = L'?';
    Count = _mbstowcs_l(Output, Mixed, 3, Utf8);
    ok(Count == 3 && Output[0] == L'A' && Output[1] == 0xd83d && Output[2] == 0xde00 &&
       Output[3] == L'?', "Expected three complete wide units within the count\n");

    Output[0] = Output[1] = L'?';
    Count = _mbstowcs_l(Output, Mixed, 1, Utf8);
    ok(Count == 1 && Output[0] == L'A' && Output[1] == L'?', "Expected only the initial ASCII unit\n");
    Count = _mbstowcs_l(Output, "\xe2\x82\xac", 2, Utf8);
    ok(Count == 1 && Output[0] == 0x20ac && Output[1] == 0, "Expected U+20AC and a wide terminator\n");
    Count = _mbstowcs_l(Output, "", 1, Utf8);
    ok(Count == 0 && Output[0] == 0, "Expected a terminated empty result\n");
    Output[0] = L'?';
    Count = _mbstowcs_l(Output, Mixed, 0, Utf8);
    ok(Count == 0 && Output[0] == L'?', "Expected no write with a zero wide-unit limit\n");

    _free_locale(Utf8);
}
