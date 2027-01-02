/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test CreateFileW directory creation flags
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

#define TEST_SHARES (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)
#define TEST_FLAGS (FILE_ATTRIBUTE_DIRECTORY | FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_POSIX_SEMANTICS)

static void CleanupPath(PCWSTR Path)
{
    DWORD Attributes = GetFileAttributesW(Path);

    if (Attributes == INVALID_FILE_ATTRIBUTES)
        return;
    if (Attributes & FILE_ATTRIBUTE_DIRECTORY)
        RemoveDirectoryW(Path);
    else
        DeleteFileW(Path);
}

static void CheckCreate(PCWSTR Root, INT Index, DWORD Disposition, DWORD Flags, BOOL ExpectDirectory)
{
    WCHAR Path[MAX_PATH];
    HANDLE File;
    DWORD Attributes;
    BOOL IsDirectory = FALSE;

    StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\case%d", Root, Index);
    CleanupPath(Path);
    SetLastError(0xdeadbeef);
    File = CreateFileW(Path, FILE_WRITE_ATTRIBUTES, TEST_SHARES, NULL, Disposition, Flags, NULL);
    ok(File != INVALID_HANDLE_VALUE, "case %d: CreateFileW failed with %lu\n", Index, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    Attributes = GetFileAttributesW(Path);
    ok(Attributes != INVALID_FILE_ATTRIBUTES, "case %d: GetFileAttributesW failed with %lu\n", Index, GetLastError());
    if (Attributes != INVALID_FILE_ATTRIBUTES)
        IsDirectory = (Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    ok(IsDirectory == ExpectDirectory, "case %d: attributes %lx, expected directory %d\n", Index, Attributes, ExpectDirectory);
    CleanupPath(Path);
}

static VOID
CheckBadPath(PCWSTR Name, PCWSTR Path, DWORD ExpectedError)
{
    static const DWORD Dispositions[] = { CREATE_NEW, CREATE_ALWAYS, OPEN_EXISTING, OPEN_ALWAYS };
    HANDLE File;
    DWORD Error;
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Dispositions); ++Index)
    {
        SetLastError(0xdeadbeef);
        File = CreateFileW(Path, GENERIC_WRITE, TEST_SHARES, NULL, Dispositions[Index], 0, NULL);
        Error = GetLastError();
        ok(File == INVALID_HANDLE_VALUE, "%S, disposition %lu: the file was opened\n", Name, Dispositions[Index]);
        ok(Error == ExpectedError, "%S, disposition %lu: got %lu\n", Name, Dispositions[Index], Error);
        if (File != INVALID_HANDLE_VALUE)
            CloseHandle(File);
    }
}

static VOID
CheckBadPaths(PCWSTR Root)
{
    static WCHAR Path[40000];
    SIZE_T Length;

    CheckBadPath(L"empty name", L"", ERROR_PATH_NOT_FOUND);
    CheckBadPath(L"spaces", L"   ", ERROR_PATH_NOT_FOUND);
    StringCchCopyW(Path, ARRAYSIZE(Path), Root);
    for (Length = wcslen(Path); Length < 400; ++Length)
        Path[Length] = Length % 50 ? L'x' : L'\\';
    Path[Length] = UNICODE_NULL;
    CheckBadPath(L"long path", Path, ERROR_PATH_NOT_FOUND);
    for (; Length < 32766; ++Length)
        Path[Length] = Length % 50 ? L'x' : L'\\';
    Path[Length] = UNICODE_NULL;
    CheckBadPath(L"longest string", Path, ERROR_PATH_NOT_FOUND);
    Path[Length++] = L'x';
    Path[Length] = UNICODE_NULL;
    CheckBadPath(L"one past the longest string", Path, ERROR_FILENAME_EXCED_RANGE);
    for (; Length < 35000; ++Length)
        Path[Length] = Length % 50 ? L'x' : L'\\';
    Path[Length] = UNICODE_NULL;
    CheckBadPath(L"path past the string limit", Path, ERROR_FILENAME_EXCED_RANGE);
}

/* A fixed heap without free space stands in for the process heap, so the copy of the path cannot be allocated */
static VOID
CheckNoMemory(PCWSTR Root)
{
    PVOID *ProcessHeap = &NtCurrentTeb()->ProcessEnvironmentBlock->ProcessHeap;
    HANDLE Full = HeapCreate(0, 0x1000, 0x10000);
    PVOID OldHeap = *ProcessHeap;
    HANDLE File;
    SIZE_T Size;
    DWORD Error;

    ok(Full != NULL, "HeapCreate failed with %lu\n", GetLastError());
    if (!Full)
        return;
    for (Size = 0x8000; Size >= 8; Size /= 2)
        while (HeapAlloc(Full, 0, Size));
    *ProcessHeap = Full;
    SetLastError(0xdeadbeef);
    File = CreateFileW(Root, 0, TEST_SHARES, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    Error = GetLastError();
    *ProcessHeap = OldHeap;
    ok(File == INVALID_HANDLE_VALUE, "the folder was opened without memory\n");
    ok(Error == ERROR_NOT_ENOUGH_MEMORY, "no memory: got %lu\n", Error);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    HeapDestroy(Full);
}

START_TEST(CreateFileDirectory)
{
    WCHAR Temp[MAX_PATH];
    WCHAR Root[MAX_PATH];

    GetTempPathW(ARRAYSIZE(Temp), Temp);
    StringCchPrintfW(Root, ARRAYSIZE(Root), L"%scfdir-%lu", Temp, GetCurrentProcessId());
    RemoveDirectoryW(Root);
    ok(CreateDirectoryW(Root, NULL), "CreateDirectoryW(%S) failed with %lu\n", Root, GetLastError());

    CheckCreate(Root, 0, CREATE_NEW, TEST_FLAGS, TRUE);
    CheckCreate(Root, 1, CREATE_NEW, TEST_FLAGS & ~FILE_FLAG_POSIX_SEMANTICS, FALSE);
    CheckCreate(Root, 2, CREATE_NEW, TEST_FLAGS & ~FILE_FLAG_BACKUP_SEMANTICS, FALSE);
    CheckCreate(Root, 3, CREATE_NEW, TEST_FLAGS & ~FILE_ATTRIBUTE_DIRECTORY, FALSE);
    CheckCreate(Root, 4, CREATE_NEW, FILE_ATTRIBUTE_DIRECTORY, FALSE);
    CheckCreate(Root, 5, CREATE_ALWAYS, TEST_FLAGS, FALSE);
    CheckCreate(Root, 6, OPEN_ALWAYS, TEST_FLAGS, FALSE);

    CheckBadPaths(Root);
    CheckNoMemory(Root);

    RemoveDirectoryW(Root);
}
