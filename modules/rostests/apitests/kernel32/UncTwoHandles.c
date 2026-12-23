/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A file on a network share that is open twice shows the same data and size through both handles
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <uncshare.h>

/* the same share by another name of its server: to the server that is another client */
#define UNC_OTHER_ENV L"APITEST_UNC_OTHER"

#define ANY_SHARE (FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE)

static HANDLE
Open(_In_ PCWSTR Path, _In_ DWORD Access, _In_ DWORD Disposition, _In_ DWORD Flags)
{
    HANDLE File = CreateFileW(Path, Access, ANY_SHARE, NULL, Disposition, Flags, NULL);

    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(%S) failed: %lu\n", Path, GetLastError());
    return File;
}

static VOID
Put(_In_ HANDLE File, _In_ DWORD Offset, _In_ PCSTR Text)
{
    DWORD Written = 0;

    SetFilePointer(File, Offset, NULL, FILE_BEGIN);
    ok(WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text), "WriteFile failed: %lu\n",
       GetLastError());
}

static VOID
Holds(_In_ HANDLE File, _In_ BOOL Overlapped, _In_ DWORD Offset, _In_ PCSTR Text, _In_ DWORD Size, _In_ PCSTR When)
{
    OVERLAPPED Request = { 0 };
    char Buffer[64] = "";
    DWORD Read = 0, Error = NO_ERROR;

    Request.Offset = Offset;
    if (Overlapped)
        Request.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ReadFile(File, Buffer, sizeof(Buffer) - 1, Overlapped ? NULL : &Read, &Request))
        Error = GetLastError();
    if (Overlapped)
    {
        if (Error == NO_ERROR || Error == ERROR_IO_PENDING)
            Error = GetOverlappedResult(File, &Request, &Read, TRUE) ? NO_ERROR : GetLastError();
        CloseHandle(Request.hEvent);
    }
    ok(Error == (*Text ? NO_ERROR : ERROR_HANDLE_EOF), "%s: error %lu\n", When, Error);
    ok(Read == strlen(Text) && !memcmp(Buffer, Text, Read), "%s: %lu bytes \"%.*s\"\n", When, Read, (int)Read, Buffer);
    ok(GetFileSize(File, NULL) == Size, "%s: the size is %lu\n", When, GetFileSize(File, NULL));
}

static VOID
Rename(_In_ HANDLE File, _In_ PCWSTR Path)
{
    struct
    {
        FILE_RENAME_INFO Info;
        WCHAR Name[MAX_PATH];
    } Buffer = { { 0 } };

    Buffer.Info.FileNameLength = (DWORD)(wcslen(Path) * sizeof(WCHAR));
    StringCchCopyW(Buffer.Info.FileName, _countof(Buffer.Name), Path);
    ok(SetFileInformationByHandle(File, FileRenameInfo, &Buffer, sizeof(Buffer)), "the rename failed: %lu\n", GetLastError());
}

static VOID
TestRenamed(VOID)
{
    WCHAR Old[MAX_PATH], New[MAX_PATH];
    HANDLE First, Second, Other;

    UncScratchPath(Old, _countof(Old), L"two-old");
    UncScratchPath(New, _countof(New), L"two-new");
    First = Open(Old, GENERIC_READ | GENERIC_WRITE | DELETE, CREATE_ALWAYS, 0);
    Rename(First, New);
    Second = Open(New, GENERIC_READ | GENERIC_WRITE, OPEN_EXISTING, 0);
    Other = Open(Old, GENERIC_READ | GENERIC_WRITE, CREATE_NEW, 0);

    Put(Second, 0, "abc");
    Holds(First, FALSE, 0, "abc", 3, "written after the rename");
    Put(First, 3, "defgh");
    Holds(Second, FALSE, 0, "abcdefgh", 8, "written by the first handle");
    SetFilePointer(Second, 5, NULL, FILE_BEGIN);
    ok(SetEndOfFile(Second), "SetEndOfFile failed: %lu\n", GetLastError());
    Holds(First, FALSE, 0, "abcde", 5, "cut");
    Holds(First, FALSE, 5, "", 5, "behind the end");
    Holds(Other, FALSE, 0, "", 0, "the file that has the old name now");

    CloseHandle(Other);
    CloseHandle(Second);
    CloseHandle(First);
    DeleteFileW(Old);
    DeleteFileW(New);
}

static VOID
TestOtherClient(_In_ PCWSTR Root, _In_ PCWSTR Other, _In_ BOOL Overlapped, _In_ DWORD Access)
{
    WCHAR Path[MAX_PATH], There[MAX_PATH];
    HANDLE File, Writer;

    UncScratchPath(Path, _countof(Path), L"two-grow");
    StringCchPrintfW(There, _countof(There), L"%s%s", Other, Path + wcslen(Root));
    Writer = Open(There, GENERIC_WRITE, CREATE_ALWAYS, 0);
    Put(Writer, 0, "first");
    File = Open(Path, Access, OPEN_EXISTING, Overlapped ? FILE_FLAG_OVERLAPPED : 0);
    Holds(File, Overlapped, 0, "first", 5, "as it was opened");
    Holds(File, Overlapped, 5, "", 5, "at the end");
    Put(Writer, 5, "second");
    Holds(File, Overlapped, 5, "second", 11, "longer now");
    Holds(File, Overlapped, 11, "", 11, "at the new end");
    Put(Writer, 20, "third");
    Holds(File, Overlapped, 20, "third", 25, "with a gap");
    SetFilePointer(Writer, 3, NULL, FILE_BEGIN);
    ok(SetEndOfFile(Writer), "SetEndOfFile failed: %lu\n", GetLastError());
    Holds(File, Overlapped, 0, "fir", 3, "shorter now");
    CloseHandle(File);
    CloseHandle(Writer);
    DeleteFileW(Path);
}

START_TEST(UncTwoHandles)
{
    WCHAR Root[MAX_PATH], Other[MAX_PATH];

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        return;
    }
    TestRenamed();
    if (!GetEnvironmentVariableW(UNC_OTHER_ENV, Other, _countof(Other)))
    {
        skip("APITEST_UNC_OTHER does not name the share a second time\n");
        return;
    }
    TestOtherClient(Root, Other, FALSE, GENERIC_READ);
    TestOtherClient(Root, Other, TRUE, GENERIC_READ);
    TestOtherClient(Root, Other, FALSE, GENERIC_READ | GENERIC_WRITE);
    TestOtherClient(Root, Other, TRUE, GENERIC_READ | GENERIC_WRITE);
}
