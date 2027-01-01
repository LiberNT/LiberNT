/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths that are made canonical, combined and appended, with flags, small buffers and long names
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shlwapi.h>
#include <strsafe.h>
#include "pathcases.h"

#define TRAILING_BACKSLASH 0x20

static HRESULT (WINAPI *Canonicalize)(PWSTR, SIZE_T, PCWSTR, ULONG);
static HRESULT (WINAPI *Combine)(PWSTR, SIZE_T, PCWSTR, PCWSTR, ULONG);
static HRESULT (WINAPI *Append)(PWSTR, SIZE_T, PCWSTR, ULONG);
static HRESULT (WINAPI *AllocateCanonical)(PCWSTR, ULONG, PWSTR *);
static HRESULT (WINAPI *AllocateCombined)(PCWSTR, PCWSTR, ULONG, PWSTR *);
static WCHAR Path[50000], Result[50000];

static VOID
CanonicalResults(VOID)
{
    ULONG Index, Flags;
    HRESULT hr;

    for (Index = 0; Index < _countof(CanonicalPaths); Index++)
    {
        PCWSTR Expected = CanonicalPaths[Index].Expected;

        Flags = CanonicalPaths[Index].Flags;
        wcscpy(Result, L"unchanged");
        hr = Canonicalize(Result, 300, CanonicalPaths[Index].Path, Flags);
        ok(hr == S_OK, "%ls, flags %#lx: result %#lx\n", CanonicalPaths[Index].Path, Flags, hr);
        ok(!wcscmp(Result, Expected), "%ls, flags %#lx: %ls, expected %ls\n", CanonicalPaths[Index].Path, Flags, Result, Expected);
        if (Flags)
            continue;
        wcscpy(Result, L"unchanged");
        ok(PathCanonicalizeW(Result, CanonicalPaths[Index].Path) == TRUE, "%ls failed\n", CanonicalPaths[Index].Path);
        ok(!wcscmp(Result, Expected), "%ls: %ls, expected %ls\n", CanonicalPaths[Index].Path, Result, Expected);
    }
}

static VOID
Pairs(VOID)
{
    ULONG Index, Flags;
    PWSTR Combined;
    HRESULT hr;

    for (Index = 0; Index < _countof(PathPairs); Index++)
    {
        PCWSTR First = PathPairs[Index].First, Second = PathPairs[Index].Second, Expected = PathPairs[Index].Combined;

        Flags = PathPairs[Index].Flags;
        wcscpy(Result, L"unchanged");
        hr = Combine(Result, 300, First, Second, Flags);
        ok(hr == (Expected ? S_OK : E_INVALIDARG), "%ls + %ls, flags %#lx: result %#lx\n", First, Second, Flags, hr);
        ok(!wcscmp(Result, Expected ? Expected : L""), "%ls + %ls, flags %#lx: %ls, expected %ls\n", First, Second, Flags,
           Result, Expected);
        Combined = Path;
        hr = AllocateCombined(First, Second, Flags, &Combined);
        ok(hr == (Expected ? S_OK : E_INVALIDARG), "%ls + %ls, flags %#lx: result %#lx\n", First, Second, Flags, hr);
        ok(Expected ? Combined && !wcscmp(Combined, Expected) : !Combined, "%ls + %ls, flags %#lx: %ls, expected %ls\n", First,
           Second, Flags, Combined, Expected);
        if (hr == S_OK)
            LocalFree(Combined);

        wcscpy(Result, First);
        hr = Append(Result, 300, Second, Flags);
        ok(hr == S_OK, "%ls and %ls, flags %#lx: result %#lx\n", First, Second, Flags, hr);
        ok(!wcscmp(Result, PathPairs[Index].Appended), "%ls and %ls, flags %#lx: %ls, expected %ls\n", First, Second, Flags,
           Result, PathPairs[Index].Appended);
        if (Flags)
            continue;
        wcscpy(Result, L"unchanged");
        ok(PathCombineW(Result, First, Second) == (Expected ? Result : NULL), "%ls + %ls: wrong result\n", First, Second);
        ok(!wcscmp(Result, Expected ? Expected : L""), "%ls + %ls: %ls, expected %ls\n", First, Second, Result, Expected);
        wcscpy(Result, First);
        ok(PathAppendW(Result, Second) == TRUE, "%ls and %ls failed\n", First, Second);
        ok(!wcscmp(Result, PathPairs[Index].Appended), "%ls and %ls: %ls, expected %ls\n", First, Second, Result,
           PathPairs[Index].Appended);
    }

    /* A path without a root has none to give */
    wcscpy(Result, L"unchanged");
    hr = Combine(Result, 300, L"dir", L"\\name", 0);
    ok(hr == E_INVALIDARG, "result %#lx\n", hr);
    ok(!*Result, "path %ls\n", Result);
    wcscpy(Result, L"unchanged");
    ok(PathCombineW(Result, L"dir", L"\\name") == NULL, "a name with a backslash was added to a folder without a root\n");
    ok(!*Result, "path %ls\n", Result);
}

