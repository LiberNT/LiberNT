#include <apitest.h>
#include <locale.h>
#include <wchar.h>

START_TEST(_wcscoll_l)
{
    static const wchar_t High[] = {0x0100, 0};
    static const wchar_t Low[] = {0x00ff, 0};
    static const struct
    {
        const wchar_t *Left;
        const wchar_t *Right;
        int Expected;
    } Cases[] =
    {
        {L"", L"", 0},
        {L"", L"n", -1},
        {L"orb", L"orbit", -1},
        {L"orbit", L"orb", 1},
        {L"R", L"r", -1},
        {High, Low, 1},
        {Low, High, -1},
    };
    _locale_t Locale = _create_locale(LC_COLLATE, "C");

    if (!Locale)
    {
        ok(FALSE, "Could not create the C collation locale\n");
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = _wcscoll_l(Cases[Index].Left, Cases[Index].Right, Locale);
        int Sign = (Result > 0) - (Result < 0);

        ok(Sign == Cases[Index].Expected, "Case %Iu: expected sign %d, got %d\n",
           Index, Cases[Index].Expected, Result);
    }
    _free_locale(Locale);
}
