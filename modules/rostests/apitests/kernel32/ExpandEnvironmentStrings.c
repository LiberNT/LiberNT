/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for ExpandEnvironmentStrings with long strings and short buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SOURCE_SIZE 200001
#define TARGET_SIZE 200100
#define FILL        L'#'

static WCHAR *Source, *Target;
static char *SourceA, *TargetA;

static void FillSource(DWORD Length)
{
    DWORD i;

    for (i = 0; i < Length; i++)
    {
        Source[i] = L'a' + i % 26;
        SourceA[i] = 'a' + i % 26;
    }
    Source[Length] = UNICODE_NULL;
    SourceA[Length] = ANSI_NULL;
}

static DWORD Expand(DWORD Size, DWORD *Written)
{
    DWORD Result, i;

    for (i = 0; i < TARGET_SIZE; i++)
        Target[i] = FILL;
    SetLastError(0xdeadbeef);
    Result = ExpandEnvironmentStringsW(Source, Size ? Target : NULL, Size);
    for (i = 0; i < TARGET_SIZE && Target[i] != FILL; i++);
    *Written = i;
    return Result;
}

static void TestLong(DWORD Length, BOOL Variable)
{
    DWORD Literal = Variable ? Length - 6 : Length, Needed = Variable ? Length + 3 : Length + 1;
    DWORD Result, Written;

    FillSource(Length);
    if (Variable)
        CopyMemory(Source + Literal, L"%LNTX%", 6 * sizeof(WCHAR));

    Result = Expand(0, &Written);
    ok(Result == Needed, "%lu,%d: the size is %lu, not %lu\n", Length, Variable, Result, Needed);
    ok(GetLastError() == 0xdeadbeef, "%lu,%d: the error is %lu\n", Length, Variable, GetLastError());

    Result = Expand(Needed, &Written);
    ok(Result == Needed, "%lu,%d: the result is %lu, not %lu\n", Length, Variable, Result, Needed);
    ok(Written == Needed, "%lu,%d: %lu characters were written\n", Length, Variable, Written);
    ok(!memcmp(Target, Source, Literal * sizeof(WCHAR)), "%lu,%d: the text differs\n", Length, Variable);
    ok(Target[Needed - 1] == UNICODE_NULL, "%lu,%d: the text is not terminated\n", Length, Variable);
    if (Variable)
        ok(!memcmp(Target + Literal, L"abcdefgh", 9 * sizeof(WCHAR)), "%lu,%d: the variable is not expanded\n", Length, Variable);

    Result = Expand(Needed - 1, &Written);
    ok(Result == Needed, "%lu,%d: a short buffer gave %lu\n", Length, Variable, Result);
    ok(Written == (Variable ? Literal + 1 : Needed - 2), "%lu,%d: %lu characters were written to a short buffer\n", Length, Variable, Written);
    ok(GetLastError() == 0xdeadbeef, "%lu,%d: a short buffer gave error %lu\n", Length, Variable, GetLastError());

    Result = Expand(5, &Written);
    ok(Result == Needed, "%lu,%d: five characters gave %lu\n", Length, Variable, Result);
    ok(Written == (Variable ? 5 : 4), "%lu,%d: %lu of five characters were written\n", Length, Variable, Written);
}

static void TestText(PCWSTR Text, DWORD Size, DWORD Expected, PCWSTR Contents, DWORD Characters)
{
    DWORD Result, Written;

    lstrcpyW(Source, Text);
    Result = Expand(Size, &Written);
    ok(Result == Expected, "%ls,%lu: the result is %lu, not %lu\n", Text, Size, Result, Expected);
    ok(Written == Characters, "%ls,%lu: %lu characters were written, not %lu\n", Text, Size, Written, Characters);
    ok(!memcmp(Target, Contents, Characters * sizeof(WCHAR)), "%ls,%lu: the text is %ls\n", Text, Size, Target);
}

static void TestDistantPercents(DWORD Distance)
{
    DWORD Result, Written;

    FillSource(Distance + 2);
    Source[0] = Source[Distance + 1] = L'%';
    CopyMemory(Source + 1, L"LNTX", 4 * sizeof(WCHAR));
    Result = Expand(Distance + 3, &Written);
    ok(Result == Distance + 3, "%lu: the result is %lu\n", Distance, Result);
    ok(Written == Distance + 3 && !memcmp(Target, Source, Written * sizeof(WCHAR)), "%lu: the text differs, %lu characters were written\n", Distance, Written);
}

