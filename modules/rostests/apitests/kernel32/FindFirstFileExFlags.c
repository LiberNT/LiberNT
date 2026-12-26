/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the FindFirstFileExW information levels and additional flags
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

#ifndef FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY
#define FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY 0x00000004
#endif

#define FIRST_FILE_NAME L"alpha.txt"
#define SECOND_FILE_NAME L"beta.txt"
#define COLLISION_FILE_NAME L"owner.txt"
#define COLLISION_FILE_TEXT "owner"

typedef struct _FIND_EX_CASE
{
    FINDEX_INFO_LEVELS InfoLevel;
    DWORD Flags;
} FIND_EX_CASE;

typedef struct _FIND_ENUMERATION
{
    DWORD Entries;
    DWORD FirstFile;
    DWORD SecondFile;
    DWORD EndError;
} FIND_ENUMERATION, *PFIND_ENUMERATION;

static const FIND_EX_CASE TestCases[] =
{
    { FindExInfoStandard, 0 },
    { FindExInfoStandard, FIND_FIRST_EX_LARGE_FETCH },
    { FindExInfoStandard, FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY },
    { FindExInfoStandard, FIND_FIRST_EX_LARGE_FETCH | FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY },
    { FindExInfoStandard, FIND_FIRST_EX_CASE_SENSITIVE },
    { FindExInfoStandard, FIND_FIRST_EX_CASE_SENSITIVE | FIND_FIRST_EX_LARGE_FETCH },
    { FindExInfoBasic, 0 },
    { FindExInfoBasic, FIND_FIRST_EX_LARGE_FETCH },
    { FindExInfoBasic, FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY },
    { FindExInfoBasic, FIND_FIRST_EX_LARGE_FETCH | FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY },
    { FindExInfoBasic, FIND_FIRST_EX_CASE_SENSITIVE },
    { FindExInfoBasic, FIND_FIRST_EX_CASE_SENSITIVE | FIND_FIRST_EX_LARGE_FETCH }
};

static
BOOL
CreateTestFile(
    _In_ PCWSTR Path)
{
    HANDLE File;
    DWORD Written;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%S) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(File, "x", 1, &Written, NULL);
    CloseHandle(File);
    return TRUE;
}

static
BOOL
WriteCollisionFile(
    _In_ PCWSTR Path)
{
    HANDLE File;
    DWORD Written;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%S) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    Success = WriteFile(File, COLLISION_FILE_TEXT, sizeof(COLLISION_FILE_TEXT) - 1, &Written, NULL) &&
              Written == sizeof(COLLISION_FILE_TEXT) - 1;
    ok(Success, "WriteFile(%S) failed with %lu\n", Path, GetLastError());
    ok(CloseHandle(File), "CloseHandle(%S) failed with %lu\n", Path, GetLastError());
    return Success;
}

static
BOOL
VerifyCollisionFile(
    _In_ PCWSTR Path)
{
    CHAR Buffer[sizeof(COLLISION_FILE_TEXT)];
    HANDLE File;
    DWORD BytesRead;
    BOOL Success;

    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%S) for verification failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;

    BytesRead = 0;
    Success = ReadFile(File, Buffer, sizeof(Buffer), &BytesRead, NULL) &&
              BytesRead == sizeof(COLLISION_FILE_TEXT) - 1 &&
              memcmp(Buffer, COLLISION_FILE_TEXT, sizeof(COLLISION_FILE_TEXT) - 1) == 0;
    ok(Success, "collision file contents did not survive the setup collision\n");
    ok(CloseHandle(File), "CloseHandle(%S) failed with %lu\n", Path, GetLastError());
    return Success;
}

static
VOID
CountOpenEntries(
    _In_ HANDLE Find,
    _Inout_ PWIN32_FIND_DATAW Data,
    _Out_ PFIND_ENUMERATION Result)
{
    ZeroMemory(Result, sizeof(*Result));
    do
    {
        Result->Entries++;
        if (!_wcsicmp(Data->cFileName, FIRST_FILE_NAME))
            Result->FirstFile++;
        else if (!_wcsicmp(Data->cFileName, SECOND_FILE_NAME))
            Result->SecondFile++;
        SetLastError(0xdeadbeef);
    } while (FindNextFileW(Find, Data));
    Result->EndError = GetLastError();
}

