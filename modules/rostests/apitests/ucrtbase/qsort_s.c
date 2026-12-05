#include <apitest.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    int Direction;
    unsigned int Calls;
    BOOL Valid;
} SORT_CONTEXT;

static SORT_CONTEXT *ActiveContext;

static int __cdecl CompareValues(void *Context, const void *Left, const void *Right)
{
    SORT_CONTEXT *State = Context;
    const int *First = Left;
    const int *Second = Right;
    int Order;

    if (State != ActiveContext)
    {
        ActiveContext->Valid = FALSE;
        return 0;
    }

    ++State->Calls;
    Order = (*First > *Second) - (*First < *Second);
    return Order * State->Direction;
}

START_TEST(qsort_s)
{
    int Values[] = {101, 4, -2, 7, 4, 99};
    const int Ascending[] = {-2, 4, 4, 7};
    const int Descending[] = {7, 4, 4, -2};
    SORT_CONTEXT Forward = {1, 0, TRUE};
    SORT_CONTEXT Reverse = {-1, 0, TRUE};

    ActiveContext = &Forward;
    qsort_s(Values + 1, ARRAY_SIZE(Ascending), sizeof(Values[0]), CompareValues, &Forward);
    ok(Forward.Valid && Forward.Calls > 0, "Expected comparisons with the forward context\n");
    ok(memcmp(Values + 1, Ascending, sizeof(Ascending)) == 0, "Expected ascending values\n");
    ok(Values[0] == 101 && Values[5] == 99, "Ascending sort changed a neighboring value\n");

    ActiveContext = &Reverse;
    qsort_s(Values + 1, ARRAY_SIZE(Descending), sizeof(Values[0]), CompareValues, &Reverse);
    ok(Reverse.Valid && Reverse.Calls > 0, "Expected comparisons with the reverse context\n");
    ok(memcmp(Values + 1, Descending, sizeof(Descending)) == 0, "Expected descending values\n");
    ok(Values[0] == 101 && Values[5] == 99, "Descending sort changed a neighboring value\n");

    qsort_s(Values + 2, 1, sizeof(Values[0]), CompareValues, &Reverse);
    ok(Values[2] == 4, "Expected the single value to remain unchanged\n");
    ActiveContext = NULL;
}
