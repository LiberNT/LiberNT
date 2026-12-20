#include <apitest.h>
#include <locale.h>
#include <stdlib.h>

START_TEST(_mbtowc_l)
{
    static const char TwoBytes[] = "\xc3\xa9";
    static const char ThreeBytes[] = "\xe2\x82\xacZ";
    static const char InvalidContinuation[] = "\xc3Z";
    _locale_t Utf8 = _create_locale(LC_CTYPE, ".UTF8");
    _locale_t C = _create_locale(LC_CTYPE, "C");
    wchar_t Value;
    int Count;

    if (!Utf8 || !C)
    {
        ok(FALSE, "Could not create both UTF-8 and C character locales\n");
        if (Utf8) _free_locale(Utf8);
        if (C) _free_locale(C);
        return;
    }

    Value = L'?';
    Count = _mbtowc_l(&Value, "A", 1, Utf8);
    ok(Count == 1 && Value == L'A', "Expected one byte to produce U+0041\n");
    Value = L'?';
    Count = _mbtowc_l(&Value, TwoBytes, 2, Utf8);
    ok(Count == 2 && Value == 0x00e9, "Expected two bytes to produce U+00E9\n");
    Value = L'?';
    Count = _mbtowc_l(&Value, ThreeBytes, 4, Utf8);
    ok(Count == 3 && Value == 0x20ac, "Expected three bytes to produce U+20AC\n");
    ok(_mbtowc_l(&Value, ThreeBytes, 2, Utf8) == -1, "Expected incomplete UTF-8 to fail\n");
    Value = L'?';
    Count = _mbtowc_l(&Value, "", 1, Utf8);
    ok(Count == 0 && Value == 0, "Expected the terminating character to produce a wide zero\n");
    Count = _mbtowc_l(&Value, InvalidContinuation, 2, Utf8);
    ok(Count == -1, "Expected an invalid continuation to fail, got %d\n", Count);
    Value = L'?';
    Count = _mbtowc_l(&Value, TwoBytes, 2, C);
    ok(Count == 1 && Value == 0x00c3, "Expected the first byte through the C locale\n");

    _free_locale(C);
    _free_locale(Utf8);
}
