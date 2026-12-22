/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Files on a network share that another client changes
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <uncshare.h>

/*
 * APITEST_UNC_OTHER is the same share by another name of its server, such as its address for its name. To the server
 * that is another client. All changes need the file that is kept open here to be closed first, so the server waits
 * until this side knows about them.
 */
#define UNC_OTHER_ENV L"APITEST_UNC_OTHER"

static WCHAR Other[MAX_PATH];

static HANDLE
OpenForRead(_In_ PCWSTR Path)
{
    SetLastError(0xdeadbeef);
    return CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
}

static VOID
Holds(_In_ PCWSTR Path, _In_ PCSTR Text, _In_ PCSTR When)
{
    HANDLE File = OpenForRead(Path);
    char Buffer[64];
    DWORD Read = 0, i;

    ok(File != INVALID_HANDLE_VALUE, "%s: error %lu\n", When, GetLastError());
    ok(GetFileSize(File, NULL) == strlen(Text), "%s: %lu bytes\n", When, GetFileSize(File, NULL));
    for (i = 0; i < 2; i++)
    {
        memset(Buffer, 0, sizeof(Buffer));
        SetFilePointer(File, 0, NULL, FILE_BEGIN);
        ok(ReadFile(File, Buffer, sizeof(Buffer) - 1, &Read, NULL), "%s: error %lu\n", When, GetLastError());
        ok(Read == strlen(Text) && !strcmp(Buffer, Text), "%s: \"%s\"\n", When, Buffer);
    }
    CloseHandle(File);
}

static BOOL
Write(_In_ PCWSTR Path, _In_ PCSTR Text, _In_ DWORD Disposition)
{
    HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, Disposition, 0, NULL);
    DWORD Written = 0;
    BOOL Done;

    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    Done = WriteFile(File, Text, (DWORD)strlen(Text), &Written, NULL) && Written == strlen(Text) && SetEndOfFile(File);
    return CloseHandle(File) && Done;
}

START_TEST(UncOtherClient)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Moved[MAX_PATH], There[MAX_PATH], MovedThere[MAX_PATH];
    HANDLE File;
    ULONG Round;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!GetEnvironmentVariableW(UNC_OTHER_ENV, Other, _countof(Other)))
    {
        skip("APITEST_UNC_OTHER does not name the share a second time\n");
        return;
    }
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        return;
    }
    for (Round = 0; Round < 3; Round++)
    {
        static const PCWSTR Tags[][2] = { { L"other0", L"moved0" }, { L"other1", L"moved1" }, { L"other2", L"moved2" } };

        /* new names each time: that a file was not there is remembered for some seconds */
        UncScratchPath(Path, _countof(Path), Tags[Round][0]);
        UncScratchPath(Moved, _countof(Moved), Tags[Round][1]);
        StringCchPrintfW(There, _countof(There), L"%s%s", Other, Path + wcslen(Root));
        StringCchPrintfW(MovedThere, _countof(MovedThere), L"%s%s", Other, Moved + wcslen(Root));

        ok(Write(Path, "the first text", CREATE_NEW), "error %lu\n", GetLastError());
        Holds(Path, "the first text", "new");

        /* the same length, so that the size does not give the change away */
        ok(Write(There, "another   text", OPEN_EXISTING), "error %lu\n", GetLastError());
        Holds(Path, "another   text", "written there");
        ok(Write(There, "short", CREATE_ALWAYS), "error %lu\n", GetLastError());
        Holds(Path, "short", "replaced there");
        ok(Write(There, "a longer text than before", OPEN_EXISTING), "error %lu\n", GetLastError());
        Holds(Path, "a longer text than before", "extended there");

        /* while a program here has it open nobody can change it */
        File = OpenForRead(Path);
        ok(File != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
        ok(!Write(There, "x", OPEN_EXISTING) && GetLastError() == ERROR_SHARING_VIOLATION, "error %lu\n", GetLastError());
        ok(!DeleteFileW(There) && GetLastError() == ERROR_SHARING_VIOLATION, "error %lu\n", GetLastError());
        ok(!MoveFileW(There, MovedThere) && GetLastError() == ERROR_SHARING_VIOLATION, "error %lu\n", GetLastError());
        CloseHandle(File);
        Holds(Path, "a longer text than before", "not changed");

        ok(MoveFileW(There, MovedThere), "error %lu\n", GetLastError());
        File = OpenForRead(Path);
        ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu\n", GetLastError());
        Holds(Moved, "a longer text than before", "renamed there");

        /* another file takes the name */
        ok(Write(There, "the second file", CREATE_NEW), "error %lu\n", GetLastError());
        ok(DeleteFileW(MovedThere), "error %lu\n", GetLastError());
        ok(MoveFileW(There, MovedThere), "error %lu\n", GetLastError());
        Holds(Moved, "the second file", "another file there");

        ok(DeleteFileW(MovedThere), "error %lu\n", GetLastError());
        File = OpenForRead(Moved);
        ok(File == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND, "error %lu\n", GetLastError());
    }
}
