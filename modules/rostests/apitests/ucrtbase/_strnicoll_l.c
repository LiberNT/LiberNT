#include <apitest.h>
#include <locale.h>
#include <string.h>

START_TEST(_strnicoll_l)
{
    static const char Left[] = {'A', 0, 'z', 0};
    static const char Right[] = {'a', 0, 'b', 0};
    static const struct
    {
        const char *Left;
        const char *Right;
        size_t Count;
        int Expected;
    } Cases[] =
    {
        {"Z", "a", 0, 0},
        {"Alpha", "aLPHa", 5, 0},
        {"AbC", "aBx", 2, 0},
        {"AbC", "aBx", 3, -1},
        {"aBx", "AbC", 3, 1},
        {"Ab", "aBz", 3, -1},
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
        int Result = _strnicoll_l(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count, Locale);
        int Sign = (Result > 0) - (Result < 0);

        ok(Sign == Cases[Index].Expected, "Case %Iu: expected sign %d, got %d\n",
           Index, Cases[Index].Expected, Result);
    }
    _free_locale(Locale);
}
