/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test files reached through the short and the long spelling of their directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <strsafe.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define TEST_SHORT_DIRECTORY L"SNTEST~1"
#define TEST_FILE L"victim.txt"
#define TEST_RENAMED L"renamed.txt"
#define TEST_LINKED L"linked.txt"

static WCHAR VolumeRoot[] = L"?:\\";

static
BOOL
FindTestVolume(VOID)
{
    WCHAR Label[MAX_PATH + 1];
    WCHAR FileSystem[MAX_PATH + 1];
    WCHAR System[MAX_PATH];
    WCHAR Letter;

    for (Letter = L'C'; Letter <= L'Z'; Letter++)
    {
        VolumeRoot[0] = Letter;
        if (GetVolumeInformationW(VolumeRoot, Label, ARRAYSIZE(Label), NULL, NULL, NULL,
                                  FileSystem, ARRAYSIZE(FileSystem)) &&
            !wcscmp(Label, TEST_VOLUME_LABEL) &&
            !wcscmp(FileSystem, L"NTFS"))
        {
            return TRUE;
        }
    }

    if (GetSystemDirectoryW(System, ARRAYSIZE(System)) == 0)
        return FALSE;
    VolumeRoot[0] = System[0];
    return GetVolumeInformationW(VolumeRoot, NULL, 0, NULL, NULL, NULL, FileSystem, ARRAYSIZE(FileSystem)) &&
           !wcscmp(FileSystem, L"NTFS");
}

static
BOOL
EnableRestorePrivilege(VOID)
{
    TOKEN_PRIVILEGES Privileges = { 1 };
    HANDLE Token;
    BOOL Ok;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &Token))
        return FALSE;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    Ok = LookupPrivilegeValueW(NULL, L"SeRestorePrivilege", &Privileges.Privileges[0].Luid) &&
         AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) &&
         GetLastError() == ERROR_SUCCESS;
    CloseHandle(Token);
    return Ok;
}

static
BOOL
GiveShortName(
    _In_ PCWSTR Directory,
    _Out_writes_(cchShort) PWSTR ShortDirectory,
    _In_ SIZE_T cchShort)
{
    HANDLE Handle;
    BOOL Ok;

    if (GetShortPathNameW(Directory, ShortDirectory, (DWORD)cchShort) &&
        _wcsicmp(ShortDirectory, Directory) != 0)
    {
        return TRUE;
    }
    if (!EnableRestorePrivilege())
        return FALSE;
    Handle = CreateFileW(Directory, GENERIC_WRITE | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = SetFileShortNameW(Handle, TEST_SHORT_DIRECTORY);
    CloseHandle(Handle);
    return Ok &&
           GetShortPathNameW(Directory, ShortDirectory, (DWORD)cchShort) &&
           _wcsicmp(ShortDirectory, Directory) != 0;
}

static
VOID
CheckMissing(
    _In_ PCWSTR Path,
    _In_ PCSTR Spelling)
{
    DWORD Attributes;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(Path);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES && Error == ERROR_FILE_NOT_FOUND,
       "The deleted file is still there under its %s spelling %ls: attributes %#lx, error %lu\n",
       Spelling, Path, Attributes, Error);
}

static
BOOL
MakeSizedFile(
    _In_ PCWSTR Path,
    _In_ DWORD Size)
{
    BYTE Data[16] = { 0 };
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Done;
    BOOL Ok;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = Size <= sizeof(Data) && WriteFile(File, Data, Size, &Done, NULL) && Done == Size;
    CloseHandle(File);
    return Ok;
}

static
DWORD
SizeByName(
    _In_ PCWSTR Path)
{
    WIN32_FILE_ATTRIBUTE_DATA Data;

    if (!GetFileAttributesExW(Path, GetFileExInfoStandard, &Data))
        return MAXDWORD - GetLastError();
    return Data.nFileSizeLow;
}

