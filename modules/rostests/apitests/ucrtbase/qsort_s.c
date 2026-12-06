#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    int Direction;
    unsigned int Calls;
    BOOL Valid;
} SORT_CONTEXT;

static SORT_CONTEXT *ActiveContext;
static unsigned int InvalidParameters;
static unsigned int ValidationCalls;
static unsigned int BadContext;
static void *ExpectedContext;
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

static int __cdecl CompareValidation(void *Context, const void *Left, const void *Right)
{
    const int *First = Left;
    const int *Second = Right;

    ++ValidationCalls;
    if (Context != ExpectedContext)
        ++BadContext;
    return (*First > *Second) - (*First < *Second);
}

static void RunValidationCase(const char *Name,
                              int NullBase,
                              size_t Count,
                              size_t Width,
                              int NullCompare,
                              int NullContext,
                              int ExpectedErrno,
                              unsigned int ExpectedHandlers)
{
    int Values[] = {2, 1, 9, 9};
    int ContextValue = 17;
    void *Context = NullContext ? NullContextPointer : &ContextValue;
    int Error;

    ValidationCalls = 0;
    BadContext = 0;
    InvalidParameters = 0;
    ExpectedContext = Context;
    errno = 7;
    qsort_s(NullBase ? NULL : Values, Count, Width,
            NullCompare ? NULL : CompareValidation, Context);
    Error = errno;

    ok(Error == ExpectedErrno, "%s errno %d expected %d\n", Name, Error, ExpectedErrno);
    ok(InvalidParameters == ExpectedHandlers, "%s handlers %u expected %u\n",
       Name, InvalidParameters, ExpectedHandlers);
    ok(ValidationCalls == 0, "%s comparator calls %u\n", Name, ValidationCalls);
    ok(BadContext == 0, "%s bad context count %u\n", Name, BadContext);
    ok(memcmp(Values, (int[]){2, 1, 9, 9}, sizeof(Values)) == 0,
       "%s changed the values\n", Name);
}

static void RunSortCase(const char *Name,
                        size_t Count,
                        int NullContext,
                        unsigned int ExpectedCalls,
                        const int *Expected)
{
    int Values[] = {2, 1, 9, 9};
    int ContextValue = 17;
    void *Context = NullContext ? NullContextPointer : &ContextValue;
    int Error;

    ValidationCalls = 0;
    BadContext = 0;
    InvalidParameters = 0;
    ExpectedContext = Context;
    errno = 7;
    qsort_s(Values, Count, sizeof(Values[0]), CompareValidation, Context);
    Error = errno;

    ok(Error == 7, "%s errno %d expected 7\n", Name, Error);
    ok(InvalidParameters == 0, "%s handlers %u\n", Name, InvalidParameters);
    ok(ValidationCalls == ExpectedCalls, "%s comparator calls %u expected %u\n",
       Name, ValidationCalls, ExpectedCalls);
    ok(BadContext == 0, "%s bad context count %u\n", Name, BadContext);
    ok(memcmp(Values, Expected, sizeof(Values)) == 0, "%s values differ\n", Name);
}

START_TEST(qsort_s)
{
    int Values[] = {101, 4, -2, 7, 4, 99};
    const int Ascending[] = {-2, 4, 4, 7};
    const int Descending[] = {7, 4, 4, -2};
    SORT_CONTEXT Forward = {1, 0, TRUE};
    SORT_CONTEXT Reverse = {-1, 0, TRUE};
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    RunValidationCase("null0", 1, 0, sizeof(int), 0, 0, 7, 0);
    RunValidationCase("null1", 1, 1, sizeof(int), 0, 0, EINVAL, 1);
    RunValidationCase("width0", 0, 1, 0, 0, 0, EINVAL, 1);
    RunValidationCase("compnull", 0, 1, sizeof(int), 1, 0, EINVAL, 1);
    RunValidationCase("null0width0", 1, 0, 0, 0, 0, EINVAL, 1);
    RunValidationCase("null0compnull", 1, 0, sizeof(int), 1, 0, EINVAL, 1);
    RunValidationCase("zero-volatile", 0, ZeroSize, sizeof(int), 0, 0, 7, 0);
    RunSortCase("one", 1, 0, 0, (int[]){2, 1, 9, 9});
    RunSortCase("two", 2, 0, 1, (int[]){1, 2, 9, 9});
    RunSortCase("nullcontext", 2, 1, 1, (int[]){1, 2, 9, 9});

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
    _set_thread_local_invalid_parameter_handler(Previous);
}
