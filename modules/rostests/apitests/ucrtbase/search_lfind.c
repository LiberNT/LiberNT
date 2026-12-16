/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for _lfind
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
} LFIND_CASE;

static const LFIND_CASE Cases[] =
{
    { "find", 7, 0, 0, 4, sizeof(int), 0, 0, 1, 7, 0, 4, 2, "01" },
    { "miss", 8, 0, 0, 4, sizeof(int), 0, 0, -1, 7, 0, 4, 4, "0123" },
    { "empty-nullbase", 8, 0, 1, 0, sizeof(int), 0, 0, -1, 7, 0, 0, 0, "" },
    { "nullkey", 7, 1, 0, 4, sizeof(int), 0, 0, -1, EINVAL, 1, 4, 0, "" },
    { "nullbase", 7, 0, 1, 4, sizeof(int), 0, 0, -1, EINVAL, 1, 4, 0, "" },
    { "nullcount", 7, 0, 0, 4, sizeof(int), 0, 1, -1, EINVAL, 1, 4, 0, "" },
    { "zerowidth", 7, 0, 0, 4, 0, 0, 0, -1, EINVAL, 1, 4, 0, "" },
    { "nullcompare", 7, 0, 0, 4, sizeof(int), 1, 0, -1, EINVAL, 1, 4, 0, "" },
    { "empty-zerowidth", 7, 0, 1, 0, 0, 0, 0, -1, EINVAL, 1, 0, 0, "" },
    { "empty-nullcompare", 7, 0, 1, 0, sizeof(int), 1, 0, -1, EINVAL, 1, 0, 0, "" },
};

static void CheckCase(const LFIND_CASE *Test)
{
    int Values[4] = {5, 7, 7, 9};
    int Key = Test->KeyValue;
    unsigned int Num = Test->Count;
    void *Result;
    void *Expected;
    int Error;

    InvalidParameters = 0;
    CompareState.Calls = 0;
    CompareState.NullArguments = 0;
    CompareState.OrderCount = 0;
    CompareState.BadElements = 0;
    CompareState.BadKeys = 0;
    CompareBase = Values;
    CompareKey = Test->NullKey ? NULL : &Key;
    errno = 7;
    Result = _lfind(Test->NullKey ? NULL : &Key,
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
}

START_TEST(search_lfind)
{
    _invalid_parameter_handler Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    size_t i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); ++i)
        CheckCase(&Cases[i]);

    _set_thread_local_invalid_parameter_handler(Previous);
}