static
NTSTATUS
LinkOver(
    _In_ PCWSTR Source,
    _In_ PCWSTR Target)
{
    struct
    {
        FILE_LINK_INFORMATION Info;
        WCHAR Buffer[MAX_PATH];
    } Link;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE File;

    File = CreateFileW(Source, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return STATUS_UNSUCCESSFUL;
    ZeroMemory(&Link, sizeof(Link));
    Link.Info.ReplaceIfExists = TRUE;
    StringCchPrintfW(Link.Info.FileName, MAX_PATH, L"\\??\\%s", Target);
    Link.Info.FileNameLength = (ULONG)(wcslen(Link.Info.FileName) * sizeof(WCHAR));
    Status = NtSetInformationFile(File, &IoStatus, &Link.Info,
                                  FIELD_OFFSET(FILE_LINK_INFORMATION, FileName) + Link.Info.FileNameLength,
                                  FileLinkInformation);
    CloseHandle(File);
    return Status;
}

static
BOOL
MakeTestDirectory(
    _In_ PCWSTR Name,
    _Out_writes_(MAX_PATH) PWSTR Directory,
    _Out_writes_(MAX_PATH) PWSTR ShortDirectory)
{
    StringCchPrintfW(Directory, MAX_PATH, L"%s%s", VolumeRoot, Name);
    if (!CreateDirectoryW(Directory, NULL))
    {
        skip("Cannot create %ls: %lu\n", Directory, GetLastError());
        return FALSE;
    }
    if (!GiveShortName(Directory, ShortDirectory, MAX_PATH))
    {
        skip("%ls has no short name: %lu\n", Directory, GetLastError());
        RemoveDirectoryW(Directory);
        return FALSE;
    }
    return TRUE;
}

static
VOID
EmptyDirectory(
    _In_ PCWSTR Directory)
{
    static PCWSTR Files[] = { TEST_FILE, TEST_RENAMED, TEST_LINKED };
    WCHAR Path[MAX_PATH];
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Files); Index++)
    {
        StringCchPrintfW(Path, ARRAYSIZE(Path), L"%s\\%s", Directory, Files[Index]);
        DeleteFileW(Path);
    }
}

START_TEST(ShortNameDelete)
{
    WCHAR Directory[MAX_PATH], ShortDirectory[MAX_PATH];
    WCHAR LongPath[MAX_PATH], ShortPath[MAX_PATH];
    HANDLE File;

    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }
    StringCchPrintfW(Directory, ARRAYSIZE(Directory), L"%sShortNameDeleteDirectory", VolumeRoot);
    EmptyDirectory(Directory);
    RemoveDirectoryW(Directory);
    if (!MakeTestDirectory(L"ShortNameDeleteDirectory", Directory, ShortDirectory))
        return;
    StringCchPrintfW(LongPath, ARRAYSIZE(LongPath), L"%s\\%s", Directory, TEST_FILE);
    StringCchPrintfW(ShortPath, ARRAYSIZE(ShortPath), L"%s\\%s", ShortDirectory, TEST_FILE);

    File = CreateFileW(ShortPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed: %lu\n", ShortPath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(GetFileAttributesW(ShortPath) != INVALID_FILE_ATTRIBUTES, "%ls is missing: %lu\n", ShortPath, GetLastError());
    ok(GetFileAttributesW(LongPath) != INVALID_FILE_ATTRIBUTES, "%ls is missing: %lu\n", LongPath, GetLastError());

    ok(DeleteFileW(LongPath), "Deleting %ls failed: %lu\n", LongPath, GetLastError());
    CheckMissing(LongPath, "long");
    CheckMissing(ShortPath, "short");

    File = CreateFileW(ShortPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls again failed: %lu\n", ShortPath, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    ok(GetFileAttributesW(LongPath) != INVALID_FILE_ATTRIBUTES, "The new file is missing under %ls: %lu\n",
       LongPath, GetLastError());
    ok(MakeSizedFile(ShortPath, 4), "Writing %ls failed: %lu\n", ShortPath, GetLastError());
    ok(SizeByName(LongPath) == 4, "%ls does not hold 4 bytes\n", LongPath);

    EmptyDirectory(Directory);
    RemoveDirectoryW(Directory);
}

