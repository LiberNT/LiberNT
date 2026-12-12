/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test FILE_RENAME_POSIX_SEMANTICS onto a target that has open handles
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <ndk/iofuncs.h>

#define RENAME_REPLACE_IF_EXISTS 0x00000001
#define RENAME_POSIX_SEMANTICS 0x00000002
#define RENAME_IGNORE_READONLY_ATTRIBUTE 0x00000040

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
    _In_ PCSTR Data)
{
    HANDLE File;
    DWORD Written = 0;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%S) failed with %lu\n", Path, GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = WriteFile(File, Data, (DWORD)strlen(Data), &Written, NULL) && Written == strlen(Data);
    ok(Result, "WriteFile(%S) failed with %lu\n", Path, GetLastError());
    CloseHandle(File);
    return Result;
}

static
BOOL
ReadHandle(
    _In_ HANDLE File,
    _In_ PCSTR Expected)
{
    CHAR Data[64];
    DWORD Read = 0;

    memset(Data, 0, sizeof(Data));
    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    return ReadFile(File, Data, sizeof(Data) - 1, &Read, NULL) && Read == strlen(Expected) && !strcmp(Data, Expected);
}

static
BOOL
ReadPath(
    _In_ PCWSTR Path,
    _In_ PCSTR Expected)
{
    HANDLE File;
    BOOL Result;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Result = ReadHandle(File, Expected);
    CloseHandle(File);
    return Result;
}

static
HANDLE
OpenShared(
    _In_ PCWSTR Path,
    _In_ DWORD Access)
{
    HANDLE File;

    File = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile(%S) failed with %lu\n", Path, GetLastError());
    return File;
}

static
NTSTATUS
RenameEx(
    _In_ PCWSTR Source,
    _In_ PCWSTR NewName,
    _In_ ULONG Flags,
    _In_ FILE_INFORMATION_CLASS Class)
{
    UCHAR Buffer[sizeof(FILE_RENAME_INFORMATION) + MAX_PATH * sizeof(WCHAR)];
    PFILE_RENAME_INFORMATION Info = (PFILE_RENAME_INFORMATION)Buffer;
    IO_STATUS_BLOCK IoStatusBlock;
    ULONG Length = (ULONG)(wcslen(NewName) * sizeof(WCHAR));
    HANDLE File;
    NTSTATUS Status;

    File = OpenShared(Source, DELETE | SYNCHRONIZE);
    if (File == INVALID_HANDLE_VALUE)
        return STATUS_UNSUCCESSFUL;
    memset(Buffer, 0, sizeof(Buffer));
    if (Class == FileRenameInformationEx)
        *(PULONG)Info = Flags;
    else
        Info->ReplaceIfExists = !!(Flags & RENAME_REPLACE_IF_EXISTS);
    Info->FileNameLength = Length;
    memcpy(Info->FileName, NewName, Length);
    Status = NtSetInformationFile(File, &IoStatusBlock, Info, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Length,
                                  Class);
    CloseHandle(File);
    return Status;
}

