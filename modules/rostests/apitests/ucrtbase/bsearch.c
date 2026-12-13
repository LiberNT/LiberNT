#include <apitest.h>
#include <stdlib.h>

typedef struct
{
    int Key;
    int Value;
} SEARCH_RECORD;

static const int *CurrentKey;
static unsigned int Calls;
static BOOL CorrectArgumentOrder;

static int __cdecl CompareKey(const void *Key, const void *Element)
{
    const SEARCH_RECORD *Record = Element;
    int Value;

    ++Calls;
    if (Key != CurrentKey)
    {
        CorrectArgumentOrder = FALSE;
        return 0;
    }

    Value = *CurrentKey;
    return (Value > Record->Key) - (Value < Record->Key);
}

START_TEST(bsearch)
{
    const SEARCH_RECORD Records[] = {{-7, 10}, {2, 20}, {15, 30}, {31, 40}, {90, 50}};
    const struct
    {
        int Key;
        size_t Count;
        int Index;
        int Value;
    } Cases[] =
    {
        {-7, ARRAY_SIZE(Records), 0, 10},
        {15, ARRAY_SIZE(Records), 2, 30},
        {90, ARRAY_SIZE(Records), 4, 50},
        {-8, ARRAY_SIZE(Records), -1, 0},
        {16, ARRAY_SIZE(Records), -1, 0},
        {91, ARRAY_SIZE(Records), -1, 0},
        {15, 0, -1, 0},
    };

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        const SEARCH_RECORD *Expected = Cases[Index].Index < 0 ? NULL : Records + Cases[Index].Index;
        const SEARCH_RECORD *Result;

        CurrentKey = &Cases[Index].Key;
        Calls = 0;
        CorrectArgumentOrder = TRUE;
        Result = bsearch(CurrentKey, Records, Cases[Index].Count, sizeof(Records[0]), CompareKey);
        ok(Result == Expected && (!Result || Result->Value == Cases[Index].Value) &&
           CorrectArgumentOrder && (Calls > 0) == (Cases[Index].Count > 0),
           "Case %Iu: result %p, expected %p, calls %u, correct argument order %d\n",
           Index, Result, Expected, Calls, CorrectArgumentOrder);
    }
    CurrentKey = NULL;
}
