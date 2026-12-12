/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _lsearch_s
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static unsigned InvalidParameters;

static void __cdecl
CountInvalidParameter(const wchar_t *Expression, const wchar_t *Function,
                      const wchar_t *File, unsigned Line, uintptr_t Reserved)
{
    ++InvalidParameters;
}

typedef struct
{
    int Calls;
    int NullArguments;
} CMP_STATE;

static int __cdecl CompareInts(void *Context, const void *Key, const void *Element)
{
    CMP_STATE *State = Context;
    const int Left = Key ? *(const int *)Key : 0;
    const int Right = Element ? *(const int *)Element : 0;

    if (State)
    {
        ++State->Calls;
        if (!Key || !Element)
            ++State->NullArguments;
    }
    return (Left > Right) - (Left < Right);
}

typedef struct
{
    const char *Name;
    int KeyValue;
    int NullKey;
    int NullBase;
    unsigned int Count;
    size_t Width;
    int NullCompare;
    int NullCount;
    int NullContext;
    int ExpectedIndex;
    int ExpectedError;
    unsigned int ExpectedInvalid;
    unsigned int ExpectedCount;
    int ExpectedCalls;
    int ExpectedValues[5];
} LSEARCH_CASE;

static const LSEARCH_CASE Cases[] =
{
    { "find", 20, 0, 0, 3, sizeof(int), 0, 0, 0, 1, 7, 0, 3, 2, {10, 20, 30, 0, 0} },
    { "append", 40, 0, 0, 3, sizeof(int), 0, 0, 0, 3, 7, 0, 4, 3, {10, 20, 30, 40, 0} },
    { "empty-append", 77, 0, 0, 0, sizeof(int), 0, 0, 0, 0, 7, 0, 1, 0, {77, 20, 30, 0, 0} },
    { "nullcontext", 20, 0, 0, 3, sizeof(int), 0, 0, 1, 1, 7, 0, 3, 0, {10, 20, 30, 0, 0} },
    { "nullkey", 20, 1, 0, 3, sizeof(int), 0, 0, 0, -1, EINVAL, 1, 3, 0, {10, 20, 30, 0, 0} },
    { "nullbase", 20, 0, 1, 3, sizeof(int), 0, 0, 0, -1, EINVAL, 1, 3, 0, {10, 20, 30, 0, 0} },
    { "nullcount", 20, 0, 0, 3, sizeof(int), 0, 1, 0, -1, EINVAL, 1, 3, 0, {10, 20, 30, 0, 0} },
    { "zerowidth", 20, 0, 0, 3, 0, 0, 0, 0, -1, EINVAL, 1, 3, 0, {10, 20, 30, 0, 0} },
    { "nullcompare", 20, 0, 0, 3, sizeof(int), 1, 0, 0, -1, EINVAL, 1, 3, 0, {10, 20, 30, 0, 0} },
    { "empty-nullbase", 20, 0, 1, 0, sizeof(int), 0, 0, 0, -1, EINVAL, 1, 0, 0, {10, 20, 30, 0, 0} },
    { "zero-zerowidth", 20, 0, 0, 0, 0, 0, 0, 0, -1, EINVAL, 1, 0, 0, {10, 20, 30, 0, 0} },
    { "zero-nullcompare", 20, 0, 0, 0, sizeof(int), 1, 0, 0, -1, EINVAL, 1, 0, 0, {10, 20, 30, 0, 0} },
};

static void check_case(const LSEARCH_CASE *Test)
{
    int Values[6] = {10, 20, 30, 0, 0, 0};
    int Key = Test->KeyValue;
    unsigned int Num = Test->Count;
    CMP_STATE State = {0, 0};
    void *Result;
    void *Expected;
    int Error;
    size_t i;

    InvalidParameters = 0;
    errno = 7;
    Result = _lsearch_s(Test->NullKey ? NULL : &Key,
                        Test->NullBase ? NULL : Values,
                        Test->NullCount ? NULL : &Num,
                        Test->Width,
                        Test->NullCompare ? NULL : CompareInts,
                        Test->NullContext ? NULL : &State);
    Error = errno;
    Expected = Test->ExpectedIndex >= 0 ? (void *)(Values + Test->ExpectedIndex) : NULL;

    ok(Result == Expected, "%s result %p expected %p\n", Test->Name, Result, Expected);
    ok(Error == Test->ExpectedError, "%s errno %d expected %d\n",
       Test->Name, Error, Test->ExpectedError);
    ok(InvalidParameters == Test->ExpectedInvalid, "%s invalid handler calls %u expected %u\n",
       Test->Name, InvalidParameters, Test->ExpectedInvalid);
    ok(Num == Test->ExpectedCount, "%s count %u expected %u\n",
       Test->Name, Num, Test->ExpectedCount);
    ok(State.Calls == Test->ExpectedCalls, "%s compare calls %d expected %d\n",
       Test->Name, State.Calls, Test->ExpectedCalls);
    ok(State.NullArguments == 0, "%s null compare arguments %d\n",
       Test->Name, State.NullArguments);

    for (i = 0; i < sizeof(Test->ExpectedValues) / sizeof(Test->ExpectedValues[0]); ++i)
    {
        ok(Values[i] == Test->ExpectedValues[i], "%s value%u %d expected %d\n",
           Test->Name, (unsigned)i, Values[i], Test->ExpectedValues[i]);
    }
}

START_TEST(lsearch_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    size_t i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); ++i)
        check_case(&Cases[i]);

    _set_thread_local_invalid_parameter_handler(Previous);
}