static void TestAnsi(DWORD Length, BOOL Variable, DWORD Expected, DWORD Error)
{
    DWORD Result;

    FillSource(Length);
    if (Variable)
        CopyMemory(SourceA + Length - 6, "%LNTX%", 6);
    SetLastError(0xdeadbeef);
    Result = ExpandEnvironmentStringsA(SourceA, NULL, 0);
    ok(Result == Expected, "%lu: the size is %lu, not %lu\n", Length, Result, Expected);
    ok(GetLastError() == Error, "%lu: the error is %lu, not %lu\n", Length, GetLastError(), Error);
    TargetA[0] = '#';
    SetLastError(0xdeadbeef);
    Result = ExpandEnvironmentStringsA(SourceA, TargetA, 5);
    ok(Result == Expected, "%lu: five characters gave %lu, not %lu\n", Length, Result, Expected);
    ok(GetLastError() == Error, "%lu: five characters gave error %lu, not %lu\n", Length, GetLastError(), Error);
    ok(TargetA[0] == ANSI_NULL, "%lu: the buffer starts with %#x\n", Length, TargetA[0]);
}

static void TestAnsiFit(DWORD Length, DWORD Size, BOOL Fits)
{
    DWORD Result, Written;

    FillSource(Length);
    FillMemory(TargetA, TARGET_SIZE, '#');
    Result = ExpandEnvironmentStringsA(SourceA, TargetA, Size);
    for (Written = 0; Written < TARGET_SIZE && TargetA[Written] != '#'; Written++);
    ok(Result == Length + (Fits ? 1 : 2), "%lu,%lu: the result is %lu\n", Length, Size, Result);
    ok(Written == (Fits ? Length + 1 : 1), "%lu,%lu: %lu characters were written\n", Length, Size, Written);
    ok(TargetA[Written - 1] == ANSI_NULL, "%lu,%lu: the text is not terminated\n", Length, Size);
}

START_TEST(ExpandEnvironmentStrings)
{
    static const DWORD Lengths[] = {10, 32700, 32764, 32765, 32766, 32767, 32768, 40000, 65534, 65535, 65536, 70000, 150000};
    ULONG i;

    Source = HeapAlloc(GetProcessHeap(), 0, SOURCE_SIZE * sizeof(WCHAR));
    Target = HeapAlloc(GetProcessHeap(), 0, TARGET_SIZE * sizeof(WCHAR));
    SourceA = HeapAlloc(GetProcessHeap(), 0, SOURCE_SIZE);
    TargetA = HeapAlloc(GetProcessHeap(), 0, TARGET_SIZE);
    if (!Source || !Target || !SourceA || !TargetA)
    {
        skip("No memory\n");
        return;
    }

    SetEnvironmentVariableW(L"LNTX", L"abcdefgh");
    SetEnvironmentVariableW(L"LNTS", L"xy");
    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        TestLong(Lengths[i], FALSE);
        TestLong(Lengths[i], TRUE);
    }

    TestText(L"%LNTX%%LNTS%", 5, 11, L"xy", 3);
    TestText(L"%LNTX%%LNTS%", 3, 11, L"xy", 3);
    TestText(L"%LNTX%%LNTS%", 2, 11, L"", 1);
    TestText(L"1234567%LNTS%", 5, 10, L"1234", 5);
    TestText(L"1234567%LNTS%", 8, 10, L"1234567", 8);
    TestText(L"%LNTX%12", 5, 11, L"", 1);
    TestText(L"1%LNTX%2%LNTS%3", 6, 14, L"1xy", 4);

    TestDistantPercents(4 + 0x7FFF);
    TestDistantPercents(4 + 0x8000);
    TestDistantPercents(4 + 0x10000);

    TestAnsi(10, FALSE, 12, 0xdeadbeef);
    TestAnsi(10, TRUE, 14, 0xdeadbeef);
    TestAnsi(32766, FALSE, 32768, 0xdeadbeef);
    TestAnsi(32764, TRUE, 32768, 0xdeadbeef);
    TestAnsi(32765, TRUE, 0, ERROR_GEN_FAILURE);
    TestAnsi(32767, FALSE, 0, ERROR_INVALID_PARAMETER);
    TestAnsi(65534, FALSE, 0, ERROR_INVALID_PARAMETER);
    TestAnsi(65535, FALSE, 0, ERROR_FILENAME_EXCED_RANGE);
    TestAnsi(70000, FALSE, 0, ERROR_FILENAME_EXCED_RANGE);

    TestAnsiFit(10, 11, FALSE);
    TestAnsiFit(10, 12, TRUE);
    TestAnsiFit(32763, 32764, FALSE);
    TestAnsiFit(32763, 32765, TRUE);
    TestAnsiFit(32763, 70000, TRUE);
    TestAnsiFit(32764, 32766, FALSE);
    TestAnsiFit(32764, 70000, FALSE);
    TestAnsiFit(32766, 70000, FALSE);

    SetEnvironmentVariableW(L"LNTX", NULL);
    SetEnvironmentVariableW(L"LNTS", NULL);
    HeapFree(GetProcessHeap(), 0, Source);
    HeapFree(GetProcessHeap(), 0, Target);
    HeapFree(GetProcessHeap(), 0, SourceA);
    HeapFree(GetProcessHeap(), 0, TargetA);
}
