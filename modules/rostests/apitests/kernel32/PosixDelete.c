/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test POSIX deletion of a file with a read-only data view
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/iofuncs.h>

static WCHAR TestDirectory[MAX_PATH];

static
VOID
MakePath(
    _Out_writes_(MAX_PATH) PWSTR Path,
    _In_ PCWSTR Name)
{
    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", TestDirectory, Name);
}

static
BOOL
WriteTestFile(
    _In_ PCWSTR Path,
    _In_ PCSTR Text)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%S) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text);
    ok(Result, "WriteFile(%S) failed with %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Result;
}

static
PVOID
MapReadOnly(
    _In_ PCWSTR Path)
{
    HANDLE File;
    HANDLE Mapping;
    PVOID View = NULL;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                       NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %S for reading failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return NULL;

    Mapping = CreateFileMappingW(File, NULL, PAGE_READONLY, 0, 0, NULL);
    ok(Mapping != NULL, "CreateFileMapping(%S) failed with %lu\n", Path, GetLastError());
    if (Mapping != NULL)
    {
        View = MapViewOfFile(Mapping, FILE_MAP_READ, 0, 0, 0);
        ok(View != NULL, "MapViewOfFile(%S) failed with %lu\n", Path, GetLastError());
        CloseHandle(Mapping);
    }
    CloseHandle(File);
    return View;
}

static
VOID
CheckPathAndView(
    _In_ PCWSTR Path,
    _In_ PCSTR Text,
    _In_ PVOID View,
    _In_ BOOL ExpectDeleted)
{
    DWORD Attributes;

    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(Path);
    if (ExpectDeleted)
    {
        ok(Attributes == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND,
           "The deleted pathname still has attributes (error %lu)\n", GetLastError());
    }
    else
    {
        ok(Attributes != INVALID_FILE_ATTRIBUTES, "The pathname is missing after the refused delete\n");
    }
    ok(!memcmp(View, Text, strlen(Text)), "The read-only view no longer holds the original bytes\n");
}

static
NTSTATUS
SetDispositionEx(
    _In_ HANDLE File,
    _In_ ULONG Flags)
{
    FILE_DISPOSITION_INFO_EX Info;
    IO_STATUS_BLOCK IoStatusBlock;

    Info.Flags = Flags;
    return NtSetInformationFile(File, &IoStatusBlock, &Info, sizeof(Info), FileDispositionInformationEx);
}

static
NTSTATUS
SetDisposition(
    _In_ HANDLE File)
{
    FILE_DISPOSITION_INFO Info;
    IO_STATUS_BLOCK IoStatusBlock;

    Info.DeleteFile = TRUE;
    return NtSetInformationFile(File, &IoStatusBlock, &Info, sizeof(Info), FileDispositionInformation);
}

static
VOID
TestNativeDisposition(
    _In_ PCWSTR Name,
    _In_ ULONG Flags,
    _In_ BOOL Extended,
    _In_ NTSTATUS ExpectedStatus,
    _In_ BOOL ExpectDeleted)
{
    static const CHAR Text[] = "posix-view-data";
    WCHAR Path[MAX_PATH];
    NTSTATUS Status;
    HANDLE Deleter = INVALID_HANDLE_VALUE;
    PVOID View;

    MakePath(Path, Name);
    if (!WriteTestFile(Path, Text))
        return;
    View = MapReadOnly(Path);
    if (View == NULL)
    {
        DeleteFileW(Path);
        return;
    }

    Deleter = CreateFileW(Path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                          NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(Deleter != INVALID_HANDLE_VALUE, "Opening %S for delete failed with %lu\n", Path, GetLastError());
    if (Deleter != INVALID_HANDLE_VALUE)
    {
        if (Extended)
            Status = SetDispositionEx(Deleter, Flags);
        else
            Status = SetDisposition(Deleter);
        ok(Status == ExpectedStatus, "Disposition flags 0x%lx returned 0x%lx, expected 0x%lx\n",
           Flags, Status, ExpectedStatus);
        CloseHandle(Deleter);
        CheckPathAndView(Path, Text, View, ExpectDeleted);
    }

    UnmapViewOfFile(View);
    DeleteFileW(Path);
}

static
VOID
TestDeleteFileWithView(
    _In_ PCWSTR Name)
{
    static const CHAR Text[] = "posix-view-data";
    WCHAR Path[MAX_PATH];
    PVOID View;

    MakePath(Path, Name);
    if (!WriteTestFile(Path, Text))
        return;
    View = MapReadOnly(Path);
    if (View == NULL)
    {
        DeleteFileW(Path);
        return;
    }

    SetLastError(0xdeadbeef);
    ok(DeleteFileW(Path), "DeleteFileW failed with %lu\n", GetLastError());
    CheckPathAndView(Path, Text, View, TRUE);

    UnmapViewOfFile(View);
    DeleteFileW(Path);
}

START_TEST(PosixDelete)
{
    WCHAR TempPath[MAX_PATH];
    DWORD Length;

    Length = GetTempPathW(RTL_NUMBER_OF(TempPath), TempPath);
    ok(Length != 0 && Length < RTL_NUMBER_OF(TempPath), "GetTempPath failed with %lu\n", GetLastError());
    StringCchPrintfW(TestDirectory, RTL_NUMBER_OF(TestDirectory), L"%sposixdel%lx", TempPath, GetCurrentProcessId());
    ok(CreateDirectoryW(TestDirectory, NULL), "CreateDirectory(%S) failed with %lu\n", TestDirectory, GetLastError());

    TestNativeDisposition(L"posix-ex.bin",
                          FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS,
                          TRUE, STATUS_SUCCESS, TRUE);
    TestDeleteFileWithView(L"delete-file.bin");
    TestNativeDisposition(L"posix-forced.bin",
                          FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
                          FILE_DISPOSITION_FLAG_FORCE_IMAGE_SECTION_CHECK,
                          TRUE, STATUS_CANNOT_DELETE, FALSE);
    TestNativeDisposition(L"legacy.bin", 0, FALSE, STATUS_CANNOT_DELETE, FALSE);

    ok(RemoveDirectoryW(TestDirectory), "RemoveDirectory(%S) failed with %lu\n", TestDirectory, GetLastError());
}
