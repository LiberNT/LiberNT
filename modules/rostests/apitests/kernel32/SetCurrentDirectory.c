/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for SetCurrentDirectory
 * PROGRAMMER:      Thomas Faber <thomas.faber@reactos.org>
 */

#include "precomp.h"

static
VOID
SetUnrelatedDirectory(VOID)
{
    WCHAR Buffer[MAX_PATH];
    BOOL Ret;

    GetWindowsDirectoryW(Buffer, sizeof(Buffer) / sizeof(WCHAR));
    Ret = SetCurrentDirectoryW(Buffer);
    ok(Ret == TRUE, "SetCurrentDirectoryW failed\n");
}

static
VOID
TestSetCurrentDirectoryA(VOID)
{
    BOOL Ret;
    CHAR Buffer[MAX_PATH];
    DWORD Length;

    SetUnrelatedDirectory();

    Ret = SetCurrentDirectoryA("C:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryA failed\n");
    Length = GetCurrentDirectoryA(sizeof(Buffer), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!strcmp(Buffer, "C:\\"), "Current directory is %s\n", Buffer);

    /* Same directory - succeeds */
    Ret = SetCurrentDirectoryA("C:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryA failed\n");
    Length = GetCurrentDirectoryA(sizeof(Buffer), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!strcmp(Buffer, "C:\\"), "Current directory is %s\n", Buffer);

    /* Same directory, lowercase - succeeds and changes case */
    Ret = SetCurrentDirectoryA("c:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryA failed\n");
    Length = GetCurrentDirectoryA(sizeof(Buffer), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!strcmp(Buffer, "c:\\"), "Current directory is %s\n", Buffer);

    SetUnrelatedDirectory();

    /* Now this one does change case */
    Ret = SetCurrentDirectoryA("c:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryA failed\n");
    Length = GetCurrentDirectoryA(sizeof(Buffer), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!strcmp(Buffer, "c:\\"), "Current directory is %s\n", Buffer);
}

static
VOID
TestSetCurrentDirectoryW(VOID)
{
    BOOL Ret;
    WCHAR Buffer[MAX_PATH];
    DWORD Length;

    SetUnrelatedDirectory();

    Ret = SetCurrentDirectoryW(L"C:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryW failed\n");
    Length = GetCurrentDirectoryW(sizeof(Buffer) / sizeof(WCHAR), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!wcscmp(Buffer, L"C:\\"), "Current directory is %ls\n", Buffer);

    /* Same directory - succeeds */
    Ret = SetCurrentDirectoryW(L"C:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryW failed\n");
    Length = GetCurrentDirectoryW(sizeof(Buffer) / sizeof(WCHAR), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!wcscmp(Buffer, L"C:\\"), "Current directory is %ls\n", Buffer);

    /* Same directory, lowercase - succeeds and changes case */
    Ret = SetCurrentDirectoryW(L"c:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryW failed\n");
    Length = GetCurrentDirectoryW(sizeof(Buffer) / sizeof(WCHAR), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!wcscmp(Buffer, L"c:\\"), "Current directory is %ls\n", Buffer);

    SetUnrelatedDirectory();

    /* Now this one does change case */
    Ret = SetCurrentDirectoryW(L"c:\\");
    ok(Ret == TRUE, "SetCurrentDirectoryW failed\n");
    Length = GetCurrentDirectoryW(sizeof(Buffer) / sizeof(WCHAR), Buffer);
    ok(Length == 3, "Length = %lu\n", Length);
    ok(!wcscmp(Buffer, L"c:\\"), "Current directory is %ls\n", Buffer);
}

static
VOID
TestLongDirectories(VOID)
{
    static const struct { ULONG Chars; DWORD Existing; DWORD Missing; } Tests[] =
    {
        { 257, ERROR_SUCCESS, ERROR_PATH_NOT_FOUND },
        { 258, ERROR_SUCCESS, ERROR_PATH_NOT_FOUND },
        { 259, ERROR_FILENAME_EXCED_RANGE, ERROR_PATH_NOT_FOUND },
        { 260, ERROR_FILENAME_EXCED_RANGE, ERROR_FILENAME_EXCED_RANGE },
        { 300, ERROR_FILENAME_EXCED_RANGE, ERROR_FILENAME_EXCED_RANGE },
    };
    WCHAR Root[MAX_PATH], Name[8 + 300], Current[MAX_PATH];
    const PWSTR Path = Name + 4;
    ULONG i, k, Exists, RootLength;
    DWORD Error, Expected;
    BOOL Ret;

    GetTempPathW(ARRAYSIZE(Root), Root);
    wcscat(Root, L"lntcwd");
    RootLength = (ULONG)wcslen(Root);
    ok(CreateDirectoryW(Root, NULL), "CreateDirectoryW failed with %lu\n", GetLastError());

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        wcscpy(Name, L"\\\\?\\");
        wcscat(Name, Root);
        for (k = RootLength; k < Tests[i].Chars; k++)
            Path[k] = k == RootLength || k == 150 ? L'\\' : L'x';
        Path[k] = UNICODE_NULL;

        for (Exists = 0; Exists < 2; Exists++)
        {
            if (Exists)
            {
                Path[150] = UNICODE_NULL;
                ok(CreateDirectoryW(Name, NULL), "%lu: error %lu\n", Tests[i].Chars, GetLastError());
                Path[150] = L'\\';
                ok(CreateDirectoryW(Name, NULL), "%lu: error %lu\n", Tests[i].Chars, GetLastError());
            }
            SetUnrelatedDirectory();
            Expected = Exists ? Tests[i].Existing : Tests[i].Missing;
            SetLastError(ERROR_SUCCESS);
            Ret = SetCurrentDirectoryW(Path);
            Error = GetLastError();
            ok(Ret == (Expected == ERROR_SUCCESS), "%lu, exists %lu: returned %d\n", Tests[i].Chars, Exists, Ret);
            ok(Error == Expected, "%lu, exists %lu: error %lu\n", Tests[i].Chars, Exists, Error);
            if (Ret)
            {
                GetCurrentDirectoryW(ARRAYSIZE(Current), Current);
                ok(!wcscmp(Current, Path), "%lu: current directory is %ls\n", Tests[i].Chars, Current);
            }
        }
        SetUnrelatedDirectory();
        ok(RemoveDirectoryW(Name), "%lu: error %lu\n", Tests[i].Chars, GetLastError());
        Path[150] = UNICODE_NULL;
        ok(RemoveDirectoryW(Name), "%lu: error %lu\n", Tests[i].Chars, GetLastError());
    }
    ok(RemoveDirectoryW(Root), "RemoveDirectoryW failed with %lu\n", GetLastError());
}

START_TEST(SetCurrentDirectory)
{
    TestSetCurrentDirectoryA();
    TestSetCurrentDirectoryW();
    TestLongDirectories();
}
