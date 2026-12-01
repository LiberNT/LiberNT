#include <apitest.h>
#include <locale.h>
#include <stdlib.h>

START_TEST(_mblen_l)
{
    static const char TwoBytes[] = "\xc3\xa9";
    static const char ThreeBytes[] = "\xe2\x82\xacZ";
    _locale_t Utf8 = _create_locale(LC_CTYPE, ".UTF8");
    _locale_t C = _create_locale(LC_CTYPE, "C");

    if (!Utf8 || !C)
    {
        ok(FALSE, "Could not create both UTF-8 and C character locales\n");
        if (Utf8) _free_locale(Utf8);
        if (C) _free_locale(C);
        return;
    }

    ok(_mblen_l("A", 1, Utf8) == 1, "Expected a one-byte UTF-8 character\n");
    ok(_mblen_l(TwoBytes, 2, Utf8) == 2, "Expected a two-byte UTF-8 character\n");
    ok(_mblen_l(ThreeBytes, 4, Utf8) == 3, "Expected the length of the first character only\n");
    ok(_mblen_l(ThreeBytes, 2, Utf8) == -1, "Expected an incomplete UTF-8 character to fail\n");
    ok(_mblen_l("", 1, Utf8) == 0, "Expected zero for the terminating character\n");
    ok(_mblen_l(NULL, 0, Utf8) == 0, "Expected a stateless UTF-8 encoding\n");
    ok(_mblen_l(TwoBytes, 2, C) == 1, "Expected one byte through the C locale\n");

    _free_locale(C);
    _free_locale(Utf8);
}
