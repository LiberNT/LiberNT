/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Previous versions of the files of a server
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <uncshare.h>
#include <winioctl.h>
#include <ndk/iofuncs.h>

/*
 * The share needs a folder "versions" that the server has two previous versions of, with other files each time:
 *
 *              file.txt       gone.txt    new.txt
 *   oldest     "version 1"    "gone"      -
 *   newest     "version 2 2"  "gone"      -
 *   now        "version 3 3 3"  -         "new"
 */

/* MS-SMB2 2.2.31 and 2.2.32.2; no SDK header has them */
#define SRV_ENUMERATE_SNAPSHOTS 0x00144064
#define TOKEN_LENGTH            24

typedef struct
{
    ULONG Count, Returned, Bytes;
    WCHAR Names[500];
} SNAPSHOTS;

static WCHAR ShareRoot[MAX_PATH], Newest[TOKEN_LENGTH + 1], Oldest[TOKEN_LENGTH + 1];
static BOOL Samba;

static PCWSTR
Path(_In_ PCWSTR Before, _In_opt_ PCWSTR Token, _In_ PCWSTR After)
{
    static WCHAR Buffers[4][MAX_PATH];
    static ULONG Next;
    PWSTR Buffer = Buffers[Next++ % _countof(Buffers)];

    StringCchPrintfW(Buffer, MAX_PATH, L"%s%s%s%s", ShareRoot, Before, Token ? Token : L"", After);
    return Buffer;
}

static HANDLE
Open(_In_ PCWSTR Name, _In_ DWORD Access)
{
    SetLastError(0xdeadbeef);
    return CreateFileW(Name, Access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                       FILE_FLAG_BACKUP_SEMANTICS, NULL);
}

static NTSTATUS
Enumerate(_In_ PCWSTR Name, _In_ DWORD Access, _Out_ SNAPSHOTS *Snapshots, _In_ ULONG Length, _Out_ PULONG Returned)
{
    IO_STATUS_BLOCK Iosb = { { 0 } };
    HANDLE File = Open(Name, Access);
    NTSTATUS Status;

    memset(Snapshots, 0, sizeof(*Snapshots));
    ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", wine_dbgstr_w(Name), GetLastError());
    Status = NtFsControlFile(File, NULL, NULL, NULL, &Iosb, SRV_ENUMERATE_SNAPSHOTS, NULL, 0, Snapshots, Length);
    *Returned = (ULONG)Iosb.Information;
    CloseHandle(File);
    return Status;
}

static BOOL
Test_Enumerate(void)
{
    static const PCWSTR Names[] = { L"\\", L"\\versions", L"\\versions\\file.txt", L"\\versions\\new.txt" };
    SNAPSHOTS Snapshots;
    ULONG Returned, i;
    NTSTATUS Status;

    /* the first call asks for the size, which is also when the server looks for new versions */
    for (i = 16; i <= 80; i += 32)
    {
        Status = Enumerate(Path(L"\\versions", NULL, L""), GENERIC_READ, &Snapshots, i, &Returned);
        /* Samba tells the size only when it is asked with the smallest buffer */
        if (i == 48)
            Samba = Status == STATUS_BUFFER_TOO_SMALL;
        if (Samba)
        {
            ok(Status == STATUS_BUFFER_TOO_SMALL && Returned == 0, "%lu: status 0x%lx, %lu returned\n", i, Status, Returned);
            continue;
        }
        ok(Status == STATUS_SUCCESS && Returned == 16, "%lu: status 0x%lx, %lu returned\n", i, Status, Returned);
        ok(Snapshots.Count == 2 && Snapshots.Returned == 0 && Snapshots.Bytes == 102, "%lu: %lu of %lu, %lu bytes\n", i,
           Snapshots.Returned, Snapshots.Count, Snapshots.Bytes);
    }
    for (i = 0; i < _countof(Names); i++)
    {
        winetest_push_context("%s", wine_dbgstr_w(Names[i]));
        Status = Enumerate(Path(Names[i], NULL, L""), GENERIC_READ, &Snapshots, sizeof(Snapshots), &Returned);
        ok(Status == STATUS_SUCCESS, "status 0x%lx\n", Status);
        ok(Snapshots.Count == 2 && Snapshots.Returned == 2, "%lu of %lu\n", Snapshots.Returned, Snapshots.Count);
        ok(Snapshots.Bytes == (2 * (TOKEN_LENGTH + 1) + 1) * sizeof(WCHAR), "%lu bytes\n", Snapshots.Bytes);
        ok(Returned == FIELD_OFFSET(SNAPSHOTS, Names) + Snapshots.Bytes, "%lu returned\n", Returned);
        winetest_pop_context();
        if (Status || Snapshots.Returned != 2)
            return FALSE;
    }
    StringCchCopyW(Newest, _countof(Newest), Snapshots.Names);
    StringCchCopyW(Oldest, _countof(Oldest), Snapshots.Names + TOKEN_LENGTH + 1);
    ok(wcslen(Newest) == TOKEN_LENGTH && !wcsncmp(Newest, L"@GMT-", 5), "%s\n", wine_dbgstr_w(Newest));
    ok(wcscmp(Newest, Oldest) > 0, "%s before %s\n", wine_dbgstr_w(Newest), wine_dbgstr_w(Oldest));

    Status = Enumerate(Path(L"\\versions", NULL, L""), GENERIC_READ, &Snapshots, 12, &Returned);
    ok(Status == STATUS_INVALID_PARAMETER && Returned == 0, "status 0x%lx, %lu returned\n", Status, Returned);
    Status = Enumerate(Path(L"\\versions", NULL, L""), FILE_READ_ATTRIBUTES, &Snapshots, sizeof(Snapshots), &Returned);
    ok(Status == STATUS_ACCESS_DENIED && Returned == 0, "status 0x%lx, %lu returned\n", Status, Returned);
    return TRUE;
}

