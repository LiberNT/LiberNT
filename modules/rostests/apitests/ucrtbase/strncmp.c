#include <apitest.h>
#include <string.h>

START_TEST(strncmp)
{
    const char Left[] = {'a', 'b', 'c'};
    const char Right[] = {'a', 'b', 'x'};
    const char First[] = {'a', 0, 'z', 0};
    const char Second[] = {'a', 0, 'b', 0};
    const char High[] = {'a', (char)0xe9, 0};
    const struct
    {
        const char *Left;
        const char *Right;
        size_t Count;
        int Expected;
    } Cases[] =
    {
        {Left, Right, 2, 0},
        {Left, Right, 3, -1},
        {Right, Left, 3, 1},
        {"z", "a", 0, 0},
        {"ab", "abc", 3, -1},
        {First, Second, sizeof(First), 0},
        {High, "az", 2, 1},
    };

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = strncmp(Cases[Index].Left, Cases[Index].Right, Cases[Index].Count);
        int Sign = (Result > 0) - (Result < 0);

        ok(Sign == Cases[Index].Expected, "Case %Iu: expected sign %d, got %d from strncmp\n",
           Index, Cases[Index].Expected, Result);
    }
}