START_TEST(ShortNameReplace)
{
    WCHAR Directory[MAX_PATH], ShortDirectory[MAX_PATH];
    WCHAR LongPath[MAX_PATH], ShortPath[MAX_PATH];
    WCHAR Renamed[MAX_PATH], Linked[MAX_PATH];
    NTSTATUS Status;
    DWORD Size;

    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }
    StringCchPrintfW(Directory, ARRAYSIZE(Directory), L"%sShortNameReplaceDirectory", VolumeRoot);
    EmptyDirectory(Directory);
    RemoveDirectoryW(Directory);
    if (!MakeTestDirectory(L"ShortNameReplaceDirectory", Directory, ShortDirectory))
        return;
    StringCchPrintfW(LongPath, ARRAYSIZE(LongPath), L"%s\\%s", Directory, TEST_FILE);
    StringCchPrintfW(ShortPath, ARRAYSIZE(ShortPath), L"%s\\%s", ShortDirectory, TEST_FILE);
    StringCchPrintfW(Renamed, ARRAYSIZE(Renamed), L"%s\\%s", Directory, TEST_RENAMED);
    StringCchPrintfW(Linked, ARRAYSIZE(Linked), L"%s\\%s", Directory, TEST_LINKED);

    ok(MakeSizedFile(ShortPath, 4), "Creating %ls failed: %lu\n", ShortPath, GetLastError());
    ok(MakeSizedFile(Renamed, 8), "Creating %ls failed: %lu\n", Renamed, GetLastError());
    ok(MoveFileExW(Renamed, LongPath, MOVEFILE_REPLACE_EXISTING), "Renaming %ls over %ls failed: %lu\n",
       Renamed, LongPath, GetLastError());
    Size = SizeByName(LongPath);
    ok(Size == 8, "%ls holds %lu bytes after the rename replaced it, expected 8\n", LongPath, Size);
    Size = SizeByName(ShortPath);
    ok(Size == 8, "%ls holds %lu bytes after the rename replaced it, expected 8\n", ShortPath, Size);

    ok(MakeSizedFile(Linked, 12), "Creating %ls failed: %lu\n", Linked, GetLastError());
    Status = LinkOver(Linked, LongPath);
    ok(Status == STATUS_SUCCESS, "Linking %ls over %ls returned %08lx\n", Linked, LongPath, Status);
    Size = SizeByName(LongPath);
    ok(Size == 12, "%ls holds %lu bytes after the link replaced it, expected 12\n", LongPath, Size);
    Size = SizeByName(ShortPath);
    ok(Size == 12, "%ls holds %lu bytes after the link replaced it, expected 12\n", ShortPath, Size);

    EmptyDirectory(Directory);
    RemoveDirectoryW(Directory);
}

START_TEST(ShortNameReuse)
{
    WCHAR First[MAX_PATH], FirstShort[MAX_PATH];
    WCHAR Second[MAX_PATH], SecondShort[MAX_PATH];
    WCHAR ShortPath[MAX_PATH], LongPath[MAX_PATH];
    DWORD Size;

    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }
    StringCchPrintfW(First, ARRAYSIZE(First), L"%sShortNameReuseFirst", VolumeRoot);
    StringCchPrintfW(Second, ARRAYSIZE(Second), L"%sShortNameReuseSecond", VolumeRoot);
    EmptyDirectory(First);
    RemoveDirectoryW(First);
    EmptyDirectory(Second);
    RemoveDirectoryW(Second);

    if (!MakeTestDirectory(L"ShortNameReuseFirst", First, FirstShort))
        return;
    StringCchPrintfW(ShortPath, ARRAYSIZE(ShortPath), L"%s\\%s", FirstShort, TEST_FILE);
    ok(MakeSizedFile(ShortPath, 4), "Creating %ls failed: %lu\n", ShortPath, GetLastError());
    Size = SizeByName(ShortPath);
    ok(Size == 4, "%ls holds %lu bytes, expected 4\n", ShortPath, Size);
    EmptyDirectory(First);
    ok(RemoveDirectoryW(First), "Removing %ls failed: %lu\n", First, GetLastError());

    if (!MakeTestDirectory(L"ShortNameReuseSecond", Second, SecondShort))
        return;
    ok(!_wcsicmp(FirstShort, SecondShort), "%ls got the short name %ls, expected %ls\n", Second, SecondShort,
       FirstShort);
    StringCchPrintfW(ShortPath, ARRAYSIZE(ShortPath), L"%s\\%s", SecondShort, TEST_FILE);
    StringCchPrintfW(LongPath, ARRAYSIZE(LongPath), L"%s\\%s", Second, TEST_FILE);
    CheckMissing(ShortPath, "short");
    ok(MakeSizedFile(ShortPath, 8), "Creating %ls failed: %lu\n", ShortPath, GetLastError());
    Size = SizeByName(LongPath);
    ok(Size == 8, "%ls holds %lu bytes, expected 8\n", LongPath, Size);
    Size = SizeByName(ShortPath);
    ok(Size == 8, "%ls holds %lu bytes, expected 8\n", ShortPath, Size);

    EmptyDirectory(Second);
    RemoveDirectoryW(Second);
}

