#include <apitest.h>
#include <locale.h>
#include <wchar.h>

START_TEST(_wcsnicoll_l)
{
    static const wchar_t WideLeft[] = {L'A', 0x2600, 0};
    static const wchar_t WideRight[] = {L'a', 0x2500, 0};
    static const wchar_t Left[] = {L'A', 0, L'z', 0};
    static const wchar_t Right[] = {L'a', 0, L'b', 0};
    static const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
        size_t Count;
        int Expected;
    } Cases[] =
    {
        {L"Z", L"a", 0, 0},
        {L"Alpha", L"aLPHa", 5, 0},
        {WideLeft, WideRight, 1, 0},
        {WideLeft, WideRight, 2, 1},
        {WideRight, WideLeft, 2, -1},
        {L"Ab", L"aBz", 3, -1},
        {Left, Right, ARRAY_SIZE(Left), 0},
    };
    _locale_t Locale = _create_locale(LC_COLLATE, "C");

    if (!Locale)
    {
        ok(FALSE, "Could not create the C collation locale\n");
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = _wcsnicoll_l(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count, Locale);
        int Sign = (Result > 0) - (Result < 0);

        ok(Sign == Cases[Index].Expected, "Case %Iu: expected sign %d, got %d\n",
           Index, Cases[Index].Expected, Result);
    }
    _free_locale(Locale);
}
