/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files of a network share named from an open folder or from the current directory
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <uncshare.h>

#define ok_status(Status, Expected, What) \
    ok((Status) == (Expected), "%S: 0x%08lx, not 0x%08lx\n", What, (ULONG)(Status), (ULONG)(Expected))

static WCHAR Dir[MAX_PATH], Final[MAX_PATH];

static PCWSTR At(PCWSTR Name)
{
    static WCHAR Path[4][MAX_PATH];
    static int Next;
    PWSTR Result = Path[Next++ % 4];

    StringCchPrintfW(Result, MAX_PATH, L"%s\\%s", Dir, Name);
    return Result;
}

static BOOL Make(PCWSTR Path, PCSTR Text)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD Written;
    BOOL Ret = File != INVALID_HANDLE_VALUE && WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL);

    CloseHandle(File);
    return Ret;
}

static HANDLE Folder(PCWSTR Path, ACCESS_MASK Access)
{
    HANDLE Handle = CreateFileW(Path, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);

    ok(Handle != INVALID_HANDLE_VALUE, "%S: error %lu\n", Path, GetLastError());
    return Handle;
}

static NTSTATUS Open(HANDLE Root, PCWSTR Name, ACCESS_MASK Access, ULONG Disposition, ULONG Options, PHANDLE Handle)
{
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING String;

    RtlInitUnicodeString(&String, Name);
    InitializeObjectAttributes(&Attributes, &String, OBJ_CASE_INSENSITIVE, Root, NULL);
    *Handle = NULL;
    return NtCreateFile(Handle, Access | SYNCHRONIZE | FILE_READ_ATTRIBUTES, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, Disposition,
                        Options | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
}

static void CheckText(HANDLE File, PCSTR Text, PCWSTR What)
{
    char Buffer[32] = "";
    DWORD Read = 0;
    BOOL Ret = ReadFile(File, Buffer, sizeof(Buffer) - 1, &Read, NULL);

    ok(Ret && !strcmp(Buffer, Text), "%S: ret %d, \"%s\"\n", What, Ret, Buffer);
}

/* The name the server knows the file by ends in Dir\Name. A server that cannot tell it leaves the name of the open, which
 * is only given while there is such a file */
static void CheckName(HANDLE File, PCWSTR Name)
{
    BYTE Buffer[FIELD_OFFSET(FILE_NAME_INFO, FileName) + sizeof(Final)];
    PCWSTR Want = At(Name) + 2;
    BOOL Told = GetFileInformationByHandleEx(File, FileNormalizedNameInfo, Buffer, sizeof(Buffer)) ||
                GetLastError() != ERROR_NOT_SUPPORTED;
    DWORD Length = GetFinalPathNameByHandleW(File, Final, _countof(Final), 0), Error = GetLastError();
    size_t Chars = wcslen(Want);

    if (!Told && Length == 0)
    {
        ok(Error == ERROR_FILE_NOT_FOUND, "%S: error %lu\n", Name, Error);
        Length = GetFinalPathNameByHandleW(File, Final, _countof(Final), FILE_NAME_OPENED);
        ok(Length != 0 && GetFileAttributesW(Final) == INVALID_FILE_ATTRIBUTES, "%S: no name, but it is still \"%S\"\n", Name,
           Length ? Final : L"");
        return;
    }
    ok(Length > Chars && !_wcsicmp(Final + Length - Chars, Want), "%S is \"%S\"\n", Name, Length ? Final : L"");
}

/* The name this system knows the file by stays the one it was opened by; it ends in Dir\Name */
static void CheckOpenName(HANDLE File, PCWSTR Name)
{
    BYTE Buffer[FIELD_OFFSET(FILE_NAME_INFO, FileName) + sizeof(Final)];
    PFILE_NAME_INFO Info = (PFILE_NAME_INFO)Buffer;
    PCWSTR Want = At(Name) + 2;
    size_t Chars = wcslen(Want), Length = 0;
    BOOL Ret = GetFileInformationByHandleEx(File, FileNameInfo, Info, sizeof(Buffer));

    if (Ret)
        Length = Info->FileNameLength / sizeof(WCHAR);
    StringCchCopyNW(Final, _countof(Final), Info->FileName, Length);
    ok(Length > Chars && !_wcsicmp(Final + Length - Chars, Want), "%S is \"%S\"\n", Name, Final);
}

static void Test_Open(HANDLE Root)
{
    static const struct { PCWSTR Name; NTSTATUS Status; PCSTR Text; } Opens[] =
    {
        { L"a.txt", STATUS_SUCCESS, "first" },
        { L"A.TXT", STATUS_SUCCESS, "first" },
        { L"sub\\b.txt", STATUS_SUCCESS, "second" },
        { L"none.txt", STATUS_OBJECT_NAME_NOT_FOUND },
        { L"none\\b.txt", STATUS_OBJECT_PATH_NOT_FOUND },
        { L"\\a.txt", STATUS_INVALID_PARAMETER },
        { L"\\", STATUS_INVALID_PARAMETER },
        { L"a.txt\\", STATUS_SUCCESS },
        { L"sub\\\\b.txt", STATUS_OBJECT_PATH_SYNTAX_BAD },
        { L"a*.txt", STATUS_OBJECT_NAME_INVALID },
        { L".", STATUS_OBJECT_PATH_SYNTAX_BAD },
        { L"..", STATUS_OBJECT_PATH_SYNTAX_BAD },
        { L"sub\\.\\b.txt", STATUS_OBJECT_PATH_SYNTAX_BAD },
        { L"sub\\.", STATUS_OBJECT_PATH_SYNTAX_BAD },
        { L"...", STATUS_OBJECT_NAME_NOT_FOUND },
        { L".none", STATUS_OBJECT_NAME_NOT_FOUND },
        { L"sub\\..\\a.txt", STATUS_OBJECT_PATH_SYNTAX_BAD },
    };
    static const ULONG Lengths[] = { 256, 300, 32000, 32700, 32766 };
    static WCHAR Long[32768];
    WCHAR Path[MAX_PATH];
    NTSTATUS Status;
    HANDLE File, Again;
    ULONG i;

    for (i = 0; i < _countof(Opens); i++)
    {
        Status = Open(Root, Opens[i].Name, FILE_READ_DATA, FILE_OPEN, 0, &File);
        ok_status(Status, Opens[i].Status, Opens[i].Name);
        if (NT_SUCCESS(Status))
        {
            if (Opens[i].Text)
            {
                CheckText(File, Opens[i].Text, Opens[i].Name);
                CheckName(File, Opens[i].Name);
            }
            NtClose(File);
        }
    }

    /* the same names without a folder that is open */
    for (i = 0; i < _countof(Opens); i++)
    {
        if (Opens[i].Name[0] == L'\\')
            continue;
        StringCchPrintfW(Path, _countof(Path), L"\\??\\UNC%s", At(Opens[i].Name) + 1);
        Status = Open(NULL, Path, FILE_READ_DATA, FILE_OPEN, 0, &File);
        ok_status(Status, Opens[i].Status, Path);
        if (NT_SUCCESS(Status))
            NtClose(File);
    }

    /* names that no server has, and that do not fit together with the folder's */
    for (i = 0; i < _countof(Long); i++)
        Long[i] = L'n';
    for (i = 0; i < _countof(Lengths); i++)
    {
        Long[Lengths[i]] = 0;
        Status = Open(Root, Long, FILE_READ_DATA, FILE_OPEN, 0, &File);
        /* Windows 11 has no such file on a server before SMB 3.1.1 */
        if (Status != STATUS_OBJECT_NAME_NOT_FOUND || Lengths[i] == 32766)
            ok_status(Status, Lengths[i] == 32766 ? STATUS_INVALID_PARAMETER : STATUS_OBJECT_NAME_INVALID, L"a long name");
        if (NT_SUCCESS(Status))
            NtClose(File);
        Long[Lengths[i]] = L'n';
    }

    Status = Open(Root, L"sub", FILE_LIST_DIRECTORY, FILE_OPEN, FILE_DIRECTORY_FILE, &File);
    ok_status(Status, STATUS_SUCCESS, L"sub");
    if (NT_SUCCESS(Status))
    {
        CheckName(File, L"sub");
        Status = Open(File, L"b.txt", FILE_READ_DATA, FILE_OPEN, 0, &Again);
        ok_status(Status, STATUS_SUCCESS, L"b.txt in sub");
        if (NT_SUCCESS(Status))
        {
            CheckText(Again, "second", L"b.txt in sub");
            NtClose(Again);
        }
        Status = Open(File, L"", FILE_LIST_DIRECTORY, FILE_OPEN, FILE_DIRECTORY_FILE, &Again);
        ok_status(Status, STATUS_SUCCESS, L"sub again");
        if (NT_SUCCESS(Status))
        {
            CheckName(Again, L"sub");
            NtClose(Again);
        }
        NtClose(File);
    }

    /* a file has nothing in it, but opens again without a name */
    Status = Open(Root, L"a.txt", FILE_READ_DATA, FILE_OPEN, 0, &File);
    ok_status(Status, STATUS_SUCCESS, L"a.txt");
    if (NT_SUCCESS(Status))
    {
        Status = Open(File, L"", FILE_READ_DATA, FILE_OPEN, 0, &Again);
        ok_status(Status, STATUS_SUCCESS, L"a.txt again");
        if (NT_SUCCESS(Status))
        {
            CheckText(Again, "first", L"a.txt again");
            NtClose(Again);
        }
        Status = Open(File, L"b.txt", FILE_READ_DATA, FILE_OPEN, 0, &Again);
        ok_status(Status, STATUS_OBJECT_PATH_NOT_FOUND, L"a.txt\\b.txt");
        if (NT_SUCCESS(Status))
            NtClose(Again);
        NtClose(File);
    }

    Status = Open(Root, L"new.txt", FILE_WRITE_DATA, FILE_CREATE, 0, &File);
    ok_status(Status, STATUS_SUCCESS, L"new.txt");
    if (NT_SUCCESS(Status))
    {
        CheckName(File, L"new.txt");
        NtClose(File);
    }
    Status = Open(Root, L"new.txt", FILE_WRITE_DATA, FILE_CREATE, 0, &File);
    ok_status(Status, STATUS_OBJECT_NAME_COLLISION, L"new.txt once more");
    Status = Open(Root, L"new.txt", DELETE, FILE_OPEN, FILE_DELETE_ON_CLOSE, &File);
    ok_status(Status, STATUS_SUCCESS, L"new.txt to delete");
    if (NT_SUCCESS(Status))
        NtClose(File);
    ok(GetFileAttributesW(At(L"new.txt")) == INVALID_FILE_ATTRIBUTES, "new.txt stays\n");
}

static NTSTATUS SetName(HANDLE File, HANDLE Root, PCWSTR Name, BOOLEAN Replace, FILE_INFORMATION_CLASS Class)
{
    union { FILE_RENAME_INFORMATION Info; BYTE Bytes[sizeof(FILE_RENAME_INFORMATION) + MAX_PATH * sizeof(WCHAR)]; } Buffer;
    IO_STATUS_BLOCK IoStatus;

    ZeroMemory(&Buffer, sizeof(Buffer));
    Buffer.Info.ReplaceIfExists = Replace;
    Buffer.Info.RootDirectory = Root;
    Buffer.Info.FileNameLength = (ULONG)(wcslen(Name) * sizeof(WCHAR));
    CopyMemory(Buffer.Info.FileName, Name, Buffer.Info.FileNameLength);
    return NtSetInformationFile(File, &IoStatus, &Buffer, FIELD_OFFSET(FILE_RENAME_INFORMATION, FileName) + Buffer.Info.FileNameLength,
                                Class);
}

static void Test_Rename(HANDLE Root)
{
    HANDLE File, Sub;

    ok(Make(At(L"c.txt"), "third"), "c.txt: error %lu\n", GetLastError());
    Sub = Folder(At(L"sub"), FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_ADD_FILE);
    File = CreateFileW(At(L"c.txt"), DELETE | GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());

    ok_status(SetName(File, Root, L"d.txt", FALSE, FileRenameInformation), STATUS_SUCCESS, L"c.txt to d.txt");
    ok(GetFileAttributesW(At(L"d.txt")) != INVALID_FILE_ATTRIBUTES, "d.txt: error %lu\n", GetLastError());
    ok(GetFileAttributesW(At(L"c.txt")) == INVALID_FILE_ATTRIBUTES, "c.txt stays\n");
    CheckOpenName(File, L"c.txt");
    ok_status(SetName(File, Sub, L"e.txt", FALSE, FileRenameInformation), STATUS_SUCCESS, L"d.txt to sub\\e.txt");
    CheckOpenName(File, L"c.txt");
    ok(GetFileAttributesW(At(L"sub\\e.txt")) != INVALID_FILE_ATTRIBUTES, "sub\\e.txt: error %lu\n", GetLastError());
    ok_status(SetName(File, Sub, L"b.txt", FALSE, FileRenameInformation), STATUS_OBJECT_NAME_COLLISION, L"onto sub\\b.txt");
    ok_status(SetName(File, NULL, L"f.txt", FALSE, FileRenameInformation), STATUS_SUCCESS, L"sub\\e.txt to its folder's f.txt");
    ok(GetFileAttributesW(At(L"sub\\f.txt")) != INVALID_FILE_ATTRIBUTES, "sub\\f.txt: error %lu\n", GetLastError());
    ok_status(SetName(File, Root, L"g.txt", FALSE, FileLinkInformation), STATUS_SUCCESS, L"g.txt as a link");
    ok(GetFileAttributesW(At(L"g.txt")) != INVALID_FILE_ATTRIBUTES, "g.txt: error %lu\n", GetLastError());
    CheckText(File, "third", L"renamed file");
    CheckName(File, L"sub\\f.txt");
    CheckOpenName(File, L"c.txt");

    CloseHandle(File);
    CloseHandle(Sub);
    ok(DeleteFileW(At(L"g.txt")), "g.txt: error %lu\n", GetLastError());
    ok(DeleteFileW(At(L"sub\\f.txt")), "sub\\f.txt: error %lu\n", GetLastError());
}

/* what is below a folder is still found by its handle after the folder got another name */
static void Test_RenamedFolder(HANDLE Root)
{
    static const PCWSTR Names[] = { L"no", L"a longer name than before", L"new" };
    NTSTATUS Status;
    HANDLE Sub, File;
    ULONG i;

    ok(CreateDirectoryW(At(L"old"), NULL), "old: error %lu\n", GetLastError());
    ok(Make(At(L"old\\x.txt"), "x"), "x.txt: error %lu\n", GetLastError());
    Sub = Folder(At(L"old"), DELETE | FILE_LIST_DIRECTORY | FILE_TRAVERSE);
    for (i = 0; i < _countof(Names); i++)
    {
        ok_status(SetName(Sub, i & 1 ? NULL : Root, Names[i], FALSE, FileRenameInformation), STATUS_SUCCESS, Names[i]);
        Status = Open(Sub, L"x.txt", FILE_READ_DATA, FILE_OPEN, 0, &File);
        ok_status(Status, STATUS_SUCCESS, L"x.txt below the renamed folder");
        if (NT_SUCCESS(Status))
        {
            CheckText(File, "x", L"x.txt");
            NtClose(File);
        }
        CheckName(Sub, Names[i]);
        CheckOpenName(Sub, L"old");
    }
    /* a buffer that is smaller than the structure with its padding */
    ok_status(SetName(Sub, Root, L"n", FALSE, FileRenameInformation), STATUS_INFO_LENGTH_MISMATCH, L"n");
    CloseHandle(Sub);
    ok(DeleteFileW(At(L"new\\x.txt")), "new\\x.txt: error %lu\n", GetLastError());
    ok(RemoveDirectoryW(At(L"new")), "new: error %lu\n", GetLastError());
}

static void Test_CurrentDirectory(void)
{
    WCHAR Before[MAX_PATH], Now[MAX_PATH];
    WIN32_FIND_DATAW Data;
    HANDLE Handle;
    ULONG Count = 0;

    GetCurrentDirectoryW(_countof(Before), Before);
    ok(SetCurrentDirectoryW(Dir), "error %lu\n", GetLastError());
    GetCurrentDirectoryW(_countof(Now), Now);
    ok(!_wcsicmp(Now, Dir), "\"%S\"\n", Now);

    Handle = CreateFileW(L"a.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "a.txt: error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        CheckText(Handle, "first", L"a.txt");
        CloseHandle(Handle);
    }
    ok(GetFileAttributesW(L"sub\\b.txt") != INVALID_FILE_ATTRIBUTES, "sub\\b.txt: error %lu\n", GetLastError());
    ok(GetFileAttributesW(L"..") != INVALID_FILE_ATTRIBUTES, "..: error %lu\n", GetLastError());
    Handle = FindFirstFileW(L"*.txt", &Data);
    ok(Handle != INVALID_HANDLE_VALUE, "*.txt: error %lu\n", GetLastError());
    if (Handle != INVALID_HANDLE_VALUE)
    {
        do
            Count++;
        while (FindNextFileW(Handle, &Data));
        FindClose(Handle);
    }
    ok(Count == 1, "%lu files\n", Count);

    ok(CreateDirectoryW(L"made", NULL), "error %lu\n", GetLastError());
    ok(Make(L"h.txt", "fourth"), "h.txt: error %lu\n", GetLastError());
    ok(CopyFileW(L"h.txt", L"i.txt", TRUE), "h.txt to i.txt: error %lu\n", GetLastError());
    ok(MoveFileW(L"h.txt", L"made\\h.txt"), "error %lu\n", GetLastError());
    ok(MoveFileExW(L"i.txt", L"made\\h.txt", MOVEFILE_REPLACE_EXISTING), "error %lu\n", GetLastError());
    ok(SetFileAttributesW(L"made\\h.txt", FILE_ATTRIBUTE_ARCHIVE), "error %lu\n", GetLastError());
    ok(DeleteFileW(L"made\\h.txt"), "error %lu\n", GetLastError());
    ok(RemoveDirectoryW(L"made"), "error %lu\n", GetLastError());
    ok(SetCurrentDirectoryW(Before), "error %lu\n", GetLastError());
}

START_TEST(UncRelative)
{
    WCHAR Root[MAX_PATH];
    HANDLE Handle, File;
    NTSTATUS Status;
    BOOL Ret;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only\n");
        return;
    }
    UncScratchPath(Dir, _countof(Dir), L"relative");
    Ret = CreateDirectoryW(Dir, NULL) && CreateDirectoryW(At(L"sub"), NULL) &&
          Make(At(L"a.txt"), "first") && Make(At(L"sub\\b.txt"), "second");
    ok(Ret, "cannot prepare %S: error %lu\n", Dir, GetLastError());

    Handle = Folder(Dir, FILE_LIST_DIRECTORY | FILE_TRAVERSE | FILE_ADD_FILE);
    Test_Open(Handle);
    Test_Rename(Handle);
    Test_RenamedFolder(Handle);
    CloseHandle(Handle);

    /* the share itself: its handle has no name of its own */
    StringCchCatW(Root, _countof(Root), L"\\");
    Handle = Folder(Root, FILE_LIST_DIRECTORY);
    Status = Open(Handle, wcsrchr(Dir, L'\\') + 1, FILE_LIST_DIRECTORY, FILE_OPEN, FILE_DIRECTORY_FILE, &File);
    ok_status(Status, STATUS_SUCCESS, L"folder in the share");
    if (NT_SUCCESS(Status))
        NtClose(File);
    Status = Open(Handle, L"", FILE_LIST_DIRECTORY, FILE_OPEN, FILE_DIRECTORY_FILE, &File);
    ok_status(Status, STATUS_SUCCESS, L"the share again");
    if (NT_SUCCESS(Status))
        NtClose(File);
    CloseHandle(Handle);

    Test_CurrentDirectory();

    DeleteFileW(At(L"sub\\b.txt"));
    DeleteFileW(At(L"a.txt"));
    RemoveDirectoryW(At(L"sub"));
    ok(RemoveDirectoryW(Dir), "%S stays behind: error %lu\n", Dir, GetLastError());
}