static VOID
Buffers(VOID)
{
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < _countof(SmallBuffers); Index++)
    {
        ULONG Size = SmallBuffers[Index].Size;

        wcscpy(Result, L"unchanged");
        hr = Canonicalize(Result, Size, SmallBuffers[Index].Path, 0);
        ok(hr == SmallBuffers[Index].Result, "%ls in %lu characters: result %#lx\n", SmallBuffers[Index].Path, Size, hr);
        ok(!wcscmp(Result, SmallBuffers[Index].Expected), "%ls in %lu characters: %ls\n", SmallBuffers[Index].Path, Size, Result);
    }

    wcscpy(Result, L"unchanged");
    ok(Canonicalize(Result, 0, L"a", 0) == E_INVALIDARG, "a buffer without room\n");
    ok(!wcscmp(Result, L"unchanged"), "path %ls\n", Result);
    ok(Canonicalize(Result, 32769, L"a", 0) == E_INVALIDARG, "a buffer that is too large\n");
    ok(!*Result, "path %ls\n", Result);
}

static VOID
MakePath(
    _In_ const char *Form)
{
    ULONG Length = 0, Count, Index;

    while (*Form)
    {
        if (*Form != '<')
        {
            Path[Length++] = (UCHAR)*Form++;
            continue;
        }
        for (Count = 0, Form++; *Form != '>'; Form++)
            Count = Count * 10 + *Form - '0';
        for (Index = 0; Index < Count; Index++)
            Path[Length++] = L'a' + Index % 26;
        Form++;
    }
    Path[Length] = UNICODE_NULL;
}

static VOID
Lengths(VOID)
{
    ULONG Index;
    HRESULT hr;

    for (Index = 0; Index < _countof(LongPaths); Index++)
    {
        PCWSTR Start = LongPaths[Index].Start;
        ULONG Size = LongPaths[Index].Size, Flags = LongPaths[Index].Flags;

        MakePath(LongPaths[Index].Path);
        wcscpy(Result, L"unchanged");
        hr = Canonicalize(Result, Size, Path, Flags);
        ok(hr == LongPaths[Index].Result, "%s, size %lu, flags %#lx: result %#lx\n", LongPaths[Index].Path, Size, Flags, hr);
        ok(wcslen(Result) == LongPaths[Index].Length && !wcsncmp(Result, Start, wcslen(Start)),
           "%s, size %lu, flags %#lx: %Iu characters, %.12ls\n", LongPaths[Index].Path, Size, Flags, wcslen(Result), Result);
    }
}

static VOID
Drives(VOID)
{
    PWSTR Drive = NULL;

    ok(AllocateCanonical(L"C:", 0, &Drive) == S_OK, "no path\n");
    ok(Drive && !wcscmp(Drive, L"C:"), "path %ls\n", Drive);
    LocalFree(Drive);
    Drive = NULL;
    ok(AllocateCanonical(L"C:", TRAILING_BACKSLASH, &Drive) == S_OK, "no path\n");
    ok(Drive && !wcscmp(Drive, L"C:\\"), "path %ls\n", Drive);
    LocalFree(Drive);
    Drive = NULL;
    ok(AllocateCombined(L"dir", L"C:", 0, &Drive) == S_OK, "no path\n");
    ok(Drive && !wcscmp(Drive, L"C:\\"), "path %ls\n", Drive);
    LocalFree(Drive);
}

START_TEST(PathCchRules)
{
    HMODULE Module = GetModuleHandleW(L"kernelbase.dll");

    Canonicalize = (PVOID)GetProcAddress(Module, "PathCchCanonicalizeEx");
    Combine = (PVOID)GetProcAddress(Module, "PathCchCombineEx");
    Append = (PVOID)GetProcAddress(Module, "PathCchAppendEx");
    AllocateCanonical = (PVOID)GetProcAddress(Module, "PathAllocCanonicalize");
    AllocateCombined = (PVOID)GetProcAddress(Module, "PathAllocCombine");
    if (!Canonicalize || !Combine || !Append || !AllocateCanonical || !AllocateCombined)
    {
        skip("no path functions\n");
        return;
    }

    CanonicalResults();
    Pairs();
    Buffers();
    Lengths();
    Drives();
}
