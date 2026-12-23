/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _lfind_s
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
} LFIND_CASE;

static const LFIND_CASE Cases[] =
{
    { "find", 7, 0, 0, 4, sizeof(int), 0, 0, 0, 1, 7, 0, 4, 2 },
    { "miss", 8, 0, 0, 4, sizeof(int), 0, 0, 0, -1, 7, 0, 4, 4 },
    { "empty-nullbase", 8, 0, 1, 0, sizeof(int), 0, 0, 0, -1, 7, 0, 0, 0 },
    { "nullcontext", 5, 0, 0, 4, sizeof(int), 0, 0, 1, 0, 7, 0, 4, 0 },
    { "nullkey", 7, 1, 0, 4, sizeof(int), 0, 0, 0, -1, EINVAL, 1, 4, 0 },
    { "nullbase", 7, 0, 1, 4, sizeof(int), 0, 0, 0, -1, EINVAL, 1, 4, 0 },
    { "nullcount", 7, 0, 0, 4, sizeof(int), 0, 1, 0, -1, EINVAL, 1, 4, 0 },
    { "zerowidth", 7, 0, 0, 4, 0, 0, 0, 0, -1, EINVAL, 1, 4, 0 },
    { "nullcompare", 7, 0, 0, 4, sizeof(int), 1, 0, 0, -1, EINVAL, 1, 4, 0 },
    { "empty-zerowidth", 7, 0, 1, 0, 0, 0, 0, 0, -1, EINVAL, 1, 0, 0 },
    { "empty-nullcompare", 7, 0, 1, 0, sizeof(int), 1, 0, 0, -1, EINVAL, 1, 0, 0 },
};

static void check_case(const LFIND_CASE *Test)
{
    int Values[4] = {5, 7, 7, 9};
    int Key = Test->KeyValue;
    unsigned int Num = Test->Count;
    CMP_STATE State = {0, 0};
    void *Result;
    void *Expected;
    int Error;

    InvalidParameters = 0;
    errno = 7;
    Result = _lfind_s(Test->NullKey ? NULL : &Key,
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
}

START_TEST(lfind_s)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    size_t i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); ++i)
        check_case(&Cases[i]);

    _set_thread_local_invalid_parameter_handler(Previous);
}
