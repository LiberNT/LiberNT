/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names that begin or end with dots are names, and a path that is too long is not cut
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <shlwapi.h>

static VOID
CheckCombine(
    _In_ int Line,
    _In_opt_ PCWSTR Folder,
    _In_opt_ PCWSTR Name,
    _In_ PCWSTR Expected)
{
    WCHAR Path[MAX_PATH] = L"unchanged";
    PWSTR Result = PathCombineW(Path, Folder, Name);

    ok_(__FILE__, Line)(Result == Path, "result %p\n", Result);
    ok_(__FILE__, Line)(!wcscmp(Path, Expected), "%ls + %ls: %ls, expected %ls\n", Folder, Name, Path, Expected);
}

static VOID
CheckCanonical(
    _In_ int Line,
    _In_ PCWSTR Text,
    _In_ PCWSTR Expected)
{
    WCHAR Path[MAX_PATH] = L"unchanged";
    BOOL Result = PathCanonicalizeW(Path, Text);

    ok_(__FILE__, Line)(Result == TRUE, "result %d\n", Result);
    ok_(__FILE__, Line)(!wcscmp(Path, Expected), "%ls: %ls, expected %ls\n", Text, Path, Expected);
}

#define COMBINE(Folder, Name, Expected) CheckCombine(__LINE__, Folder, Name, Expected)
#define CANONICAL(Text, Expected) CheckCanonical(__LINE__, Text, Expected)

static VOID
Names(VOID)
{
    CHAR Path[MAX_PATH];

    COMBINE(L"C:\\dir", L"..foo", L"C:\\dir\\..foo");
    COMBINE(L"C:\\dir", L"...foo", L"C:\\dir\\...foo");
    COMBINE(L"C:\\Users\\me\\docs", L"..foo", L"C:\\Users\\me\\docs\\..foo");
    COMBINE(L"C:\\dir", L"..foo\\bar", L"C:\\dir\\..foo\\bar");
    COMBINE(L"C:\\dir", L"..foo\\..\\bar", L"C:\\dir\\bar");
    COMBINE(L"C:\\dir", L".foo", L"C:\\dir\\.foo");
    COMBINE(L"C:\\dir", L"foo..\\bar", L"C:\\dir\\foo..\\bar");
    COMBINE(L"C:\\dir", L".. foo", L"C:\\dir\\.. foo");
    COMBINE(L"C:\\", L"..foo", L"C:\\..foo");
    COMBINE(L"\\\\server\\share\\dir", L"..foo", L"\\\\server\\share\\dir\\..foo");
    COMBINE(L"\\\\server\\share", L"..foo", L"\\\\server\\share\\..foo");
    COMBINE(L"dir", L"..foo", L"dir\\..foo");
    COMBINE(NULL, L"..foo", L"..foo");
    COMBINE(L"C:\\dir\\..foo", NULL, L"C:\\dir\\..foo");

    /* These are no names */
    COMBINE(L"C:\\dir", L"..", L"C:\\");
    COMBINE(L"C:\\dir\\sub", L"..", L"C:\\dir");
    COMBINE(L"C:\\dir\\sub", L"..\\foo", L"C:\\dir\\foo");
    COMBINE(L"C:\\dir\\sub", L"..\\..foo", L"C:\\dir\\..foo");
    COMBINE(L"C:\\dir\\sub", L"..\\..\\..\\foo", L"C:\\foo");
    COMBINE(L"\\\\server\\share\\dir", L"..", L"\\\\server\\share");

    CANONICAL(L"C:\\dir\\..foo", L"C:\\dir\\..foo");
    CANONICAL(L"\\..foo", L"\\..foo");
    CANONICAL(L"dir\\..foo\\..", L"dir");
    CANONICAL(L"C:\\dir\\..foo\\sub\\..", L"C:\\dir\\..foo");

    ok(PathCombineA(Path, "C:\\dir", "..foo") == Path && !strcmp(Path, "C:\\dir\\..foo"), "%s\n", Path);
    ok(PathCanonicalizeA(Path, "C:\\dir\\..foo") && !strcmp(Path, "C:\\dir\\..foo"), "%s\n", Path);
    strcpy(Path, "C:\\dir");
    ok(PathAppendA(Path, "..foo") && !strcmp(Path, "C:\\dir\\..foo"), "%s\n", Path);
}

/* A path with this many characters */
static VOID
MakePath(
    _Out_writes_(Length + 1) PWSTR Path,
    _In_ ULONG Length)
{
    ULONG Index;

    for (Index = 0; Index < Length; Index++)
        Path[Index] = L'a' + Index % 26;
    CopyMemory(Path, L"C:\\", 3 * sizeof(WCHAR));
    Path[Length] = UNICODE_NULL;
}

static VOID
Lengths(VOID)
{
    WCHAR Long[301], Path[MAX_PATH];
    BOOL Result;

    MakePath(Long, MAX_PATH - 1);
    COMBINE(NULL, Long, Long);
    COMBINE(Long, NULL, Long);
    COMBINE(L"C:\\dir", Long, Long);
    CANONICAL(Long, Long);

    MakePath(Long, MAX_PATH);
    wcscpy(Path, L"unchanged");
    ok(PathCombineW(Path, NULL, Long) == NULL, "a path of 260 characters has room\n");
    ok(!*Path, "path %ls\n", Path);
    wcscpy(Path, L"unchanged");
    ok(PathCombineW(Path, Long, NULL) == NULL, "a folder of 260 characters has room\n");
    ok(!*Path, "path %ls\n", Path);
    MakePath(Long, 300);
    wcscpy(Path, L"unchanged");
    ok(PathCombineW(Path, L"C:\\dir", Long) == NULL, "a path of 300 characters has room\n");
    ok(!*Path, "path %ls\n", Path);
    wcscpy(Path, L"unchanged");
    SetLastError(0xDEAD);
    Result = PathCanonicalizeW(Path, Long);
    ok(!Result, "a path of 300 characters has room\n");
    ok(GetLastError() == ERROR_FILENAME_EXCED_RANGE, "error %lu\n", GetLastError());
    ok(!*Path, "path %ls\n", Path);
}

START_TEST(PathCombineNames)
{
    Names();
    Lengths();
}
