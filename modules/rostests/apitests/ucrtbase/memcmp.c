#include <apitest.h>
#include <string.h>

START_TEST(memcmp)
{
    const unsigned char Left[] = {'a', 0, 0x80, 0x10};
    const unsigned char Right[] = {'a', 0, 0x7f, 0xf0};
    const unsigned char Equal[] = {'a', 0, 0x80, 0x10};
    const struct
    {
        const unsigned char *First;
        const unsigned char *Second;
        size_t Count;
        int Expected;
    } Cases[] =
    {
        {Left, Equal, sizeof(Left), 0},
        {Left, Right, 0, 0},
        {Left, Right, 2, 0},
        {Left, Right, 3, 1},
        {Right, Left, 3, -1},
        {Left, Right, sizeof(Left), 1},
        {Left + 3, Right + 3, 1, -1},
    };

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        int Result = memcmp(Cases[Index].First, Cases[Index].Second, Cases[Index].Count);
        int Sign = (Result > 0) - (Result < 0);

        ok(Sign == Cases[Index].Expected, "Case %Iu: expected sign %d, got %d from memcmp\n",
           Index, Cases[Index].Expected, Result);
    }
}
