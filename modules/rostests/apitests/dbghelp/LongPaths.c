/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Paths and search path elements longer than MAX_PATH
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <dbghelp.h>
#include <strsafe.h>

#define LONG_LENGTH 300

static CHAR TempDirA[MAX_PATH];
static WCHAR TempDirW[MAX_PATH];
static CHAR LongNameA[LONG_LENGTH + 1];
static WCHAR LongNameW[LONG_LENGTH + 1];

static
VOID
TestMakePath(VOID)
{
    CHAR Directory[1024], Path[1024];
    DWORD Expected, Error;
    BOOL Result;

    StringCbPrintfA(Directory, sizeof(Directory), "%s\\%s", TempDirA, LongNameA);
    SetLastError(0xdeadbeef);
    ok(!CreateDirectoryA(Directory, NULL), "The long directory was made\n");
    Expected = GetLastError();

    StringCbPrintfA(Path, sizeof(Path), "%s\\file", Directory);
    SetLastError(0xdeadbeef);
    Result = MakeSureDirectoryPathExists(Path);
    Error = GetLastError();
    ok(!Result, "A directory of %u characters exists\n", (UINT)strlen(Directory));
    ok(Error == Expected, "Error %lu, expected %lu\n", Error, Expected);

    ok(MakeSureDirectoryPathExists(Directory), "A long file name failed with %lu\n", GetLastError());

    StringCbPrintfA(Path, sizeof(Path), "%s\\made\\%s", TempDirA, LongNameA);
    ok(MakeSureDirectoryPathExists(Path), "A long file name in a new directory failed with %lu\n", GetLastError());
    StringCbPrintfA(Path, sizeof(Path), "%s\\made", TempDirA);
    ok(RemoveDirectoryA(Path), "The new directory was not made, error %lu\n", GetLastError());
}

static
VOID
CheckFind(PCSTR Name, PCWSTR Search, PCWSTR File, BOOL Expected)
{
    CHAR SearchA[2048], FileA[1024], FoundA[MAX_PATH + 1], ExpectedA[MAX_PATH];
    WCHAR Found[MAX_PATH + 1], ExpectedW[MAX_PATH];
    DWORD Error;
    BOOL Result;

    StringCbPrintfW(ExpectedW, sizeof(ExpectedW), L"%s\\lntlong.pdb", TempDirW);
    Found[0] = 0;
    SetLastError(0xdeadbeef);
    Result = SymFindFileInPathW(GetCurrentProcess(), Search, File, NULL, 0, 0, 0, Found, NULL, NULL);
    Error = GetLastError();
    ok(Result == Expected, "%s: result %d, error %lu\n", Name, Result, Error);
    if (Result)
        ok(!_wcsicmp(Found, ExpectedW), "%s: found %S\n", Name, Found);
    else
        ok(Error == ERROR_FILE_NOT_FOUND, "%s: error %lu\n", Name, Error);

    StringCbPrintfA(ExpectedA, sizeof(ExpectedA), "%s\\lntlong.pdb", TempDirA);
    StringCbPrintfA(SearchA, sizeof(SearchA), "%S", Search);
    StringCbPrintfA(FileA, sizeof(FileA), "%S", File);
    FoundA[0] = 0;
    SetLastError(0xdeadbeef);
    Result = SymFindFileInPath(GetCurrentProcess(), SearchA, FileA, NULL, 0, 0, 0, FoundA, NULL, NULL);
    Error = GetLastError();
    ok(Result == Expected, "%s: ANSI result %d, error %lu\n", Name, Result, Error);
    if (Result)
        ok(!_stricmp(FoundA, ExpectedA), "%s: ANSI found %s\n", Name, FoundA);
    else
        ok(Error == ERROR_FILE_NOT_FOUND, "%s: ANSI error %lu\n", Name, Error);
}

static
VOID
TestFindInPath(VOID)
{
    WCHAR Search[2048], File[1024];
    ULONG i;

    CheckFind("short", TempDirW, L"lntlong.pdb", TRUE);

    StringCbPrintfW(Search, sizeof(Search), L"C:\\%s", LongNameW);
    CheckFind("long element", Search, L"lntlong.pdb", FALSE);

    StringCbPrintfW(Search, sizeof(Search), L"C:\\%s;%s", LongNameW, TempDirW);
    CheckFind("long element first", Search, L"lntlong.pdb", TRUE);

    Search[0] = 0;
    for (i = 0; i < 20; i++)
        StringCbCatW(Search, sizeof(Search), L"C:\\lnt-no-such-directory;");
    StringCbCatW(Search, sizeof(Search), TempDirW);
    CheckFind("many elements", Search, L"lntlong.pdb", TRUE);

    StringCbPrintfW(File, sizeof(File), L"C:\\%s\\lntlong.pdb", LongNameW);
    CheckFind("long file path", TempDirW, File, TRUE);
}

static
VOID
TestLongRoot(VOID)
{
    CHAR RootA[1024], FoundA[MAX_PATH + 1];
    WCHAR Root[1024], Found[MAX_PATH + 1];

    StringCbPrintfW(Root, sizeof(Root), L"C:\\%s", LongNameW);
    StringCbPrintfA(RootA, sizeof(RootA), "C:\\%s", LongNameA);
    ok(!SearchTreeForFileW(Root, L"lntnone.pdb", Found), "A file was found\n");
    ok(!SearchTreeForFile(RootA, "lntnone.pdb", FoundA), "A file was found\n");
    ok(!EnumDirTreeW(GetCurrentProcess(), Root, L"lntnone.pdb", Found, NULL, NULL), "A file was found\n");
    ok(!EnumDirTree(GetCurrentProcess(), RootA, "lntnone.pdb", FoundA, NULL, NULL), "A file was found\n");
}

START_TEST(LongPaths)
{
    WCHAR Base[MAX_PATH], OldDir[MAX_PATH], File[MAX_PATH];
    HANDLE Handle;
    ULONG i;

    for (i = 0; i < LONG_LENGTH; i++)
    {
        LongNameA[i] = 'a';
        LongNameW[i] = L'a';
    }
    GetCurrentDirectoryW(RTL_NUMBER_OF(OldDir), OldDir);
    GetTempPathW(RTL_NUMBER_OF(Base), Base);
    StringCbPrintfW(TempDirW, sizeof(TempDirW), L"%slntpath%lu", Base, GetCurrentProcessId());
    StringCbPrintfA(TempDirA, sizeof(TempDirA), "%S", TempDirW);
    ok(CreateDirectoryW(TempDirW, NULL), "The test directory could not be made, error %lu\n", GetLastError());
    StringCbPrintfW(File, sizeof(File), L"%s\\lntlong.pdb", TempDirW);
    Handle = CreateFileW(File, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "The test file could not be made, error %lu\n", GetLastError());
    CloseHandle(Handle);
    ok(SetCurrentDirectoryW(TempDirW), "SetCurrentDirectoryW failed with %lu\n", GetLastError());
    ok(SymInitializeW(GetCurrentProcess(), NULL, FALSE), "SymInitializeW failed with %lu\n", GetLastError());

    TestMakePath();
    TestFindInPath();
    TestLongRoot();

    SymCleanup(GetCurrentProcess());
    SetCurrentDirectoryW(OldDir);
    DeleteFileW(File);
    RemoveDirectoryW(TempDirW);
}
