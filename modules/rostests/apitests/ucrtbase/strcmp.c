#include <apitest.h>
#include <string.h>

START_TEST(strcmp)
{
    const char High[] = {(char)0xe9, 0};
    const char Low[] = {'z', 0};
    const char First[] = {'a', 0, 'z', 0};
    const char Second[] = {'a', 0, 'b', 0};
    const struct
    {
        const char *Left;
        const char *Right;
        int Expected;
    } Cases[] =
    {
        {"orbit", "orbit", 0},
        {"orb", "orbit", -1},
        {"orbit", "orb", 1},
        {"R", "r", -1},
        {High, Low, 1},
        {Low, High, -1},
        {First, Second, 0},
    };

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = strcmp(Cases[Index].Left, Cases[Index].Right);
        int Sign = (Result > 0) - (Result < 0);

        ok(Sign == Cases[Index].Expected, "Case %Iu: expected sign %d, got %d from strcmp\n",
           Index, Cases[Index].Expected, Result);
    }
}
