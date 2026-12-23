#include <apitest.h>
#include <locale.h>
#include <string.h>

START_TEST(_strcoll_l)
{
    static const struct
    {
        const char *Left;
        const char *Right;
        int Expected;
    } Cases[] =
    {
        {"", "", 0},
        {"", "orbit", -1},
        {"orbit", "", 1},
        {"orbit", "orbit", 0},
        {"orb", "orbit", -1},
        {"orbit", "orb", 1},
        {"R", "r", -1},
    };
    _locale_t Locale = _create_locale(LC_COLLATE, "C");

    if (!Locale)
    {
        ok(FALSE, "Could not create the C collation locale\n");
        return;
    }

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = _strcoll_l(Cases[Index].Left, Cases[Index].Right, Locale);
        int Sign = (Result > 0) - (Result < 0);

        ok(Sign == Cases[Index].Expected, "Case %Iu: expected sign %d, got %d\n",
           Index, Cases[Index].Expected, Result);
    }
    _free_locale(Locale);
}
