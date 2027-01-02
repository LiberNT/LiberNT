/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test deleting an open file after its name or links changed
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <strsafe.h>
#define WIN32_NO_STATUS
#include <ndk/iofuncs.h>

#define TEST_VOLUME_LABEL L"NTFSTEST"
#define RENAME_REPLACE_IF_EXISTS 0x00000001
#define RENAME_POSIX_SEMANTICS 0x00000002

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
MakeFile(
    _In_ PCWSTR Path,
    _In_ DWORD Value)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD Done;
    BOOL Ok;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Ok = WriteFile(File, &Value, sizeof(Value), &Done, NULL) && Done == sizeof(Value);
    CloseHandle(File);
    return Ok;
}

static
VOID
TestDeleteRenamed(VOID)
{
    WCHAR Old[MAX_PATH], New[MAX_PATH];
    BYTE Buffer[sizeof(FILE_RENAME_INFO) + MAX_PATH * sizeof(WCHAR)];
    FILE_RENAME_INFO *Rename = (FILE_RENAME_INFO *)Buffer;
    FILE_DISPOSITION_INFO Disposition = { TRUE };
    HANDLE File;

    StringCchPrintfW(Old, ARRAYSIZE(Old), L"%sdelchg_old.txt", VolumeRoot);
    StringCchPrintfW(New, ARRAYSIZE(New), L"%sdelchg_new.txt", VolumeRoot);
    DeleteFileW(New);
    ok(MakeFile(Old, 1), "Creating %ls failed: %lu\n", Old, GetLastError());

    File = CreateFileW(Old, DELETE | SYNCHRONIZE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", Old, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ZeroMemory(Buffer, sizeof(Buffer));
    Rename->ReplaceIfExists = FALSE;
    Rename->FileNameLength = (DWORD)(wcslen(New) * sizeof(WCHAR));
    StringCchCopyW(Rename->FileName, MAX_PATH, New);
    ok(SetFileInformationByHandle(File, FileRenameInfo, Rename, sizeof(Buffer)), "Renaming failed: %lu\n", GetLastError());
    ok(SetFileInformationByHandle(File, FileDispositionInfo, &Disposition, sizeof(Disposition)),
       "Setting the disposition failed: %lu\n", GetLastError());
    CloseHandle(File);

    ok(GetFileAttributesW(New) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND,
       "The renamed file %ls survived its delete: %lu\n", New, GetLastError());
    ok(GetFileAttributesW(Old) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND,
       "The old name %ls came back: %lu\n", Old, GetLastError());
}

static
VOID
TestDeleteLinked(VOID)
{
    WCHAR Original[MAX_PATH], Link[MAX_PATH];
    HANDLE File;
    DWORD Value = 0, Done = 0;

    StringCchPrintfW(Original, ARRAYSIZE(Original), L"%sdelchg_orig.txt", VolumeRoot);
    StringCchPrintfW(Link, ARRAYSIZE(Link), L"%sdelchg_link.txt", VolumeRoot);
    DeleteFileW(Link);
    ok(MakeFile(Original, 0x51ED), "Creating %ls failed: %lu\n", Original, GetLastError());

    File = CreateFileW(Original, DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Opening %ls failed: %lu\n", Original, GetLastError());
    ok(CreateHardLinkW(Link, Original, NULL), "Linking %ls failed: %lu\n", Link, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);

    ok(GetFileAttributesW(Original) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND,
       "%ls survived its delete-on-close handle: %lu\n", Original, GetLastError());
    File = CreateFileW(Link, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "The link %ls is gone: %lu\n", Link, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(ReadFile(File, &Value, sizeof(Value), &Done, NULL) && Done == sizeof(Value) && Value == 0x51ED,
           "The link %ls lost its data: %lu bytes, 0x%lx\n", Link, Done, Value);
        CloseHandle(File);
    }
    ok(DeleteFileW(Link), "Deleting %ls failed: %lu\n", Link, GetLastError());
}

static
VOID
CheckLinkState(HANDLE File, ULONG Count, BOOLEAN Pending)
{
    IO_STATUS_BLOCK Io;
    FILE_STANDARD_INFORMATION Info;
    NTSTATUS Status;

    Status = NtQueryInformationFile(File, &Io, &Info, sizeof(Info), FileStandardInformation);
    ok(Status == STATUS_SUCCESS, "Querying link state failed with %08lx\n", Status);
    if (NT_SUCCESS(Status))
    {
        ok(Info.NumberOfLinks == Count && Info.DeletePending == Pending,
           "Got %lu links, pending %u, expected %lu and %u\n",
           Info.NumberOfLinks, Info.DeletePending, Count, Pending);
    }
}

static
VOID
TestOpenLinks(VOID)
{
    WCHAR First[MAX_PATH], Second[MAX_PATH], Third[MAX_PATH];
    HANDLE A, B, D;
    DWORD Share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    BY_HANDLE_FILE_INFORMATION Before, After;
    DWORD Value = 0, Done;

    StringCchPrintfW(First, ARRAYSIZE(First), L"%sdelchg_a", VolumeRoot);
    StringCchPrintfW(Second, ARRAYSIZE(Second), L"%sdelchg_b", VolumeRoot);
    StringCchPrintfW(Third, ARRAYSIZE(Third), L"%sdelchg_d", VolumeRoot);
    if (!MakeFile(First, 0x51ED))
    {
        ok(0, "Creating %ls failed with %lu\n", First, GetLastError());
        return;
    }
    A = CreateFileW(First, GENERIC_READ, Share, NULL, OPEN_EXISTING, 0, NULL);
    ok(A != INVALID_HANDLE_VALUE, "Opening first name failed with %lu\n", GetLastError());
    if (A == INVALID_HANDLE_VALUE)
        goto Cleanup;
    CheckLinkState(A, 1, FALSE);
    if (!CreateHardLinkW(Second, First, NULL))
    {
        ok(0, "Creating second name failed with %lu\n", GetLastError());
        goto Close;
    }
    B = CreateFileW(Second, GENERIC_READ, Share, NULL, OPEN_EXISTING, 0, NULL);
    ok(B != INVALID_HANDLE_VALUE, "Opening second name failed with %lu\n", GetLastError());
    if (B == INVALID_HANDLE_VALUE)
    {
        DeleteFileW(Second);
        goto Close;
    }
    CheckLinkState(A, 2, FALSE);
    CheckLinkState(B, 2, FALSE);
    if (!DeleteFileW(Second))
    {
        ok(0, "Removing second name failed with %lu\n", GetLastError());
        CloseHandle(B);
        DeleteFileW(Second);
        goto Close;
    }
    CheckLinkState(A, 1, FALSE);
    CheckLinkState(B, 1, TRUE);
    CloseHandle(B);
    CheckLinkState(A, 1, FALSE);
    if (!CreateHardLinkW(Third, First, NULL))
    {
        ok(0, "Creating third name failed with %lu\n", GetLastError());
        goto Close;
    }
    CheckLinkState(A, 2, FALSE);
    D = CreateFileW(Third, GENERIC_READ, Share, NULL, OPEN_EXISTING, 0, NULL);
    ok(D != INVALID_HANDLE_VALUE, "Opening third name failed with %lu\n", GetLastError());
    if (D != INVALID_HANDLE_VALUE)
    {
        CheckLinkState(D, 2, FALSE);
        ok(GetFileInformationByHandle(A, &Before) && GetFileInformationByHandle(D, &After) &&
           Before.nFileIndexHigh == After.nFileIndexHigh && Before.nFileIndexLow == After.nFileIndexLow,
           "The remaining names did not identify one file\n");
        ok(ReadFile(D, &Value, sizeof(Value), &Done, NULL) && Done == sizeof(Value) && Value == 0x51ED,
           "Unexpected data through the new name\n");
        CloseHandle(D);
    }
    ok(DeleteFileW(Third), "Deleting third name failed with %lu\n", GetLastError());
    CheckLinkState(A, 1, FALSE);
    Value = 0;
    ok(ReadFile(A, &Value, sizeof(Value), &Done, NULL) && Done == sizeof(Value) && Value == 0x51ED,
       "Unexpected data through the surviving name\n");
Close:
    CloseHandle(A);
Cleanup:
    ok(DeleteFileW(First), "Deleting first name failed with %lu\n", GetLastError());
}

START_TEST(DeleteAfterChange)
{
    if (!FindTestVolume())
    {
        skip("No NTFS volume to test on\n");
        return;
    }
    TestDeleteRenamed();
    TestDeleteLinked();
    TestOpenLinks();
}

static void
TestTargetName(PCWSTR Directory, HANDLE Root, FILE_INFORMATION_CLASS Class, PCWSTR Name, NTSTATUS Expected)
{
    union
    {
        FILE_RENAME_INFORMATION Info;
        BYTE Buffer[sizeof(FILE_RENAME_INFORMATION) + 32 * sizeof(WCHAR)];
    } Target;
    WCHAR Old[MAX_PATH], New[MAX_PATH];
    BY_HANDLE_FILE_INFORMATION Before = {0}, After = {0};
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;
    HANDLE File;
    BOOL Moved;

    StringCchPrintfW(Old, ARRAYSIZE(Old), L"%s\\old", Directory);
    StringCchPrintfW(New, ARRAYSIZE(New), L"%s\\new", Directory);
    File = CreateFileW(Old, DELETE | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_NEW, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Creating %ls failed, error %lu\n", Old, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    ok(GetFileInformationByHandle(File, &Before), "Querying %ls failed\n", Old);
    ZeroMemory(&Target, sizeof(Target));
    Target.Info.RootDirectory = Root;
    Target.Info.FileNameLength = (ULONG)(wcslen(Name) * sizeof(WCHAR));
    CopyMemory(Target.Info.FileName, Name, Target.Info.FileNameLength);
    Status = NtSetInformationFile(File, &IoStatus, &Target, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Target.Info.FileNameLength, Class);
    ok(Status == Expected, "Class %u root %p name %ls returned %08lx, expected %08lx\n", Class, Root, Name, Status, Expected);
    CloseHandle(File);

    Moved = NT_SUCCESS(Expected) && Class == FileRenameInformation;
    ok((GetFileAttributesW(Old) == INVALID_FILE_ATTRIBUTES) == Moved, "Unexpected source state for class %u and %ls\n", Class, Name);
    File = CreateFileW(New, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok((File != INVALID_HANDLE_VALUE) == NT_SUCCESS(Expected), "Unexpected destination for class %u and %ls\n", Class, Name);
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(GetFileInformationByHandle(File, &After), "Querying %ls failed\n", New);
        ok(Before.nFileIndexHigh == After.nFileIndexHigh && Before.nFileIndexLow == After.nFileIndexLow, "File identity changed for %ls\n", New);
        ok(After.nNumberOfLinks == (Class == FileLinkInformation ? 2 : 1), "Got %lu links\n", After.nNumberOfLinks);
        CloseHandle(File);
        ok(DeleteFileW(New), "Deleting %ls failed\n", New);
    }
    if (!NT_SUCCESS(Status) || Class == FileLinkInformation)
        ok(DeleteFileW(Old), "Deleting %ls failed\n", Old);
}

static
VOID
TestReplaceOpenDirectory(PCWSTR Directory, HANDLE Root)
{
    static const WCHAR Leaf[] = L"destination";
    union
    {
        FILE_RENAME_INFORMATION Info;
        BYTE Buffer[sizeof(FILE_RENAME_INFORMATION) + sizeof(Leaf)];
    } Rename = {0};
    WCHAR Source[MAX_PATH], Target[MAX_PATH];
    HANDLE Open[12], File, Current;
    BY_HANDLE_FILE_INFORMATION Original = {0}, Replaced = {0}, Info = {0};
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK IoStatus;
    const DWORD Share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    NTSTATUS Status;
    DWORD Count = 0, Index;
    BOOL Moved = FALSE;

    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%s\\source", Directory);
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%s\\%s", Directory, Leaf);
    if (!CreateDirectoryW(Source, NULL))
    {
        ok(0, "Create source failed with %lu\n", GetLastError());
        return;
    }
    if (!CreateDirectoryW(Target, NULL))
    {
        ok(0, "Create target failed with %lu\n", GetLastError());
        RemoveDirectoryW(Source);
        return;
    }
    File = CreateFileW(Source, DELETE | FILE_READ_ATTRIBUTES, Share, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Open source failed with %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        goto Cleanup;
    ok(GetFileInformationByHandle(File, &Original), "Could not query the source\n");

    for (; Count < ARRAYSIZE(Open); Count++)
    {
        Open[Count] = CreateFileW(Target, FILE_READ_ATTRIBUTES, Share, NULL, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS, NULL);
        ok(Open[Count] != INVALID_HANDLE_VALUE, "Open %lu failed with %lu\n", Count, GetLastError());
        if (Open[Count] == INVALID_HANDLE_VALUE)
            goto Cleanup;
    }
    ok(GetFileInformationByHandle(Open[0], &Replaced), "Could not query the old target\n");
    *(PULONG)&Rename.Info = RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS;
    Rename.Info.RootDirectory = Root;
    Rename.Info.FileNameLength = sizeof(Leaf) - sizeof(WCHAR);
    CopyMemory(Rename.Buffer + FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName), Leaf, Rename.Info.FileNameLength);
    Status = NtSetInformationFile(File, &IoStatus, &Rename,
                                  FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Rename.Info.FileNameLength,
                                  FileRenameInformationEx);
    ok(Status == STATUS_SUCCESS, "Replacing an open directory returned %08lx\n", Status);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Moved = TRUE;
    ok(GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES, "The source name survived the move\n");
    for (Index = 0; Index < Count; Index++)
    {
        ok(GetFileInformationByHandle(Open[Index], &Info), "Query handle %lu failed with %lu\n", Index, GetLastError());
        ok(Info.nFileIndexHigh == Replaced.nFileIndexHigh && Info.nFileIndexLow == Replaced.nFileIndexLow,
           "Handle %lu changed identity\n", Index);
        Status = NtQueryInformationFile(Open[Index], &IoStatus, &Standard, sizeof(Standard), FileStandardInformation);
        ok(Status == STATUS_SUCCESS, "Query handle %lu returned %08lx\n", Index, Status);
        if (!NT_SUCCESS(Status))
            continue;
        ok(Standard.Directory && !Standard.NumberOfLinks && Standard.DeletePending,
           "Handle %lu has %lu links, delete pending %d\n",
           Index, Standard.NumberOfLinks, Standard.DeletePending);
    }

Cleanup:
    while (Count)
        CloseHandle(Open[--Count]);
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    if (Moved)
    {
        Current = CreateFileW(Target, FILE_READ_ATTRIBUTES, Share, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        ok(Current != INVALID_HANDLE_VALUE, "Reopen failed with %lu\n", GetLastError());
        if (Current != INVALID_HANDLE_VALUE)
        {
            ok(GetFileInformationByHandle(Current, &Info), "Could not query the replacement\n");
            ok(Info.nFileIndexHigh == Original.nFileIndexHigh && Info.nFileIndexLow == Original.nFileIndexLow,
               "The new name no longer refers to the source\n");
            CloseHandle(Current);
        }
    }
    else
        ok(RemoveDirectoryW(Source), "Remove source failed with %lu\n", GetLastError());
    ok(RemoveDirectoryW(Target), "Remove target failed with %lu\n", GetLastError());
}

START_TEST(RenameTarget)
{
    WCHAR Directory[MAX_PATH], Old[MAX_PATH], New[MAX_PATH], Source[MAX_PATH], Target[MAX_PATH];
    HANDLE Root;
    BOOL Result;

    if (!FindTestVolume())
    {
        skip("No NTFS volume to test on\n");
        return;
    }
    StringCchPrintfW(Directory, ARRAYSIZE(Directory), L"%sRenameTarget_%lu", VolumeRoot, GetCurrentProcessId());
    Result = CreateDirectoryW(Directory, NULL);
    ok(Result, "Creating %ls failed, error %lu\n", Directory, GetLastError());
    if (!Result)
        return;
    StringCchPrintfW(Old, ARRAYSIZE(Old), L"%s\\staging\\", Directory);
    StringCchPrintfW(New, ARRAYSIZE(New), L"%s\\current\\", Directory);
    StringCchPrintfW(Source, ARRAYSIZE(Source), L"%sitem", Old);
    StringCchPrintfW(Target, ARRAYSIZE(Target), L"%sitem", New);
    ok(CreateDirectoryW(Old, NULL), "Creating %ls failed\n", Old);
    ok(MakeFile(Source, 42), "Creating %ls failed\n", Source);
    Result = MoveFileExW(Old, New, MOVEFILE_COPY_ALLOWED);
    ok(Result, "Moving %ls to %ls failed, error %lu\n", Old, New, GetLastError());
    ok(GetFileAttributesW(Old) == INVALID_FILE_ATTRIBUTES, "Old directory still exists\n");
    ok(GetFileAttributesW(Target) != INVALID_FILE_ATTRIBUTES, "Child missing at %ls\n", Target);
    ok(DeleteFileW(Result ? Target : Source), "Could not delete child\n");
    ok(RemoveDirectoryW(Result ? New : Old), "Could not remove directory\n");

    Root = CreateFileW(Directory, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Root != INVALID_HANDLE_VALUE, "Opening %ls failed, error %lu\n", Directory, GetLastError());
    if (Root != INVALID_HANDLE_VALUE)
    {
        TestReplaceOpenDirectory(Directory, Root);
        TestTargetName(Directory, Root, FileRenameInformation, L"new\\", STATUS_SUCCESS);
        TestTargetName(Directory, Root, FileLinkInformation, L"new\\", STATUS_SUCCESS);
        TestTargetName(Directory, Root, FileRenameInformation, L"new\\\\", STATUS_OBJECT_NAME_INVALID);
        TestTargetName(Directory, Root, FileLinkInformation, L"new\\\\", STATUS_OBJECT_NAME_INVALID);
        TestTargetName(Directory, NULL, FileRenameInformation, L"new\\", STATUS_OBJECT_NAME_INVALID);
        TestTargetName(Directory, NULL, FileLinkInformation, L"new\\", STATUS_OBJECT_NAME_INVALID);
        CloseHandle(Root);
    }
    ok(RemoveDirectoryW(Directory), "Removing %ls failed, error %lu\n", Directory, GetLastError());
}
