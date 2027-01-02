/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test what each create disposition answers for files, directories, streams and names behind a junction
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#define WIN32_NO_STATUS
#include <winbase.h>
#include <winioctl.h>
#include <ndk/iofuncs.h>
#include <ndk/obfuncs.h>
#include <ndk/rtlfuncs.h>
#include <strsafe.h>

#define SHARE_ALL (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

/*
 * One letter for each disposition from FILE_SUPERSEDE to FILE_OVERWRITE_IF: Superseded, Opened, Created or oVerwritten;
 * Access denied, not a Directory, name collision (X), Is a directory, Path or Name not found. A dash is a request that
 * never reaches the file system.
 */
typedef struct _DISPOSITION_ROW
{
    PCWSTR Name;
    ULONG Options;
    PCSTR Answers;
} DISPOSITION_ROW;

static const DISPOSITION_ROW RootRows[] =
{
    {L"$LogFile", 0, "AAAAAA"},
    {L"$LogFile", FILE_DIRECTORY_FILE, "-DXD--"},
    {L"$LogFile", FILE_NON_DIRECTORY_FILE, "AAAAAA"},
    {L"$LogFile", FILE_OPEN_REPARSE_POINT, "AAAAAA"},
    {L"$Bitmap", 0, "AAAAAA"},
    {L"$Bitmap", FILE_DIRECTORY_FILE, "-DXD--"},
    {L"$Boot", 0, "AAAAAA"},
    {L"$BadClus", 0, "AAAAAA"},
};

static const DISPOSITION_ROW Rows[] =
{
    {L"missing\\x", 0, "PPPPPP"},
    {L"missing\\x", FILE_DIRECTORY_FILE, "-PPP--"},
    {L"folder", 0, "XOXOXX"},
    {L"folder", FILE_DIRECTORY_FILE, "-OXO--"},
    {L"folder", FILE_NON_DIRECTORY_FILE, "IIIIII"},
    {L"folder\\", 0, "XOXOXX"},
    {L"folder\\", FILE_DIRECTORY_FILE, "-OXO--"},
    {L"folder\\", FILE_NON_DIRECTORY_FILE, "IIIIII"},
    {L"folder::$DATA", 0, "IIIIII"},
    {L"folder::$DATA", FILE_DIRECTORY_FILE, "-DDD--"},
    {L"folder::$DATA", FILE_NON_DIRECTORY_FILE, "IIIIII"},
    {L"folder::$INDEX_ALLOCATION", FILE_DIRECTORY_FILE, "-OXO--"},
    {L"folder::$INDEX_ALLOCATION", FILE_NON_DIRECTORY_FILE, "IIIIII"},
    {L"new1::$DATA", 0, "COXOVV"},
    {L"new1::$DATA", FILE_DIRECTORY_FILE, "-DDD--"},
    {L"new1::$DATA", FILE_NON_DIRECTORY_FILE, "SOXOVV"},
    {L"plain\\", 0, "DDDDDD"},
    {L"plain\\", FILE_DIRECTORY_FILE, "-DXD--"},
    {L"new2\\", 0, "DNDDND"},
    {L"new2\\", FILE_DIRECTORY_FILE, "-NCO--"},
};

static WCHAR Base[MAX_PATH];

static PCWSTR
BasePath(PCWSTR Name)
{
    static WCHAR Paths[4][MAX_PATH];
    static ULONG Next;
    PWSTR Path = Paths[Next++ % _countof(Paths)];

    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", Base, Name);
    return Path;
}

