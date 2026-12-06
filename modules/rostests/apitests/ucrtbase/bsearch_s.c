#include <apitest.h>
#include <errno.h>
#include <stdlib.h>

typedef struct
{
    const int *Key;
    int Direction;
    unsigned int Calls;
    BOOL Valid;
} SEARCH_CONTEXT;

static SEARCH_CONTEXT *ActiveContext;
static unsigned int InvalidParameters;
static unsigned int ValidationCalls;
static unsigned int BadContext;
static unsigned int NullKeyCalls;
static void *ExpectedContext;
static int CompareMode;
static volatile size_t ZeroSize;
static void *volatile NullContextPointer;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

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

static int __cdecl CompareValidation(void *Context, const void *Key, const void *Element)
{
    const int *Item = Element;

    ++ValidationCalls;
    if (Context != ExpectedContext)
        ++BadContext;
    if (Key == NULL)
    {
        ++NullKeyCalls;
        return CompareMode;
    }

    return (*(const int *)Key > *Item) - (*(const int *)Key < *Item);
}

static void RunCase(const char *Name,
                    int NullKey,
                    int NullBase,
                    size_t Count,
                    size_t Width,
                    int NullCompare,
                    int NullContext,
                    int Mode,
                    int ExpectedOffset,
                    int ExpectedErrno,
                    unsigned int ExpectedHandlers,
                    unsigned int ExpectedCalls,
                    unsigned int ExpectedNullKeyCalls)
{
    int Values[] = {-4, 2, 7, 19};
    int Key = 7;
    int ContextValue = 23;
    void *Context = NullContext ? NullContextPointer : &ContextValue;
    const int *Result;
    int Offset = -1;
    int Error;

    ValidationCalls = 0;
    BadContext = 0;
    NullKeyCalls = 0;
    InvalidParameters = 0;
    ExpectedContext = Context;
    CompareMode = Mode;
    errno = 7;
    Result = bsearch_s(NullKey ? NULL : &Key,
                       NullBase ? NULL : Values,
                       Count,
                       Width,
                       NullCompare ? NULL : CompareValidation,
                       Context);
    Error = errno;
    if (Result != NULL)
        Offset = (int)(Result - Values);

    ok(Offset == ExpectedOffset, "%s offset %d expected %d\n", Name, Offset, ExpectedOffset);
    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    ok(ValidationCalls == ExpectedCalls, "%s comparator calls %u expected %u\n",
       Name, ValidationCalls, ExpectedCalls);
    ok(BadContext == 0, "%s bad context count %u\n", Name, BadContext);
    ok(NullKeyCalls == ExpectedNullKeyCalls, "%s null-key calls %u expected %u\n",
       Name, NullKeyCalls, ExpectedNullKeyCalls);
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
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunCase("nullbase0", 0, 1, 0, sizeof(int), 0, 0, 0, -1, 7, 0, 0, 0);
    RunCase("nullbase1", 0, 1, 1, sizeof(int), 0, 0, 0, -1, EINVAL, 1, 0, 0);
    RunCase("width0", 0, 0, 1, 0, 0, 0, 0, -1, EINVAL, 1, 0, 0);
    RunCase("compnull", 0, 0, 1, sizeof(int), 1, 0, 0, -1, EINVAL, 1, 0, 0);
    RunCase("count0", 0, 0, 0, sizeof(int), 0, 0, 0, -1, 7, 0, 0, 0);
    RunCase("nullkey-hit", 1, 0, 4, sizeof(int), 0, 0, 0, 1, 7, 0, 1, 1);
    RunCase("nullkey-miss", 1, 0, 4, sizeof(int), 0, 0, -1, -1, 7, 0, 2, 2);
    RunCase("hit", 0, 0, 4, sizeof(int), 0, 0, 0, 2, 7, 0, 2, 0);
    RunCase("nullcontext", 0, 0, 4, sizeof(int), 0, 1, 0, 2, 7, 0, 2, 0);
    RunCase("zero-volatile", 0, 1, ZeroSize, sizeof(int), 0, 0, 0, -1, 7, 0, 0, 0);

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

    _set_thread_local_invalid_parameter_handler(Previous);
}
