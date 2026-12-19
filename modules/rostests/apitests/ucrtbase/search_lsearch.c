/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _lsearch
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
    int Order[16];
    int OrderCount;
    int BadElements;
    int BadKeys;
} CMP_STATE;

static CMP_STATE CompareState;
static const int *CompareBase;
static const int *CompareKey;

static int __cdecl CompareInts(const void *Key, const void *Element)
{
    int Left = 0;
    int Right = 0;
    int Index;

    ++CompareState.Calls;
    if (!Key || !Element)
        ++CompareState.NullArguments;

    if (Key)
    {
        /* the key is the one the fixture passed; recognize it by identity
           before dereferencing it, so a regression passing a wrong key
           address is recorded as a test failure instead of a wild read */
        if (Key == (const void *)CompareKey)
            Left = *(const int *)Key;
        else
            ++CompareState.BadKeys;
    }

    if (Element)
    {
        /* the fixture arrays have four elements; recognize the element by
           identity before dereferencing it, so a regression passing a wrong
           address is recorded as a test failure instead of a wild read */
        for (Index = 0; Index < 4; ++Index)
        {
            if (Element == (const void *)(CompareBase + Index))
                break;
        }
        if (Index < 4)
        {
            if (CompareState.OrderCount < 16)
                CompareState.Order[CompareState.OrderCount++] = Index;
            Right = *(const int *)Element;
        }
        else
        {
            ++CompareState.BadElements;
        }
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
    unsigned int Width;
    int NullCompare;
    int NullCount;
    int ExpectedIndex;
    int ExpectedError;
    unsigned int ExpectedInvalid;
    unsigned int ExpectedCount;
    int ExpectedCalls;
    const char *ExpectedOrder;
    int ExpectedValues[4];
} LSEARCH_CASE;

static const LSEARCH_CASE Cases[] =
{
    { "find", 20, 0, 0, 3, sizeof(int), 0, 0, 1, 7, 0, 3, 2, "01", {10, 20, 20, 0} },
    { "append", 40, 0, 0, 3, sizeof(int), 0, 0, 3, 7, 0, 4, 3, "012", {10, 20, 20, 40} },
    { "empty-append", 77, 0, 0, 0, sizeof(int), 0, 0, 0, 7, 0, 1, 0, "", {77, 20, 20, 0} },
    { "nullkey", 20, 1, 0, 3, sizeof(int), 0, 0, -1, EINVAL, 1, 3, 0, "", {10, 20, 20, 0} },
    { "nullbase", 20, 0, 1, 3, sizeof(int), 0, 0, -1, EINVAL, 1, 3, 0, "", {10, 20, 20, 0} },
    { "nullcount", 20, 0, 0, 3, sizeof(int), 0, 1, -1, EINVAL, 1, 3, 0, "", {10, 20, 20, 0} },
    { "zerowidth", 20, 0, 0, 3, 0, 0, 0, -1, EINVAL, 1, 3, 0, "", {10, 20, 20, 0} },
    { "nullcompare", 20, 0, 0, 3, sizeof(int), 1, 0, -1, EINVAL, 1, 3, 0, "", {10, 20, 20, 0} },
    { "empty-nullbase", 20, 0, 1, 0, sizeof(int), 0, 0, -1, EINVAL, 1, 0, 0, "", {10, 20, 20, 0} },
    { "empty-zerowidth", 20, 0, 0, 0, 0, 0, 0, -1, EINVAL, 1, 0, 0, "", {10, 20, 20, 0} },
    { "empty-nullcompare", 20, 0, 0, 0, sizeof(int), 1, 0, -1, EINVAL, 1, 0, 0, "", {10, 20, 20, 0} },
};

static void CheckCase(const LSEARCH_CASE *Test)
{
    int Values[4] = {10, 20, 20, 0};
    int Key = Test->KeyValue;
    unsigned int Num = Test->Count;
    void *Result;
    void *Expected;
    int Error;
    size_t i;

    InvalidParameters = 0;
    CompareState.Calls = 0;
    CompareState.NullArguments = 0;
    CompareState.OrderCount = 0;
    CompareState.BadElements = 0;
    CompareState.BadKeys = 0;
    CompareBase = Values;
    CompareKey = Test->NullKey ? NULL : &Key;
    errno = 7;
    Result = _lsearch(Test->NullKey ? NULL : &Key,
                      Test->NullBase ? NULL : Values,
                      Test->NullCount ? NULL : &Num,
                      Test->Width,
                      Test->NullCompare ? NULL : CompareInts);
    Error = errno;
    Expected = Test->ExpectedIndex >= 0 ? (void *)(Values + Test->ExpectedIndex) : NULL;

    ok(Result == Expected, "%s result %p expected %p\n", Test->Name, Result, Expected);
    ok(Error == Test->ExpectedError, "%s errno %d expected %d\n",
       Test->Name, Error, Test->ExpectedError);
    ok(InvalidParameters == Test->ExpectedInvalid, "%s invalid handler calls %u expected %u\n",
       Test->Name, InvalidParameters, Test->ExpectedInvalid);
    ok(Num == Test->ExpectedCount, "%s count %u expected %u\n",
       Test->Name, Num, Test->ExpectedCount);
    ok(CompareState.Calls == Test->ExpectedCalls, "%s compare calls %d expected %d\n",
       Test->Name, CompareState.Calls, Test->ExpectedCalls);
    ok(CompareState.NullArguments == 0, "%s null compare arguments %d\n",
       Test->Name, CompareState.NullArguments);
    ok(CompareState.BadElements == 0, "%s bad compare element addresses %d\n",
       Test->Name, CompareState.BadElements);
    ok(CompareState.BadKeys == 0, "%s bad compare key addresses %d\n",
       Test->Name, CompareState.BadKeys);

    {
        char ActualOrder[17] = "";
        int OrderIndex;
        for (OrderIndex = 0; OrderIndex < CompareState.OrderCount; ++OrderIndex)
            ActualOrder[OrderIndex] = (char)('0' + CompareState.Order[OrderIndex]);
        ok(!strcmp(ActualOrder, Test->ExpectedOrder), "%s compare order %s expected %s\n",
           Test->Name, ActualOrder, Test->ExpectedOrder);
    }

    for (i = 0; i < sizeof(Test->ExpectedValues) / sizeof(Test->ExpectedValues[0]); ++i)
    {
        ok(Values[i] == Test->ExpectedValues[i], "%s value%u %d expected %d\n",
           Test->Name, (unsigned)i, Values[i], Test->ExpectedValues[i]);
    }
}

START_TEST(search_lsearch)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    size_t i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); ++i)
        CheckCase(&Cases[i]);

    _set_thread_local_invalid_parameter_handler(Previous);
}
