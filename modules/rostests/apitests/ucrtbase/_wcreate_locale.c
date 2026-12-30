#include <apitest.h>
#include <locale.h>
#include <stdlib.h>
#include <string.h>

START_TEST(_wcreate_locale)
{
    static const char Bytes[] = "\xc3\xa9";
    char PreviousName[128];
    const char *Current = setlocale(LC_CTYPE, NULL);
    _locale_t CLocale, Utf8;

    if (!Current || strlen(Current) >= sizeof(PreviousName))
    {
        ok(FALSE, "Could not record the current character locale\n");
        return;
    }
    memcpy(PreviousName, Current, strlen(Current) + 1);

    CLocale = _wcreate_locale(LC_CTYPE, L"C");
    Utf8 = _wcreate_locale(LC_CTYPE, L".UTF8");
    ok(CLocale != NULL, "Could not create the explicit C locale\n");
    ok(Utf8 != NULL, "Could not create the explicit UTF-8 locale\n");

    if (CLocale && Utf8)
    {
        wchar_t Value;
        int Count = _mblen_l(Bytes, 2, CLocale);

        ok(Count == 1, "Expected one byte through the C locale, got %d\n", Count);
        Count = _mblen_l(Bytes, 2, Utf8);
        ok(Count == 2, "Expected two bytes through the UTF-8 locale, got %d\n", Count);

        Value = L'?';
        Count = _mbtowc_l(&Value, Bytes, 2, CLocale);
        ok(Count == 1 && Value == 0x00c3, "Expected one byte and U+00C3, got %d and U+%04x\n",
           Count, (unsigned int)Value);
        Value = L'?';
        Count = _mbtowc_l(&Value, Bytes, 2, Utf8);
        ok(Count == 2 && Value == 0x00e9, "Expected two bytes and U+00E9, got %d and U+%04x\n",
           Count, (unsigned int)Value);
    }

    if (CLocale)
        _free_locale(CLocale);
    if (Utf8)
        _free_locale(Utf8);
    Current = setlocale(LC_CTYPE, NULL);
    ok(Current && strcmp(Current, PreviousName) == 0, "Creating locale objects changed the current character locale\n");
}