static
VOID
TestReplaceOpenTarget(VOID)
{
    WCHAR Source[MAX_PATH];
    WCHAR Target[MAX_PATH];
    DWORD Written;
    HANDLE Open;
    NTSTATUS Status;

    MakePath(Source, L"source.bin");
    MakePath(Target, L"target.bin");
    if (!WriteTestFile(Source, "new") || !WriteTestFile(Target, "old"))
        return;
    Open = OpenShared(Target, GENERIC_READ | GENERIC_WRITE);
    if (Open == INVALID_HANDLE_VALUE)
        return;

    Status = RenameEx(Source, L"target.bin", RENAME_REPLACE_IF_EXISTS, FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing an open target without POSIX semantics returned 0x%lx\n", Status);
    Status = RenameEx(Source, L"target.bin", RENAME_REPLACE_IF_EXISTS, FileRenameInformation);
    ok(Status == STATUS_ACCESS_DENIED, "FileRenameInformation replacing an open target returned 0x%lx\n", Status);
    Status = RenameEx(Source, L"target.bin", RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_OBJECT_NAME_COLLISION, "POSIX semantics without replace returned 0x%lx\n", Status);

    Status = RenameEx(Source, L"target.bin", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_SUCCESS, "Replacing an open target with POSIX semantics returned 0x%lx\n", Status);
    ok(ReadPath(Target, "new"), "The target name does not open the renamed file\n");
    ok(GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES, "The source name is still there\n");
    ok(ReadHandle(Open, "old"), "The handle of the replaced file no longer reads its data\n");
    SetFilePointer(Open, 0, NULL, FILE_END);
    ok(WriteFile(Open, "er", 2, &Written, NULL) && Written == 2, "Writing through the replaced handle failed with %lu\n",
       GetLastError());
    ok(ReadHandle(Open, "older"), "The replaced file does not read back its write\n");
    ok(ReadPath(Target, "new"), "A write through the replaced handle reached the renamed file\n");
    CloseHandle(Open);
    ok(ReadPath(Target, "new"), "Closing the replaced handle changed the renamed file\n");

    ok(WriteTestFile(Source, "again"), "Recreating the source failed\n");
    Status = RenameEx(Source, L"target.bin", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_SUCCESS, "Replacing a closed target with POSIX semantics returned 0x%lx\n", Status);
    ok(ReadPath(Target, "again"), "The second replacement does not read back\n");
    DeleteFileW(Target);
    DeleteFileW(Source);
}

static
VOID
TestReplaceLinkedTarget(VOID)
{
    WCHAR Source[MAX_PATH];
    WCHAR Target[MAX_PATH];
    WCHAR Link[MAX_PATH];
    HANDLE Open;
    NTSTATUS Status;

    MakePath(Source, L"source2.bin");
    MakePath(Target, L"target2.bin");
    MakePath(Link, L"link2.bin");
    if (!WriteTestFile(Source, "new") || !WriteTestFile(Target, "linked"))
        return;
    ok(CreateHardLinkW(Link, Target, NULL), "CreateHardLink failed with %lu\n", GetLastError());
    Open = OpenShared(Target, GENERIC_READ);
    if (Open == INVALID_HANDLE_VALUE)
        return;

    Status = RenameEx(Source, L"target2.bin", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_SUCCESS, "Replacing an open linked target with POSIX semantics returned 0x%lx\n", Status);
    ok(ReadPath(Target, "new"), "The target name does not open the renamed file\n");
    ok(ReadPath(Link, "linked"), "The other link of the replaced file lost its data\n");
    ok(ReadHandle(Open, "linked"), "The handle of the replaced file no longer reads its data\n");
    CloseHandle(Open);
    ok(ReadPath(Link, "linked"), "Closing the replaced handle removed the other link\n");
    DeleteFileW(Link);
    DeleteFileW(Target);
    DeleteFileW(Source);
}

static
VOID
TestReplaceAttributeOpenTarget(VOID)
{
    WCHAR Source[MAX_PATH];
    WCHAR Target[MAX_PATH];
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK IoStatusBlock;
    HANDLE Open;
    NTSTATUS Status;

    MakePath(Source, L"source4.bin");
    MakePath(Target, L"attrtarget.bin");
    if (!WriteTestFile(Source, "new") || !WriteTestFile(Target, "old"))
        return;

    /* A handle opened only for its attributes still keeps the target */
    Open = OpenShared(Target, FILE_READ_ATTRIBUTES);
    Status = RenameEx(Source, L"attrtarget.bin", RENAME_REPLACE_IF_EXISTS, FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing a target open for attributes returned 0x%lx\n", Status);
    Status = RenameEx(Source, L"attrtarget.bin", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_SUCCESS, "Replacing a target open for attributes with POSIX semantics returned 0x%lx\n", Status);
    ok(ReadPath(Target, "new"), "The target name does not open the renamed file\n");
    if (Open != INVALID_HANDLE_VALUE)
    {
        Status = NtQueryInformationFile(Open, &IoStatusBlock, &Standard, sizeof(Standard), FileStandardInformation);
        ok(Status == STATUS_SUCCESS, "FileStandardInformation of the replaced file returned 0x%lx\n", Status);
        ok(Status != STATUS_SUCCESS || Standard.EndOfFile.QuadPart == 3, "The replaced file has size %I64d\n",
           Standard.EndOfFile.QuadPart);
        CloseHandle(Open);
    }
    ok(ReadPath(Target, "new"), "Closing the replaced handle changed the renamed file\n");
    DeleteFileW(Target);
    DeleteFileW(Source);
}

static
VOID
TestRefusedTargets(VOID)
{
    WCHAR Source[MAX_PATH];
    WCHAR Target[MAX_PATH];
    WCHAR Directory[MAX_PATH];
    HANDLE Open;
    NTSTATUS Status;

    MakePath(Source, L"source3.bin");
    MakePath(Target, L"readonly.bin");
    MakePath(Directory, L"dirtarget");
    if (!WriteTestFile(Source, "new") || !WriteTestFile(Target, "ro"))
        return;
    ok(CreateDirectoryW(Directory, NULL), "CreateDirectory failed with %lu\n", GetLastError());

    ok(SetFileAttributesW(Target, FILE_ATTRIBUTE_READONLY), "SetFileAttributes failed with %lu\n", GetLastError());
    Open = OpenShared(Target, GENERIC_READ);
    Status = RenameEx(Source, L"readonly.bin", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing an open read-only target returned 0x%lx\n", Status);
    if (Open != INVALID_HANDLE_VALUE)
        CloseHandle(Open);
    ok(ReadPath(Target, "ro"), "The refused replacement changed the read-only target\n");
    SetFileAttributesW(Target, FILE_ATTRIBUTE_NORMAL);

    Open = OpenShared(Directory, FILE_READ_ATTRIBUTES);
    Status = RenameEx(Source, L"dirtarget", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_FILE_IS_A_DIRECTORY, "Replacing an open directory with a file returned 0x%lx\n", Status);
    if (Open != INVALID_HANDLE_VALUE)
        CloseHandle(Open);

    RemoveDirectoryW(Directory);
    DeleteFileW(Target);
    DeleteFileW(Source);
}

static
VOID
TestReplaceDirectory(VOID)
{
    WCHAR Source[MAX_PATH];
    WCHAR Empty[MAX_PATH];
    WCHAR Full[MAX_PATH];
    WCHAR Path[MAX_PATH];
    HANDLE Open;
    NTSTATUS Status;

    MakePath(Source, L"srcdir");
    MakePath(Empty, L"emptydir");
    MakePath(Full, L"fulldir");
    ok(CreateDirectoryW(Source, NULL), "CreateDirectory(%S) failed with %lu\n", Source, GetLastError());
    ok(CreateDirectoryW(Empty, NULL), "CreateDirectory(%S) failed with %lu\n", Empty, GetLastError());
    ok(CreateDirectoryW(Full, NULL), "CreateDirectory(%S) failed with %lu\n", Full, GetLastError());
    MakePath(Path, L"srcdir\\f.txt");
    WriteTestFile(Path, "moved");
    MakePath(Path, L"fulldir\\g.txt");
    WriteTestFile(Path, "kept");

    /* A directory is replaced only with POSIX semantics, and only when it is empty */
    Status = RenameEx(Source, L"emptydir", RENAME_REPLACE_IF_EXISTS, FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing a directory without POSIX semantics returned 0x%lx\n", Status);
    Status = RenameEx(Source, L"emptydir", RENAME_REPLACE_IF_EXISTS | RENAME_IGNORE_READONLY_ATTRIBUTE,
                      FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing a directory ignoring read-only returned 0x%lx\n", Status);
    Status = RenameEx(Source, L"emptydir", RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_OBJECT_NAME_COLLISION, "POSIX semantics onto a directory without replace returned 0x%lx\n", Status);
    Status = RenameEx(Source, L"fulldir", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_DIRECTORY_NOT_EMPTY, "Replacing a non-empty directory returned 0x%lx\n", Status);
    Status = RenameEx(Source, L"fulldir", RENAME_REPLACE_IF_EXISTS, FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing a non-empty directory without POSIX semantics returned 0x%lx\n", Status);
    ok(ReadPath(Path, "kept"), "A refused replacement changed the non-empty directory\n");

    MakePath(Path, L"srcdir\\f.txt");
    ok(ReadPath(Path, "moved"), "A refused replacement moved the source directory\n");

    ok(SetFileAttributesW(Empty, FILE_ATTRIBUTE_READONLY), "SetFileAttributes failed with %lu\n", GetLastError());
    Status = RenameEx(Source, L"emptydir", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing a read-only empty directory returned 0x%lx\n", Status);
    ok(SetFileAttributesW(Empty, FILE_ATTRIBUTE_NORMAL), "SetFileAttributes failed with %lu\n", GetLastError());

    Open = OpenShared(Empty, FILE_READ_ATTRIBUTES);
    Status = RenameEx(Source, L"emptydir", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_SUCCESS, "Replacing an open empty directory with POSIX semantics returned 0x%lx\n", Status);
    ok(GetFileAttributesW(Source) == INVALID_FILE_ATTRIBUTES, "The source directory name is still there\n");
    MakePath(Path, L"emptydir\\f.txt");
    ok(ReadPath(Path, "moved"), "The target name does not hold the renamed directory\n");
    if (Open != INVALID_HANDLE_VALUE)
    {
        BY_HANDLE_FILE_INFORMATION Information;
        FILE_BASIC_INFORMATION Basic;
        FILE_INTERNAL_INFORMATION Internal;
        FILE_STANDARD_INFORMATION Standard;
        FILE_FS_VOLUME_INFORMATION Volume;
        IO_STATUS_BLOCK IoStatusBlock;

        Status = NtQueryInformationFile(Open, &IoStatusBlock, &Basic, sizeof(Basic), FileBasicInformation);
        ok(Status == STATUS_SUCCESS, "FileBasicInformation of the replaced directory returned 0x%lx\n", Status);
        Status = NtQueryInformationFile(Open, &IoStatusBlock, &Internal, sizeof(Internal), FileInternalInformation);
        ok(Status == STATUS_SUCCESS, "FileInternalInformation of the replaced directory returned 0x%lx\n", Status);
        Status = NtQueryInformationFile(Open, &IoStatusBlock, &Standard, sizeof(Standard), FileStandardInformation);
        ok(Status == STATUS_SUCCESS, "FileStandardInformation of the replaced directory returned 0x%lx\n", Status);
        Status = NtQueryVolumeInformationFile(Open, &IoStatusBlock, &Volume, sizeof(Volume), FileFsVolumeInformation);
        ok(Status == STATUS_SUCCESS || Status == STATUS_BUFFER_OVERFLOW,
           "FileFsVolumeInformation of the replaced directory returned 0x%lx\n", Status);
        ok(GetFileInformationByHandle(Open, &Information), "The handle of the replaced directory failed with %lu\n",
           GetLastError());
        CloseHandle(Open);
    }
    ok(ReadPath(Path, "moved"), "Closing the replaced directory handle changed the renamed directory\n");

    DeleteFileW(Path);
    MakePath(Path, L"fulldir\\g.txt");
    DeleteFileW(Path);
    RemoveDirectoryW(Empty);
    RemoveDirectoryW(Full);
    RemoveDirectoryW(Source);
}

static
VOID
TestReplaceOtherKind(VOID)
{
    WCHAR File[MAX_PATH];
    WCHAR Directory[MAX_PATH];
    WCHAR Path[MAX_PATH];
    NTSTATUS Status;

    MakePath(File, L"kindfile.bin");
    MakePath(Directory, L"kinddir");
    if (!WriteTestFile(File, "file"))
        return;
    ok(CreateDirectoryW(Directory, NULL), "CreateDirectory(%S) failed with %lu\n", Directory, GetLastError());

    Status = RenameEx(File, L"kinddir", RENAME_REPLACE_IF_EXISTS, FileRenameInformationEx);
    ok(Status == STATUS_ACCESS_DENIED, "Replacing a directory with a file returned 0x%lx\n", Status);
    Status = RenameEx(File, L"kinddir", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_FILE_IS_A_DIRECTORY, "Replacing a directory with a file with POSIX semantics returned 0x%lx\n",
       Status);
    ok(ReadPath(File, "file"), "A refused replacement moved the file\n");

    MakePath(Path, L"kinddir\\d.txt");
    WriteTestFile(Path, "dir");
    Status = RenameEx(Directory, L"kindfile.bin", RENAME_REPLACE_IF_EXISTS | RENAME_POSIX_SEMANTICS, FileRenameInformationEx);
    ok(Status == STATUS_NOT_A_DIRECTORY, "Replacing a file with a directory with POSIX semantics returned 0x%lx\n", Status);
    ok(ReadPath(File, "file"), "A refused replacement changed the file\n");
    ok(ReadPath(Path, "dir"), "A refused replacement moved the directory\n");
    Status = RenameEx(Directory, L"kindfile.bin", RENAME_REPLACE_IF_EXISTS, FileRenameInformationEx);
    ok(Status == STATUS_SUCCESS, "Replacing a file with a directory returned 0x%lx\n", Status);
    ok(GetFileAttributesW(Directory) == INVALID_FILE_ATTRIBUTES, "The source directory name is still there\n");
    MakePath(Path, L"kindfile.bin\\d.txt");
    ok(ReadPath(Path, "dir"), "The file name does not hold the renamed directory\n");

    DeleteFileW(Path);
    RemoveDirectoryW(File);
    DeleteFileW(File);
    RemoveDirectoryW(Directory);
}

START_TEST(PosixRename)
{
    WCHAR TempPath[MAX_PATH];
    DWORD Length;

    Length = GetTempPathW(RTL_NUMBER_OF(TempPath), TempPath);
    ok(Length != 0 && Length < RTL_NUMBER_OF(TempPath), "GetTempPath failed with %lu\n", GetLastError());
    StringCchPrintfW(TestDirectory, RTL_NUMBER_OF(TestDirectory), L"%sposixren%lx", TempPath, GetCurrentProcessId());
    ok(CreateDirectoryW(TestDirectory, NULL), "CreateDirectory(%S) failed with %lu\n", TestDirectory, GetLastError());

    TestReplaceOpenTarget();
    TestReplaceLinkedTarget();
    TestReplaceAttributeOpenTarget();
    TestRefusedTargets();
    TestReplaceDirectory();
    TestReplaceOtherKind();

    ok(RemoveDirectoryW(TestDirectory), "RemoveDirectory(%S) failed with %lu\n", TestDirectory, GetLastError());
}
