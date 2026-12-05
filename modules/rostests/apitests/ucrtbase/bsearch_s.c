#include <apitest.h>
#include <stdlib.h>

typedef struct
{
    const int *Key;
    int Direction;
    unsigned int Calls;
    BOOL Valid;
} SEARCH_CONTEXT;

static SEARCH_CONTEXT *ActiveContext;

static int __cdecl CompareKey(void *Context, const void *Key, const void *Element)
{
    SEARCH_CONTEXT *State = Context;
    const int *Item = Element;
    int Order;

    if (State != ActiveContext || Key != State->Key)
    {
        ActiveContext->Valid = FALSE;
        return 0;
    }

    ++State->Calls;
    Order = (*State->Key > *Item) - (*State->Key < *Item);
    return Order * State->Direction;
}

START_TEST(bsearch_s)
{
    const int Ascending[] = {-4, 2, 7, 19};
    const int Descending[] = {19, 7, 2, -4};
    const struct
    {
        const int *Values;
        size_t Count;
        int Key;
        int Index;
        int Direction;
    } Cases[] =
    {
        {Ascending, ARRAY_SIZE(Ascending), -4, 0, 1},
        {Ascending, ARRAY_SIZE(Ascending), 7, 2, 1},
        {Ascending, ARRAY_SIZE(Ascending), 19, 3, 1},
        {Ascending, ARRAY_SIZE(Ascending), 4, -1, 1},
        {Descending, ARRAY_SIZE(Descending), 19, 0, -1},
        {Descending, ARRAY_SIZE(Descending), 2, 2, -1},
        {Ascending, 0, 7, -1, 1},
    };

    for (size_t Index = 0; Index < ARRAY_SIZE(Cases); ++Index)
    {
        SEARCH_CONTEXT Context = {&Cases[Index].Key, Cases[Index].Direction, 0, TRUE};
        const int *Expected = Cases[Index].Index < 0 ? NULL : Cases[Index].Values + Cases[Index].Index;
        const int *Result;

        ActiveContext = &Context;
        Result = bsearch_s(Context.Key, Cases[Index].Values, Cases[Index].Count, sizeof(int), CompareKey, &Context);
        ActiveContext = NULL;
        ok(Result == Expected && Context.Valid && (Context.Calls > 0) == (Cases[Index].Count > 0),
           "Case %Iu: result %p, expected %p, calls %u, correct context and key %d\n",
           Index, Result, Expected, Context.Calls, Context.Valid);
    }
}
