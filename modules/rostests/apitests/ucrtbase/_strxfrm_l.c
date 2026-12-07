#include <apitest.h>
#include <locale.h>
#include <string.h>

START_TEST(_strxfrm_l)
{
    char Exact[7] = {'?', '?', '?', '?', '?', '?', '!'};
    char Prefix[8] = {0};
    char Extended[8] = {0};
    char Empty = '?';
    size_t Count;
    _locale_t Locale = _create_locale(LC_COLLATE, "C");

    if (!Locale)
    {
        ok(FALSE, "Could not create the C collation locale\n");
        return;
    }

    Count = _strxfrm_l(NULL, "orbit", 0, Locale);
    ok(Count == 5, "Expected five bytes excluding the terminator, got %Iu\n", Count);
    Count = _strxfrm_l(Exact, "orbit", 6, Locale);
    ok(Count == 5, "Expected five bytes with an exact-fit buffer, got %Iu\n", Count);
    ok(memcmp(Exact, "orbit", sizeof("orbit")) == 0 && Exact[6] == '!',
       "Expected the C locale transformation and its terminator within the buffer\n");

    Count = _strxfrm_l(&Empty, "", 1, Locale);
    ok(Count == 0 && Empty == 0, "Expected a terminated empty transformation\n");

    Count = _strxfrm_l(Prefix, "orb", sizeof(Prefix), Locale);
    ok(Count == 3 && Prefix[3] == 0, "Expected a three-byte terminated prefix\n");
    Count = _strxfrm_l(Extended, "orbit", sizeof(Extended), Locale);
    ok(Count == 5 && Extended[5] == 0, "Expected a five-byte terminated string\n");
    ok(Prefix[3] == 0 && Extended[5] == 0 && strcmp(Prefix, Extended) < 0,
       "Expected the transformed prefix to sort before the extended string\n");

    _free_locale(Locale);
}