START_TEST(ShortNameMove)
{
    WCHAR Parent[MAX_PATH], First[MAX_PATH], FirstShort[MAX_PATH], Second[MAX_PATH];
    WCHAR OldShortPath[MAX_PATH], OldLongPath[MAX_PATH], NewPath[MAX_PATH];
    PCWSTR Directory = NULL, FileName = NULL;
    HANDLE File;
    DWORD Attempt, Done, Data = 0;
    BOOL Written, Moved;
    DWORD Attributes;
    DWORD Error;
    DWORD Size;

    if (!FindTestVolume())
    {
        skip("No NTFS volume labelled %ls\n", TEST_VOLUME_LABEL);
        return;
    }

    /* Keep the parent in 8.3 form so GiveShortName tests the child itself. */
    for (Attempt = 0; Attempt < 32; ++Attempt)
    {
        StringCchPrintfW(Parent, ARRAYSIZE(Parent), L"%s%08lx", VolumeRoot, GetCurrentProcessId() + Attempt);
        if (CreateDirectoryW(Parent, NULL))
            break;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
        {
            skip("Cannot create %ls: %lu\n", Parent, GetLastError());
            return;
        }
    }
    if (Attempt == 32)
    {
        skip("No unused parent directory on %ls\n", VolumeRoot);
        return;
    }

    StringCchPrintfW(First, ARRAYSIZE(First), L"%s\\ShortNameMoveFirst", Parent);
    StringCchPrintfW(Second, ARRAYSIZE(Second), L"%s\\QuiteDifferentMoveTarget", Parent);
    if (!CreateDirectoryW(First, NULL))
    {
        skip("Cannot create %ls: %lu\n", First, GetLastError());
        goto Cleanup;
    }
    Directory = First;
    if (!GiveShortName(First, FirstShort, ARRAYSIZE(FirstShort)))
    {
        skip("%ls has no short name: %lu\n", First, GetLastError());
        goto Cleanup;
    }
    StringCchPrintfW(OldShortPath, ARRAYSIZE(OldShortPath), L"%s\\%s", FirstShort, TEST_FILE);
    StringCchPrintfW(OldLongPath, ARRAYSIZE(OldLongPath), L"%s\\%s", First, TEST_FILE);
    StringCchPrintfW(NewPath, ARRAYSIZE(NewPath), L"%s\\%s", Second, TEST_FILE);

    File = CreateFileW(OldShortPath, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (File == INVALID_HANDLE_VALUE)
    {
        ok(0, "Creating %ls failed: %lu\n", OldShortPath, GetLastError());
        goto Cleanup;
    }
    FileName = OldLongPath;
    Written = WriteFile(File, &Data, sizeof(Data), &Done, NULL) && Done == sizeof(Data);
    ok(Written, "Writing %ls failed: %lu\n", OldShortPath, GetLastError());
    CloseHandle(File);
    if (!Written)
        goto Cleanup;
    Size = SizeByName(OldShortPath);
    ok(Size == 4, "%ls holds %lu bytes, expected 4\n", OldShortPath, Size);
    ok(GetFileAttributesW(NewPath) == INVALID_FILE_ATTRIBUTES, "%ls exists before the move\n", NewPath);

    Moved = MoveFileExW(First, Second, 0);
    ok(Moved, "Moving %ls to %ls failed: %lu\n", First, Second, GetLastError());
    if (!Moved)
        goto Cleanup;
    Directory = Second;
    FileName = NewPath;

    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(OldShortPath);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES && Error == ERROR_PATH_NOT_FOUND,
       "%ls still resolves after its directory moved: attributes %#lx, error %lu\n", OldShortPath, Attributes, Error);
    SetLastError(0xdeadbeef);
    Attributes = GetFileAttributesW(OldLongPath);
    Error = GetLastError();
    ok(Attributes == INVALID_FILE_ATTRIBUTES && Error == ERROR_PATH_NOT_FOUND,
       "%ls still resolves after its directory moved: attributes %#lx, error %lu\n", OldLongPath, Attributes, Error);
    Size = SizeByName(NewPath);
    ok(Size == 4, "%ls holds %lu bytes after the move, expected 4\n", NewPath, Size);

Cleanup:
    if (FileName)
        ok(DeleteFileW(FileName), "Deleting %ls failed: %lu\n", FileName, GetLastError());
    if (Directory)
        ok(RemoveDirectoryW(Directory), "Removing %ls failed: %lu\n", Directory, GetLastError());
    ok(RemoveDirectoryW(Parent), "Removing %ls failed: %lu\n", Parent, GetLastError());
}
