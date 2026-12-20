#include <apitest.h>
#include <locale.h>
#include <mbctype.h>
#include <mbstring.h>
#define WIN32_NO_STATUS
#include <pseh/pseh2.h>
#include <ndk/mmfuncs.h>

static void
CheckLengthAndStep(const unsigned char *String, size_t ExpectedLength, size_t ExpectedStep, _locale_t Locale)
{
    const unsigned char *Stepped;
    size_t Length;

    Length = _mbclen_l(String, Locale);
    ok_int(Length, ExpectedLength);
    Stepped = _mbsinc_l(String, Locale);
    ok_ptr(Stepped, String + ExpectedStep);
}

START_TEST(_mbclen)
{
    static const unsigned char Ascii[] = "A";
    static const unsigned char Empty[] = "";
    static const unsigned char Pair[] = { 0x82, 0xa0, 'A', 0x00 };
    static const unsigned char InvalidTrail[] = { 0x82, 'A', 0x00 };
    static const unsigned char DanglingLead[] = { 0x82, 0x00, 'A', 0x00 };
    static const unsigned char TrailOnly[] = { 0xa0, 0x00 };
    static const unsigned char NonLead[] = { 0xff, 0x00 };
    _locale_t JapaneseLocale;
    _locale_t CLocale;
    int OriginalCodePage;
    size_t Length;
    const unsigned char *Stepped;

    ok(setlocale(LC_CTYPE, "Japanese_Japan.932") != NULL, "setlocale failed\n");
    JapaneseLocale = _create_locale(LC_CTYPE, "Japanese_Japan.932");
    CLocale = _create_locale(LC_CTYPE, "C");
    ok(JapaneseLocale != NULL, "_create_locale failed\n");
    ok(CLocale != NULL, "_create_locale failed\n");
    if (JapaneseLocale == NULL || CLocale == NULL)
        return;

    CheckLengthAndStep(Ascii, 1, 1, JapaneseLocale);
    CheckLengthAndStep(Empty, 1, 1, JapaneseLocale);
    CheckLengthAndStep(Pair, 2, 2, JapaneseLocale);
    CheckLengthAndStep(InvalidTrail, 2, 2, JapaneseLocale);
    CheckLengthAndStep(DanglingLead, 1, 1, JapaneseLocale);
    CheckLengthAndStep(TrailOnly, 1, 1, JapaneseLocale);
    CheckLengthAndStep(NonLead, 1, 1, JapaneseLocale);

    CheckLengthAndStep(Ascii, 1, 1, CLocale);
    CheckLengthAndStep(Pair, 1, 1, CLocale);
    CheckLengthAndStep(DanglingLead, 1, 1, CLocale);

    StartSeh()
        (void)_mbclen_l(NULL, JapaneseLocale);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbsinc_l(NULL, JapaneseLocale);
    EndSeh(STATUS_ACCESS_VIOLATION);
    StartSeh()
        (void)_mbclen(NULL);
    EndSeh(STATUS_ACCESS_VIOLATION);
    errno = 0;
    Stepped = Pair;
    StartSeh()
        Stepped = _mbsinc(NULL);
    EndSeh(STATUS_SUCCESS);
    ok_ptr(Stepped, NULL);
    ok_int(errno, EINVAL);

    OriginalCodePage = _getmbcp();
    Length = _mbclen(Pair);
    ok_int(Length, 1);
    Stepped = _mbsinc(Pair);
    ok_ptr(Stepped, Pair + 1);

    ok_int(_setmbcp(932), 0);
    Length = _mbclen(Pair);
    ok_int(Length, 2);
    Stepped = _mbsinc(Pair);
    ok_ptr(Stepped, Pair + 2);
    _setmbcp(OriginalCodePage);

    _free_locale(JapaneseLocale);
    _free_locale(CLocale);
}
