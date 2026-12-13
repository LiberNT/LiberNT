#include <apitest.h>
#include <stdlib.h>

typedef struct
{
    int Key;
    unsigned int Tag;
} SORT_RECORD;

static int __cdecl CompareDescending(const void *Left, const void *Right)
{
    const SORT_RECORD *First = Left;
    const SORT_RECORD *Second = Right;

    return (Second->Key > First->Key) - (Second->Key < First->Key);
}

START_TEST(qsort)
{
    SORT_RECORD Records[] = {{99, 9}, {-4, 0}, {3, 1}, {3, 2}, {0, 3}, {8, 4}, {98, 8}};
    SORT_RECORD Single = {32, 7};

    qsort(Records + 1, 5, sizeof(Records[0]), CompareDescending);
    ok(Records[0].Key == 99 && Records[0].Tag == 9, "Expected the preceding record to remain unchanged\n");
    ok(Records[6].Key == 98 && Records[6].Tag == 8, "Expected the following record to remain unchanged\n");
    ok(Records[1].Key == 8 && Records[1].Tag == 4, "Expected the largest key to come first\n");
    ok(Records[2].Key == 3 && Records[3].Key == 3 &&
       ((Records[2].Tag == 1 && Records[3].Tag == 2) || (Records[2].Tag == 2 && Records[3].Tag == 1)),
       "Expected both equal-key records to keep their original tags\n");
    ok(Records[4].Key == 0 && Records[4].Tag == 3, "Expected the zero key before the negative key\n");
    ok(Records[5].Key == -4 && Records[5].Tag == 0, "Expected the smallest key to come last\n");

    qsort(&Single, 1, sizeof(Single), CompareDescending);
    ok(Single.Key == 32 && Single.Tag == 7, "Expected the single record to remain unchanged\n");
}
