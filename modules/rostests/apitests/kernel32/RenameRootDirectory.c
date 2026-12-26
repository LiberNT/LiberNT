/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the rename of a file by handle with a root directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/iofuncs.h>

typedef enum _NAME_TYPE
{
    SimpleName,
    FullPath,
    StreamName
} NAME_TYPE;

typedef struct _TEST_RENAME_INFO
{
    ULONG Flags;
    HANDLE RootDirectory;
    ULONG FileNameLength;
    WCHAR FileName[MAX_PATH];
} TEST_RENAME_INFO;

typedef struct _TEST_CASE
{
    PCSTR Name;
    NAME_TYPE Type;
    BOOL Root;
    BOOL Native;
    BOOL Success;
} TEST_CASE;

static const TEST_CASE Cases[] =
{
    { "a simple name with a root", SimpleName, TRUE, FALSE, FALSE },
    { "a full path with a root", FullPath, TRUE, FALSE, FALSE },
    { "a stream with a root", StreamName, TRUE, FALSE, FALSE },
    { "a full path", FullPath, FALSE, FALSE, TRUE },
    { "a stream", StreamName, FALSE, FALSE, TRUE },
    { "a native rename with a root", SimpleName, TRUE, TRUE, TRUE },
};

static const FILE_INFO_BY_HANDLE_CLASS Classes[] = { FileRenameInfo, FileRenameInfoEx };

static WCHAR TestDirectory[MAX_PATH - 20];

static BOOL
FileExists(
    _In_ PCWSTR Path)
{
    return GetFileAttributesW(Path) != INVALID_FILE_ATTRIBUTES;
}

static VOID
TestRename(
    _In_ HANDLE Directory,
    _In_ const TEST_CASE *Case,
    _In_ ULONG Index)
{
    FILE_INFO_BY_HANDLE_CLASS Class = Classes[Index % RTL_NUMBER_OF(Classes)];
    WCHAR File[MAX_PATH], From[MAX_PATH], To[MAX_PATH], Simple[20];
    BOOL Stream = Case->Type == StreamName, Result;
    TEST_RENAME_INFO Info = { 0 };
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;
    HANDLE Handle;
    DWORD Error, Size;

    StringCchPrintfW(Simple, RTL_NUMBER_OF(Simple), L"to%lu.txt", Index);
    StringCchPrintfW(File, RTL_NUMBER_OF(File), L"%s\\from%lu.txt", TestDirectory, Index);
    StringCchPrintfW(From, RTL_NUMBER_OF(From), L"%s%s", File, Stream ? L":one" : L"");
    if (Stream)
        StringCchPrintfW(To, RTL_NUMBER_OF(To), L"%s:two", File);
    else
        StringCchPrintfW(To, RTL_NUMBER_OF(To), L"%s\\%s", TestDirectory, Simple);
    Handle = CreateFileW(From, GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                         CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "%s, class %d: CreateFileW failed, error %lu\n", Case->Name, Class,
       GetLastError());
    if (Handle == INVALID_HANDLE_VALUE)
        return;

    Info.RootDirectory = Case->Root ? Directory : NULL;
    StringCchCopyW(Info.FileName, RTL_NUMBER_OF(Info.FileName),
                   Stream ? L":two" : Case->Type == FullPath ? To : Simple);
    Info.FileNameLength = (ULONG)(wcslen(Info.FileName) * sizeof(WCHAR));
    Size = FIELD_OFFSET(TEST_RENAME_INFO, FileName) + Info.FileNameLength;
    if (Case->Native)
    {
        Status = NtSetInformationFile(Handle, &Iosb, &Info, Size,
                                      Class == FileRenameInfo ? FileRenameInformation : FileRenameInformationEx);
        ok(Status == STATUS_SUCCESS, "%s, class %d: status 0x%lx\n", Case->Name, Class, Status);
    }
    else
    {
        SetLastError(0xdeadbeef);
        Result = SetFileInformationByHandle(Handle, Class, &Info, Size);
        Error = GetLastError();
        ok(Result == Case->Success, "%s, class %d: returned %d, error %lu\n", Case->Name, Class, Result, Error);
        if (!Case->Success)
            ok(Error == ERROR_INVALID_PARAMETER, "%s, class %d: error %lu\n", Case->Name, Class, Error);
    }
    CloseHandle(Handle);

    ok(FileExists(From) == !Case->Success, "%s, class %d: the old name is wrong\n", Case->Name, Class);
    ok(FileExists(To) == Case->Success, "%s, class %d: the new name is wrong\n", Case->Name, Class);
    if (!Stream)
        DeleteFileW(To);
    DeleteFileW(File);
}

START_TEST(RenameRootDirectory)
{
    const TEST_CASE *Case;
    WCHAR Temp[MAX_PATH];
    BOOL Wow64 = FALSE;
    HANDLE Directory;
    DWORD Length;
    ULONG i;
    BOOL Ret;

    ok(IsWow64Process(GetCurrentProcess(), &Wow64), "IsWow64Process failed, error %lu\n", GetLastError());
    Length = GetTempPathW(RTL_NUMBER_OF(Temp), Temp);
    ok(Length && Length < RTL_NUMBER_OF(Temp), "GetTempPathW returned %lu, error %lu\n", Length, GetLastError());
    if (!Length || Length >= RTL_NUMBER_OF(Temp))
        return;
    Ret = SUCCEEDED(StringCchPrintfW(TestDirectory, RTL_NUMBER_OF(TestDirectory), L"%sRenameRootDirectory%lu", Temp,
                                     GetCurrentProcessId()));
    ok(Ret, "The path of the temporary directory is too long\n");
    if (!Ret)
        return;
    Ret = CreateDirectoryW(TestDirectory, NULL);
    ok(Ret, "CreateDirectoryW failed, error %lu\n", GetLastError());
    if (!Ret)
        return;
    Directory = CreateFileW(TestDirectory, FILE_TRAVERSE | FILE_READ_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                            FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Directory != INVALID_HANDLE_VALUE, "Opening the directory failed, error %lu\n", GetLastError());
    if (Directory != INVALID_HANDLE_VALUE)
    {
        for (i = 0; i < RTL_NUMBER_OF(Cases) * RTL_NUMBER_OF(Classes); i++)
        {
            /* WoW64 of Windows 11 refuses each rename of a stream */
            Case = &Cases[i / RTL_NUMBER_OF(Classes)];
            if (!Wow64 || Case->Type != StreamName || !Case->Success)
                TestRename(Directory, Case, i);
        }
        CloseHandle(Directory);
    }
    ok(RemoveDirectoryW(TestDirectory), "RemoveDirectoryW failed, error %lu\n", GetLastError());
}
