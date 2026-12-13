#include <apitest.h>
#include <locale.h>
#include <wchar.h>

START_TEST(_wcsxfrm_l)
{
    static const wchar_t Source[] = {L'A', 0x0100, L'Z', 0};
    static const wchar_t Shorter[] = {L'A', 0x0100, 0};
    wchar_t Exact[] = {L'?', L'?', L'?', L'?', L'!'};
    wchar_t Prefix[5] = {0};
    wchar_t Extended[5] = {0};
    wchar_t Empty = L'?';
    size_t Count;
    _locale_t Locale = _create_locale(LC_COLLATE, "C");

    if (!Locale)
    {
        ok(FALSE, "Could not create the C collation locale\n");
        return;
    }

    Count = _wcsxfrm_l(NULL, Source, 0, Locale);
    ok(Count == 3, "Expected three wide units excluding the terminator, got %Iu\n", Count);
    Count = _wcsxfrm_l(Exact, Source, ARRAY_SIZE(Source), Locale);
    ok(Count == 3, "Expected three wide units with an exact fit, got %Iu\n", Count);
    ok(Exact[0] == Source[0] && Exact[1] == Source[1] && Exact[2] == Source[2] &&
       Exact[3] == 0 && Exact[4] == L'!',
       "Expected all wide units and the terminator within the supplied count\n");

    Count = _wcsxfrm_l(&Empty, L"", 1, Locale);
    ok(Count == 0 && Empty == 0, "Expected a terminated empty transformation\n");

    Count = _wcsxfrm_l(Prefix, Shorter, ARRAY_SIZE(Prefix), Locale);
    ok(Count == 2 && Prefix[2] == 0, "Expected a two-unit terminated prefix\n");
    Count = _wcsxfrm_l(Extended, Source, ARRAY_SIZE(Extended), Locale);
    ok(Count == 3 && Extended[3] == 0, "Expected a three-unit terminated string\n");
    ok(Prefix[2] == 0 && Extended[3] == 0 && wcscmp(Prefix, Extended) < 0,
       "Expected the transformed prefix to sort before the extended string\n");

    _free_locale(Locale);
}