static NTSTATUS
OpenOnce(PCWSTR Path, ULONG Disposition, ULONG Options, PULONG_PTR Information)
{
    WCHAR NativePath[MAX_PATH + 4];
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    HANDLE Handle;
    NTSTATUS Status;

    StringCchPrintfW(NativePath, _countof(NativePath), L"\\??\\%s", Path);
    RtlInitUnicodeString(&Name, NativePath);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Io.Information = 0;
    Status = NtCreateFile(&Handle, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &Attributes, &Io, NULL, 0, SHARE_ALL,
                          Disposition, Options | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (NT_SUCCESS(Status))
        NtClose(Handle);
    *Information = Io.Information;
    return Status;
}

static VOID
TestRow(PCWSTR Path, const DISPOSITION_ROW *Row)
{
    static const struct
    {
        CHAR Letter;
        NTSTATUS Status;
        ULONG_PTR Information;
    } Letters[] =
    {
        {'S', STATUS_SUCCESS, FILE_SUPERSEDED},
        {'O', STATUS_SUCCESS, FILE_OPENED},
        {'C', STATUS_SUCCESS, FILE_CREATED},
        {'V', STATUS_SUCCESS, FILE_OVERWRITTEN},
        {'A', STATUS_ACCESS_DENIED, 0},
        {'D', STATUS_NOT_A_DIRECTORY, 0},
        {'X', STATUS_OBJECT_NAME_COLLISION, 0},
        {'I', STATUS_FILE_IS_A_DIRECTORY, 0},
        {'P', STATUS_OBJECT_PATH_NOT_FOUND, 0},
        {'N', STATUS_OBJECT_NAME_NOT_FOUND, 0},
        {'-', STATUS_INVALID_PARAMETER, 0},
    };
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Disposition;
    ULONG Letter;

    for (Disposition = FILE_SUPERSEDE; Disposition <= FILE_MAXIMUM_DISPOSITION; Disposition++)
    {
        for (Letter = 0; Letters[Letter].Letter != Row->Answers[Disposition]; Letter++)
            ;
        Status = OpenOnce(Path, Disposition, Row->Options, &Information);
        ok(Status == Letters[Letter].Status, "%ls options 0x%lx disposition %lu: status 0x%lx, expected 0x%lx\n",
           Row->Name, Row->Options, Disposition, Status, Letters[Letter].Status);
        if (NT_SUCCESS(Status) && NT_SUCCESS(Letters[Letter].Status))
        {
            ok(Information == Letters[Letter].Information,
               "%ls options 0x%lx disposition %lu: information %lu, expected %lu\n", Row->Name, Row->Options,
               Disposition, (ULONG)Information, (ULONG)Letters[Letter].Information);
        }
    }
}

/* A name that was missing is found as soon as its file exists, whatever spelling asked for it */
static VOID
TestSpellings(VOID)
{
    static const struct
    {
        PCWSTR Name;
        ULONG Disposition;
        NTSTATUS Status;
    } Steps[] =
    {
        {L"late::$DATA", FILE_OPEN, STATUS_OBJECT_NAME_NOT_FOUND},
        {L"late:s", FILE_OPEN, STATUS_OBJECT_NAME_NOT_FOUND},
        {L"late", FILE_CREATE, STATUS_SUCCESS},
        {L"late::$DATA", FILE_OPEN, STATUS_SUCCESS},
        {L"late:s", FILE_OPEN, STATUS_OBJECT_NAME_NOT_FOUND},
        {L"late:S:$DATA", FILE_CREATE, STATUS_SUCCESS},
        {L"late:s", FILE_OPEN, STATUS_SUCCESS},
    };
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Step;

    for (Step = 0; Step < _countof(Steps); Step++)
    {
        Status = OpenOnce(BasePath(Steps[Step].Name), Steps[Step].Disposition, 0, &Information);
        ok(Status == Steps[Step].Status, "Step %lu, %ls: status 0x%lx, expected 0x%lx\n", Step, Steps[Step].Name, Status,
           Steps[Step].Status);
    }
}

static BOOL
MakeJunction(PCWSTR Path, PCWSTR Target)
{
    struct
    {
        ULONG ReparseTag;
        USHORT DataLength, Reserved, SubstituteOffset, SubstituteLength, PrintOffset, PrintLength;
        WCHAR Text[MAX_PATH + 8];
    } Data;
    HANDLE Handle;
    DWORD Done;
    BOOL Made;

    ZeroMemory(&Data, sizeof(Data));
    StringCchPrintfW(Data.Text, _countof(Data.Text), L"\\??\\%s", Target);
    Data.ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
    Data.SubstituteLength = (USHORT)(wcslen(Data.Text) * sizeof(WCHAR));
    Data.PrintOffset = Data.SubstituteLength + sizeof(WCHAR);
    Data.DataLength = Data.PrintOffset + 5 * sizeof(WCHAR);
    if (!CreateDirectoryW(Path, NULL))
        return FALSE;
    Handle = CreateFileW(Path, GENERIC_WRITE, SHARE_ALL, NULL, OPEN_EXISTING,
                         FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return FALSE;
    Made = DeviceIoControl(Handle, FSCTL_SET_REPARSE_POINT, &Data, FIELD_OFFSET(REPARSE_DATA_BUFFER, GenericReparseBuffer) +
                           Data.DataLength, NULL, 0, &Done, NULL);
    CloseHandle(Handle);
    return Made;
}

static NTSTATUS
GiveName(PCWSTR File, PCWSTR NewPath, FILE_INFORMATION_CLASS Class)
{
    union
    {
        FILE_RENAME_INFORMATION Rename;
        UCHAR Bytes[sizeof(FILE_RENAME_INFORMATION) + (MAX_PATH + 4) * sizeof(WCHAR)];
    } Data;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Handle;

    ZeroMemory(&Data, sizeof(Data));
    StringCchPrintfW(Data.Rename.FileName, MAX_PATH + 4, L"\\??\\%s", NewPath);
    Data.Rename.FileNameLength = (ULONG)(wcslen(Data.Rename.FileName) * sizeof(WCHAR));
    Handle = CreateFileW(File, GENERIC_WRITE | DELETE, SHARE_ALL, NULL, OPEN_ALWAYS, 0, NULL);
    if (Handle == INVALID_HANDLE_VALUE)
        return STATUS_UNSUCCESSFUL;
    Status = NtSetInformationFile(Handle, &Io, &Data, sizeof(Data), Class);
    CloseHandle(Handle);
    return Status;
}

static VOID
TestJunctionTargets(VOID)
{
    NTSTATUS Status;

    CreateDirectoryW(BasePath(L"target"), NULL);
    CreateDirectoryW(BasePath(L"target\\deep"), NULL);
    if (!MakeJunction(BasePath(L"link"), BasePath(L"target")))
    {
        skip("No junction was made: %lu\n", GetLastError());
        return;
    }
    Status = GiveName(BasePath(L"a"), BasePath(L"link\\moved"), FileRenameInformation);
    ok(Status == STATUS_SUCCESS, "Rename behind the junction: 0x%lx\n", Status);
    ok(GetFileAttributesW(BasePath(L"target\\moved")) != INVALID_FILE_ATTRIBUTES, "The file did not arrive\n");
    Status = GiveName(BasePath(L"b"), BasePath(L"link\\deep\\moved"), FileRenameInformation);
    ok(Status == STATUS_SUCCESS, "Rename deeper behind the junction: 0x%lx\n", Status);
    ok(GetFileAttributesW(BasePath(L"target\\deep\\moved")) != INVALID_FILE_ATTRIBUTES, "The file did not arrive\n");
    Status = GiveName(BasePath(L"c"), BasePath(L"link\\none\\moved"), FileRenameInformation);
    ok(Status == STATUS_OBJECT_PATH_NOT_FOUND, "Rename to a missing directory: 0x%lx\n", Status);
    Status = GiveName(BasePath(L"c"), BasePath(L"link\\linked"), FileLinkInformation);
    ok(Status == STATUS_SUCCESS, "Link behind the junction: 0x%lx\n", Status);
    ok(GetFileAttributesW(BasePath(L"target\\linked")) != INVALID_FILE_ATTRIBUTES, "The link did not arrive\n");
}

static VOID
RemoveAll(VOID)
{
    static const PCWSTR Files[] = {L"new1", L"plain", L"late", L"a", L"b", L"c", L"target\\moved", L"target\\deep\\moved",
                                   L"target\\linked"};
    static const PCWSTR Directories[] = {L"new2", L"folder", L"link", L"target\\deep", L"target"};
    ULONG Index;

    for (Index = 0; Index < _countof(Files); Index++)
        DeleteFileW(BasePath(Files[Index]));
    for (Index = 0; Index < _countof(Directories); Index++)
        RemoveDirectoryW(BasePath(Directories[Index]));
    ok(RemoveDirectoryW(Base), "%ls was not removed: %lu\n", Base, GetLastError());
}

START_TEST(OpenDispositions)
{
    WCHAR Temp[MAX_PATH];
    WCHAR Root[MAX_PATH];
    WCHAR Path[MAX_PATH];
    WCHAR FileSystem[16];
    HANDLE Handle;
    ULONG Index;

    GetTempPathW(_countof(Temp), Temp);
    if (!GetVolumePathNameW(Temp, Root, _countof(Root)) ||
        !GetVolumeInformationW(Root, NULL, 0, NULL, NULL, NULL, FileSystem, _countof(FileSystem)) ||
        _wcsicmp(FileSystem, L"NTFS"))
    {
        skip("%ls is not on NTFS\n", Temp);
        return;
    }
    StringCchPrintfW(Base, _countof(Base), L"%sopen%lx", Temp, GetCurrentProcessId());
    ok(CreateDirectoryW(Base, NULL), "%ls was not made: %lu\n", Base, GetLastError());
    CreateDirectoryW(BasePath(L"folder"), NULL);
    Handle = CreateFileW(BasePath(L"plain"), GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(Handle != INVALID_HANDLE_VALUE, "The file was not made: %lu\n", GetLastError());
    CloseHandle(Handle);

    for (Index = 0; Index < _countof(RootRows); Index++)
    {
        StringCchPrintfW(Path, _countof(Path), L"%s%s", Root, RootRows[Index].Name);
        TestRow(Path, &RootRows[Index]);
    }
    for (Index = 0; Index < _countof(Rows); Index++)
        TestRow(BasePath(Rows[Index].Name), &Rows[Index]);
    TestSpellings();
    TestJunctionTargets();
    RemoveAll();
}