static
VOID
EnumeratePlain(
    _In_ PCWSTR Pattern,
    _Out_ PFIND_ENUMERATION Result)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    ZeroMemory(Result, sizeof(*Result));
    Find = FindFirstFileW(Pattern, &Data);
    ok(Find != INVALID_HANDLE_VALUE, "FindFirstFileW failed with %lu\n", GetLastError());
    if (Find == INVALID_HANDLE_VALUE)
        return;

    CountOpenEntries(Find, &Data, Result);
    ok(Result->EndError == ERROR_NO_MORE_FILES, "FindNextFileW at the end failed with %lu\n", Result->EndError);
    ok(FindClose(Find), "FindClose failed with %lu\n", GetLastError());
}

static
VOID
EnumerateEx(
    _In_ PCWSTR Pattern,
    _In_ const FIND_EX_CASE *TestCase,
    _Out_ PFIND_ENUMERATION Result)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;

    ZeroMemory(Result, sizeof(*Result));
    Find = FindFirstFileExW(Pattern, TestCase->InfoLevel, &Data, FindExSearchNameMatch, NULL, TestCase->Flags);
    ok(Find != INVALID_HANDLE_VALUE, "FindFirstFileExW(info level %d, flags 0x%lx) failed with %lu\n",
       TestCase->InfoLevel, TestCase->Flags, GetLastError());
    if (Find == INVALID_HANDLE_VALUE)
        return;

    CountOpenEntries(Find, &Data, Result);
    ok(Result->EndError == ERROR_NO_MORE_FILES,
       "FindNextFileW(info level %d, flags 0x%lx) at the end failed with %lu\n",
       TestCase->InfoLevel, TestCase->Flags, Result->EndError);
    ok(FindClose(Find), "FindClose failed with %lu\n", GetLastError());
}

static
VOID
TestInvalidInfoLevel(
    _In_ PCWSTR Pattern)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Find = FindFirstFileExW(Pattern, (FINDEX_INFO_LEVELS)77, &Data, FindExSearchNameMatch, NULL, 0);
    Error = GetLastError();
    ok(Find == INVALID_HANDLE_VALUE, "FindFirstFileExW with info level 77 succeeded\n");
    ok(Error == ERROR_INVALID_PARAMETER, "FindFirstFileExW with info level 77 failed with %lu\n", Error);
    if (Find != INVALID_HANDLE_VALUE)
        FindClose(Find);
}


static
VOID
TestAnsiEntryPoint(
    _In_ PCWSTR Pattern)
{
    static const DWORD AnsiFlags[] =
    {
        FIND_FIRST_EX_ON_DISK_ENTRIES_ONLY,
        FIND_FIRST_EX_CASE_SENSITIVE | FIND_FIRST_EX_LARGE_FETCH
    };
    CHAR PatternA[MAX_PATH];
    WIN32_FIND_DATAA Data;
    HANDLE Find;
    ULONG Index;
    int Length;

    Length = WideCharToMultiByte(CP_ACP, 0, Pattern, -1, PatternA, ARRAYSIZE(PatternA), NULL, NULL);
    ok(Length != 0, "WideCharToMultiByte failed with %lu\n", GetLastError());
    if (Length == 0)
        return;

    for (Index = 0; Index < ARRAYSIZE(AnsiFlags); Index++)
    {
        SetLastError(0xdeadbeef);
        Find = FindFirstFileExA(PatternA, FindExInfoBasic, &Data, FindExSearchNameMatch, NULL, AnsiFlags[Index]);
        ok(Find != INVALID_HANDLE_VALUE, "FindFirstFileExA with flags 0x%lx failed with %lu\n",
           AnsiFlags[Index], GetLastError());
        if (Find != INVALID_HANDLE_VALUE)
            ok(FindClose(Find), "FindClose failed with %lu\n", GetLastError());
    }
}

