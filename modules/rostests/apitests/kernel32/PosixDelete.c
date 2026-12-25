/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test POSIX deletion of a file with a data view or an image section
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

static
VOID
TestMappedImage(
    _In_ PCWSTR Name,
    _In_ PCWSTR Source,
    _In_ BOOL IsProgram)
{
    static const ULONG Flags[] =
    {
        FILE_DISPOSITION_FLAG_DELETE,
        FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS,
        FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
        FILE_DISPOSITION_FLAG_FORCE_IMAGE_SECTION_CHECK,
        FILE_DISPOSITION_FLAG_DELETE | FILE_DISPOSITION_FLAG_POSIX_SEMANTICS |
        FILE_DISPOSITION_FLAG_IGNORE_READONLY_ATTRIBUTE,
    };
    WCHAR Path[MAX_PATH];
    STARTUPINFOW StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo = { NULL };
    HMODULE Module = NULL;
    HANDLE Deleter;
    NTSTATUS Status;
    BOOL Result;
    ULONG i;

    MakePath(Path, Name);
    Result = CopyFileW(Source, Path, FALSE);
    ok(Result, "CopyFile(%S) failed with %lu\n", Path, GetLastError());
    if (!Result)
        return;

    if (IsProgram)
    {
        Result = CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &StartupInfo, &ProcessInfo);
        ok(Result, "CreateProcess(%S) failed with %lu\n", Path, GetLastError());
    }
    else
    {
        Module = LoadLibraryW(Path);
        Result = Module != NULL;
        ok(Result, "LoadLibrary(%S) failed with %lu\n", Path, GetLastError());
    }

    if (Result)
    {
        for (i = 0; i <= RTL_NUMBER_OF(Flags); i++)
        {
            Deleter = CreateFileW(Path, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
            ok(Deleter != INVALID_HANDLE_VALUE, "Opening %S for delete failed with %lu\n", Path, GetLastError());
            if (Deleter == INVALID_HANDLE_VALUE)
                break;
            if (i < RTL_NUMBER_OF(Flags))
                Status = SetDispositionEx(Deleter, Flags[i]);
            else
                Status = SetDisposition(Deleter);
            ok(Status == STATUS_CANNOT_DELETE, "%S: disposition %lu returned 0x%lx\n", Name, i, Status);
            CloseHandle(Deleter);
            ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "%S: disposition %lu removed the name\n", Name, i);
        }

        SetLastError(0xdeadbeef);
        ok(!DeleteFileW(Path), "DeleteFileW deleted %S\n", Name);
        ok(GetLastError() == ERROR_ACCESS_DENIED, "DeleteFileW(%S) set error %lu\n", Name, GetLastError());
        ok(GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES, "DeleteFileW removed the name of %S\n", Name);
    }

    if (Module != NULL)
        FreeLibrary(Module);
    if (ProcessInfo.hProcess != NULL)
    {
        TerminateProcess(ProcessInfo.hProcess, 0);
        WaitForSingleObject(ProcessInfo.hProcess, 10000);
        CloseHandle(ProcessInfo.hThread);
        CloseHandle(ProcessInfo.hProcess);
    }

    for (i = 0; i < 50; i++)
    {
        Result = DeleteFileW(Path);
        if (Result || GetLastError() != ERROR_ACCESS_DENIED)
            break;
        Sleep(100);
    }
    ok(Result, "DeleteFileW(%S) failed with %lu after the image was closed\n", Name, GetLastError());
}

START_TEST(PosixDelete)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR Source[MAX_PATH];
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

    Length = GetModuleFileNameW(NULL, Source, RTL_NUMBER_OF(Source));
    ok(Length != 0 && Length < RTL_NUMBER_OF(Source), "GetModuleFileName failed with %lu\n", GetLastError());
    TestMappedImage(L"running.exe", Source, TRUE);
    Length = GetSystemDirectoryW(Source, RTL_NUMBER_OF(Source));
    ok(Length != 0 && Length < RTL_NUMBER_OF(Source), "GetSystemDirectory failed with %lu\n", GetLastError());
    StringCchCatW(Source, RTL_NUMBER_OF(Source), L"\\version.dll");
    TestMappedImage(L"loaded.dll", Source, FALSE);

    ok(RemoveDirectoryW(TestDirectory), "RemoveDirectory(%S) failed with %lu\n", TestDirectory, GetLastError());
}