static void
check_file(_In_ int Line, _In_ PCWSTR Name, _In_ const char *Expected, _In_ DWORD Error)
{
    HANDLE File = Open(Name, GENERIC_READ);
    char Text[40] = "";
    DWORD Read = 0;

    if (Error)
    {
        ok_(__FILE__, Line)(File == INVALID_HANDLE_VALUE && GetLastError() == Error, "%s: error %lu\n", wine_dbgstr_w(Name),
                            GetLastError());
    }
    else
    {
        ok_(__FILE__, Line)(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", wine_dbgstr_w(Name), GetLastError());
        ReadFile(File, Text, sizeof(Text) - 1, &Read, NULL);
        ok_(__FILE__, Line)(!strcmp(Text, Expected), "%s: \"%s\"\n", wine_dbgstr_w(Name), Text);
        ok_(__FILE__, Line)(GetFileSize(File, NULL) == strlen(Expected), "%s: %lu bytes\n", wine_dbgstr_w(Name),
                            GetFileSize(File, NULL));
    }
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}
#define check_text(Name, Expected) check_file(__LINE__, Name, Expected, 0)
#define check_error(Name, Error) check_file(__LINE__, Name, NULL, Error)

static void
Test_Read(void)
{
    WCHAR Lower[TOKEN_LENGTH + 1], Final[MAX_PATH];
    HANDLE File;
    ULONG Round;

    /* the second round finds what the first one left in the caches */
    for (Round = 0; Round < 2; Round++)
    {
        check_text(Path(L"\\versions\\file.txt", NULL, L""), "version 3 3 3");
        check_text(Path(L"\\", Newest, L"\\versions\\file.txt"), "version 2 2");
        check_text(Path(L"\\", Oldest, L"\\versions\\file.txt"), "version 1");
        check_text(Path(L"\\versions\\", Newest, L"\\file.txt"), "version 2 2");
        check_text(Path(L"\\versions\\", Oldest, L"\\file.txt"), "version 1");
        check_text(Path(L"\\", Newest, L"\\versions\\gone.txt"), "gone");
        check_text(Path(L"\\versions\\new.txt", NULL, L""), "new");
        check_error(Path(L"\\", Newest, L"\\versions\\new.txt"), ERROR_FILE_NOT_FOUND);
        check_error(Path(L"\\versions\\gone.txt", NULL, L""), ERROR_FILE_NOT_FOUND);
    }
    StringCchCopyW(Lower, _countof(Lower), Oldest);
    _wcslwr(Lower);
    check_text(Path(L"\\", Lower, L"\\versions\\file.txt"), "version 1");

    /* a moment without a version, one that does not exist, and what only looks like one */
    check_error(Path(L"\\", L"@GMT-1999.12.31-10.00.00", L"\\versions\\file.txt"),
                Samba ? ERROR_PATH_NOT_FOUND : ERROR_FILE_NOT_FOUND);
    check_text(Path(L"\\", L"@GMT-2026.13.02-10.00.00", L"\\versions\\file.txt"), "version 3 3 3");
    check_error(Path(L"\\", L"@GMT-2026.12.02", L"\\versions\\file.txt"), ERROR_PATH_NOT_FOUND);
    if (Samba)
        check_text(Path(L"\\versions\\file.txt\\", Newest, L""), "version 2 2");
    else
        check_error(Path(L"\\versions\\file.txt\\", Newest, L""), ERROR_DIRECTORY);

    for (Round = 0; Round < 2; Round++)
    {
        PCWSTR Name = Round ? Path(L"\\versions\\", Oldest, L"\\file.txt") : Path(L"\\", Oldest, L"\\versions\\file.txt");

        File = Open(Name, GENERIC_READ);
        ok(GetFinalPathNameByHandleW(File, Final, _countof(Final), 0) != 0, "error %lu\n", GetLastError());
        /* with SMB 3.1.1 the server names the file, and Samba leaves the moment out */
        ok(!wcsncmp(Final, L"\\\\?\\UNC\\", 8) &&
               (!_wcsicmp(Final + 8, Name + 2) ||
                (Samba && !_wcsicmp(Final + 8, Path(L"\\versions\\file.txt", NULL, L"") + 2))), "%s for %s\n",
           wine_dbgstr_w(Final), wine_dbgstr_w(Name));
        CloseHandle(File);
    }
}

static void
check_list(_In_ int Line, _In_ PCWSTR Pattern, _In_ PCWSTR Expected)
{
    WCHAR List[200] = L"";
    WIN32_FIND_DATAW Data;
    HANDLE Find = FindFirstFileW(Pattern, &Data);

    ok_(__FILE__, Line)(Find != INVALID_HANDLE_VALUE, "%s: error %lu\n", wine_dbgstr_w(Pattern), GetLastError());
    if (Find == INVALID_HANDLE_VALUE)
        return;
    do
    {
        if (Data.cFileName[0] != L'.')
            StringCchPrintfW(List + wcslen(List), _countof(List) - wcslen(List), L"%s %lu;", Data.cFileName, Data.nFileSizeLow);
    } while (FindNextFileW(Find, &Data));
    ok_(__FILE__, Line)(GetLastError() == ERROR_NO_MORE_FILES, "error %lu\n", GetLastError());
    FindClose(Find);
    ok_(__FILE__, Line)(!wcscmp(List, Expected), "%s: %s\n", wine_dbgstr_w(Pattern), wine_dbgstr_w(List));
}

static void
Test_List(void)
{
    check_list(__LINE__, Path(L"\\versions\\*.txt", NULL, L""), L"file.txt 13;new.txt 3;");
    check_list(__LINE__, Path(L"\\", Newest, L"\\versions\\*.txt"), L"file.txt 11;gone.txt 4;");
    check_list(__LINE__, Path(L"\\versions\\", Oldest, L"\\*.txt"), L"file.txt 9;gone.txt 4;");
    check_list(__LINE__, Path(L"\\", Oldest, L"\\versions\\file.txt"), L"file.txt 9;");
    ok(GetFileAttributesW(Path(L"\\", Newest, L"\\versions")) == FILE_ATTRIBUTE_DIRECTORY, "error %lu\n", GetLastError());
    ok(GetFileAttributesW(Path(L"\\", Newest, L"")) & FILE_ATTRIBUTE_DIRECTORY, "error %lu\n", GetLastError());
    ok(GetFileAttributesW(Path(L"\\versions\\", Newest, L"\\")) == FILE_ATTRIBUTE_DIRECTORY, "error %lu\n", GetLastError());
}

#define check_refused(Call) do \
{ \
    BOOL Ret_; \
    SetLastError(0xdeadbeef); \
    Ret_ = (Call); \
    ok(!Ret_ && GetLastError() == ERROR_WRITE_PROTECT, "%s: %d, error %lu\n", #Call, Ret_, GetLastError()); \
} while (0)

static void
Test_Change(void)
{
    HANDLE File;

    File = CreateFileW(Path(L"\\", Newest, L"\\versions\\file.txt"), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_WRITE_PROTECT, "error %lu\n", GetLastError());
    File = CreateFileW(Path(L"\\", Newest, L"\\versions\\made.txt"), GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_WRITE_PROTECT, "error %lu\n", GetLastError());
    check_refused(DeleteFileW(Path(L"\\", Newest, L"\\versions\\file.txt")));
    check_refused(CreateDirectoryW(Path(L"\\", Newest, L"\\versions\\made"), NULL));
    check_refused(SetFileAttributesW(Path(L"\\", Newest, L"\\versions\\file.txt"), FILE_ATTRIBUTE_READONLY));
    check_text(Path(L"\\", Newest, L"\\versions\\file.txt"), "version 2 2");
}

/* what "Copy" and "Restore" of the Previous Versions page do */
static void
Test_Restore(void)
{
    WCHAR Local[MAX_PATH], Remote[MAX_PATH], Folder[MAX_PATH], Current[MAX_PATH];
    HANDLE File;

    GetTempPathW(_countof(Folder), Folder);
    GetTempFileNameW(Folder, L"ver", 0, Local);
    ok(CopyFileW(Path(L"\\", Oldest, L"\\versions\\file.txt"), Local, FALSE), "error %lu\n", GetLastError());
    check_text(Local, "version 1");
    DeleteFileW(Local);
    UncScratchPath(Remote, _countof(Remote), L"version");
    ok(CopyFileW(Path(L"\\", Oldest, L"\\versions\\file.txt"), Remote, FALSE), "error %lu\n", GetLastError());
    check_text(Remote, "version 1");
    ok(CopyFileW(Path(L"\\", Newest, L"\\versions\\file.txt"), Remote, FALSE), "error %lu\n", GetLastError());
    check_text(Remote, "version 2 2");

    /* a version has the file number of the file it is a version of, but it is another file */
    StringCchCopyW(Current, _countof(Current), Path(L"\\versions\\file.txt", NULL, L""));
    if (!CopyFileW(Current, Remote, FALSE))
    {
        ok(FALSE, "the file is not saved, error %lu\n", GetLastError());
        DeleteFileW(Remote);
        return;
    }
    ok(CopyFileW(Path(L"\\", Oldest, L"\\versions\\file.txt"), Current, FALSE), "error %lu\n", GetLastError());
    check_text(Current, "version 1");
    ok(CopyFileW(Path(L"\\versions\\", Newest, L"\\file.txt"), Current, FALSE), "error %lu\n", GetLastError());
    check_text(Current, "version 2 2");
    ok(!CopyFileW(Current, Current, FALSE) && GetLastError() == ERROR_SHARING_VIOLATION, "error %lu\n", GetLastError());
    /* somebody reads the file: it depends on whether he lets it be written */
    File = CreateFileW(Current, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(CopyFileW(Path(L"\\", Oldest, L"\\versions\\file.txt"), Current, FALSE), "error %lu\n", GetLastError());
        CloseHandle(File);
        check_text(Current, "version 1");
    }
    File = CreateFileW(Current, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        ok(!CopyFileW(Path(L"\\", Newest, L"\\versions\\file.txt"), Current, FALSE) && GetLastError() == ERROR_SHARING_VIOLATION,
           "error %lu\n", GetLastError());
        CloseHandle(File);
        check_text(Current, "version 1");
    }
    ok(CopyFileW(Remote, Current, FALSE), "error %lu\n", GetLastError());
    check_text(Current, "version 3 3 3");
    ok(DeleteFileW(Remote), "error %lu\n", GetLastError());
}

START_TEST(UncPreviousVersions)
{
    if (!UncHaveShare(ShareRoot, _countof(ShareRoot)))
        return;
    if (GetFileAttributesW(Path(L"\\versions\\file.txt", NULL, L"")) == INVALID_FILE_ATTRIBUTES)
    {
        skip("The share has no folder with previous versions\n");
        return;
    }
    if (!Test_Enumerate())
        return;
    Test_Read();
    Test_List();
    Test_Change();
    Test_Restore();
}