static
VOID
TraceUnknownFlags(
    _In_ PCWSTR Pattern)
{
    WIN32_FIND_DATAW Data;
    HANDLE Find;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Find = FindFirstFileExW(Pattern, FindExInfoStandard, &Data, FindExSearchNameMatch, NULL, 0x8);
    Error = GetLastError();
    trace("FindFirstFileExW with flags 0x8 returned %p, error %lu\n", Find, Error);
    if (Find != INVALID_HANDLE_VALUE)
        FindClose(Find);
}

START_TEST(FindFirstFileExFlags)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR Base[MAX_PATH];
    WCHAR CollisionDirectory[MAX_PATH];
    WCHAR CollisionFilePath[MAX_PATH];
    WCHAR Directory[MAX_PATH];
    WCHAR Pattern[MAX_PATH];
    WCHAR PathA[MAX_PATH];
    WCHAR PathB[MAX_PATH];
    FIND_ENUMERATION Expected;
    FIND_ENUMERATION Result;
    HRESULT HrBase;
    HRESULT HrCollisionDirectory;
    HRESULT HrCollisionFile;
    HRESULT HrDirectory;
    HRESULT HrPathA;
    HRESULT HrPathB;
    HRESULT HrPattern;
    DWORD Error;
    DWORD Length;
    ULONG Attempt;
    ULONG BaseIndex;
    ULONG Index;
    BOOL HaveDirectory = FALSE;
    BOOL HaveFileA = FALSE;
    BOOL HaveFileB = FALSE;
    BOOL HaveCollisionDirectory = FALSE;
    BOOL HaveCollisionFile = FALSE;

    Length = GetTempPathW(ARRAYSIZE(TempPath), TempPath);
    ok(Length != 0 && Length < ARRAYSIZE(TempPath), "GetTempPathW failed with %lu\n", GetLastError());
    if (Length == 0 || Length >= ARRAYSIZE(TempPath))
        return;

    for (BaseIndex = 0; BaseIndex < 64 && !HaveCollisionDirectory; BaseIndex++)
    {
        HrBase = StringCchPrintfW(Base, ARRAYSIZE(Base), L"%sffexflags%lx-%lu",
                                  TempPath, GetCurrentProcessId(), BaseIndex);
        ok(SUCCEEDED(HrBase), "formatting the base directory failed with 0x%lx\n", HrBase);
        if (FAILED(HrBase))
            return;

        HrCollisionDirectory = StringCchPrintfW(CollisionDirectory, ARRAYSIZE(CollisionDirectory), L"%s-0", Base);
        ok(SUCCEEDED(HrCollisionDirectory),
           "formatting the collision directory failed with 0x%lx\n", HrCollisionDirectory);
        if (FAILED(HrCollisionDirectory))
            return;

        if (GetFileAttributesW(CollisionDirectory) != INVALID_FILE_ATTRIBUTES)
            continue;

        HaveCollisionDirectory = CreateDirectoryW(CollisionDirectory, NULL);
        if (!HaveCollisionDirectory)
        {
            Error = GetLastError();
            if (Error == ERROR_ALREADY_EXISTS)
                continue;
            ok(FALSE, "CreateDirectoryW(%S) failed with %lu\n", CollisionDirectory, Error);
            return;
        }
    }
    ok(HaveCollisionDirectory, "could not create a controlled collision directory\n");

    if (HaveCollisionDirectory)
    {
        HrCollisionFile = StringCchPrintfW(CollisionFilePath, ARRAYSIZE(CollisionFilePath), L"%s\\%s",
                                           CollisionDirectory, COLLISION_FILE_NAME);
        ok(SUCCEEDED(HrCollisionFile), "formatting the collision file failed with 0x%lx\n", HrCollisionFile);
        if (SUCCEEDED(HrCollisionFile))
            HaveCollisionFile = WriteCollisionFile(CollisionFilePath);
    }

    if (HaveCollisionFile)
    {
        for (Attempt = 0; Attempt < 64 && !HaveDirectory; Attempt++)
        {
            HrDirectory = StringCchPrintfW(Directory, ARRAYSIZE(Directory), L"%s-%lu", Base, Attempt);
            ok(SUCCEEDED(HrDirectory), "formatting the test directory failed with 0x%lx\n", HrDirectory);
            if (FAILED(HrDirectory))
                break;

            HaveDirectory = CreateDirectoryW(Directory, NULL);
            if (HaveDirectory)
            {
                ok(Attempt != 0, "test setup claimed the controlled collision directory\n");
                break;
            }

            Error = GetLastError();
            if (Error == ERROR_ALREADY_EXISTS)
                continue;

            ok(FALSE, "CreateDirectoryW(%S) failed with %lu\n", Directory, Error);
            break;
        }
        ok(HaveDirectory, "could not claim a fresh test directory\n");
        ok(VerifyCollisionFile(CollisionFilePath), "the controlled collision contents were modified\n");
    }

    if (HaveDirectory)
    {
        HrPathA = StringCchPrintfW(PathA, ARRAYSIZE(PathA), L"%s\\%s", Directory, FIRST_FILE_NAME);
        ok(SUCCEEDED(HrPathA), "formatting the first file path failed with 0x%lx\n", HrPathA);
        HrPathB = StringCchPrintfW(PathB, ARRAYSIZE(PathB), L"%s\\%s", Directory, SECOND_FILE_NAME);
        ok(SUCCEEDED(HrPathB), "formatting the second file path failed with 0x%lx\n", HrPathB);
        HrPattern = StringCchPrintfW(Pattern, ARRAYSIZE(Pattern), L"%s\\*", Directory);
        ok(SUCCEEDED(HrPattern), "formatting the search pattern failed with 0x%lx\n", HrPattern);

        if (SUCCEEDED(HrPathA) && SUCCEEDED(HrPathB) && SUCCEEDED(HrPattern))
        {
            HaveFileA = CreateTestFile(PathA);
            if (HaveFileA)
                HaveFileB = CreateTestFile(PathB);
        }
    }

    if (HaveFileA && HaveFileB)
    {
        EnumeratePlain(Pattern, &Expected);
        ok(Expected.FirstFile == 1, "FindFirstFileW enumerated %S %lu times\n", FIRST_FILE_NAME, Expected.FirstFile);
        ok(Expected.SecondFile == 1, "FindFirstFileW enumerated %S %lu times\n", SECOND_FILE_NAME, Expected.SecondFile);

        for (Index = 0; Index < ARRAYSIZE(TestCases); Index++)
        {
            EnumerateEx(Pattern, &TestCases[Index], &Result);
            ok(Result.Entries == Expected.Entries,
               "info level %d, flags 0x%lx enumerated %lu entries, expected %lu\n",
               TestCases[Index].InfoLevel, TestCases[Index].Flags, Result.Entries, Expected.Entries);
            ok(Result.FirstFile == 1, "info level %d, flags 0x%lx enumerated %S %lu times\n",
               TestCases[Index].InfoLevel, TestCases[Index].Flags, FIRST_FILE_NAME, Result.FirstFile);
            ok(Result.SecondFile == 1, "info level %d, flags 0x%lx enumerated %S %lu times\n",
               TestCases[Index].InfoLevel, TestCases[Index].Flags, SECOND_FILE_NAME, Result.SecondFile);
        }

        TestInvalidInfoLevel(Pattern);
        TestAnsiEntryPoint(Pattern);
        TraceUnknownFlags(Pattern);
    }

    if (HaveFileB)
        ok(DeleteFileW(PathB), "DeleteFileW(%S) failed with %lu\n", PathB, GetLastError());
    if (HaveFileA)
        ok(DeleteFileW(PathA), "DeleteFileW(%S) failed with %lu\n", PathA, GetLastError());
    if (HaveDirectory)
        ok(RemoveDirectoryW(Directory), "RemoveDirectoryW(%S) failed with %lu\n", Directory, GetLastError());
    if (HaveCollisionFile)
        ok(DeleteFileW(CollisionFilePath), "DeleteFileW(%S) failed with %lu\n", CollisionFilePath, GetLastError());
    if (HaveCollisionDirectory)
        ok(RemoveDirectoryW(CollisionDirectory),
           "RemoveDirectoryW(%S) failed with %lu\n", CollisionDirectory, GetLastError());
}
