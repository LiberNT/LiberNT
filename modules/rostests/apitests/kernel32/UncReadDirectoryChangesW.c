/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ReadDirectoryChangesW on a network share directory
 */

/*
 * Runs unchanged on Windows 11 and on LiberNT. Lane needed for each check:
 *   lane A (M1b, change notification) - every check in this file. A file is
 *   created and deleted in the share root while a notification is pending on
 *   the directory. The test skips when the share is read-only.
 */

#include "precomp.h"
#include <uncshare.h>

#define NOTIFY_BUFFER_SIZE 4096

typedef struct _NOTIFY
{
    HANDLE Directory;
    OVERLAPPED Overlapped;
    BYTE Buffer[NOTIFY_BUFFER_SIZE];
    WCHAR Name[64];
} NOTIFY, *PNOTIFY;

/* Issues one asynchronous notification for a file name change in the directory: the call answers at
 * once, FALSE with ERROR_IO_PENDING (reported here as TRUE); anything else is a failure with its error */
static
BOOL
IssueNotify(
    _Inout_ PNOTIFY Notify)
{
    HANDLE Event = Notify->Overlapped.hEvent;
    BOOL Result;
    DWORD Error;

    ZeroMemory(&Notify->Overlapped, sizeof(Notify->Overlapped));
    Notify->Overlapped.hEvent = Event;
    ZeroMemory(Notify->Buffer, sizeof(Notify->Buffer));
    Result = ReadDirectoryChangesW(Notify->Directory, Notify->Buffer, sizeof(Notify->Buffer), FALSE,
                                   FILE_NOTIFY_CHANGE_FILE_NAME, NULL, &Notify->Overlapped, NULL);
    Error = GetLastError();
    if (!Result && Error == ERROR_IO_PENDING)
        return TRUE;
    if (!Result)
        SetLastError(Error);
    return Result;
}

/* Waits for the pending notification and returns its action, or 0 on failure */
static
DWORD
WaitNotify(
    _Inout_ PNOTIFY Notify,
    _In_ DWORD Milliseconds,
    _Out_ LPWSTR Name,
    _In_ DWORD NameCount)
{
    PFILE_NOTIFY_INFORMATION Information;
    DWORD Wait, Bytes = 0, Copy;

    Name[0] = 0;
    Wait = WaitForSingleObject(Notify->Overlapped.hEvent, Milliseconds);
    ok(Wait == WAIT_OBJECT_0, "WaitForSingleObject(notification) returned %lu\n", Wait);
    if (Wait != WAIT_OBJECT_0)
        return 0;

    Bytes = 0;
    if (!GetOverlappedResult(Notify->Directory, &Notify->Overlapped, &Bytes, FALSE))
    {
        ok(0, "GetOverlappedResult failed: %lu\n", GetLastError());
        return 0;
    }
    ok(Bytes >= sizeof(FILE_NOTIFY_INFORMATION), "the notification returned %lu bytes\n", Bytes);
    if (Bytes < sizeof(FILE_NOTIFY_INFORMATION))
        return 0;

    Information = (PFILE_NOTIFY_INFORMATION)Notify->Buffer;
    ok(Information->NextEntryOffset == 0 || Information->NextEntryOffset < Bytes,
       "NextEntryOffset %lu with %lu bytes\n", Information->NextEntryOffset, Bytes);
    Copy = min(Information->FileNameLength, (NameCount - 1) * sizeof(WCHAR));
    memcpy(Name, Information->FileName, Copy);
    Name[Copy / sizeof(WCHAR)] = 0;
    return Information->Action;
}

START_TEST(UncReadDirectoryChangesW)
{
    WCHAR Root[MAX_PATH], Path[MAX_PATH], Sub[MAX_PATH], Name[64];
    NOTIFY Notify;
    HANDLE File;
    DWORD Action, Error;
    BOOL Result;

    if (!UncHaveShare(Root, _countof(Root)))
        return;

    ZeroMemory(&Notify, sizeof(Notify));
    Notify.Directory = CreateFileW(Root, FILE_LIST_DIRECTORY | FILE_READ_ATTRIBUTES,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    ok(Notify.Directory != INVALID_HANDLE_VALUE, "CreateFileW(share root, OVERLAPPED) failed: %lu\n", GetLastError());
    if (Notify.Directory == INVALID_HANDLE_VALUE)
        return;

    /* lane A: a notification is pending without a change */
    Notify.Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Notify.Overlapped.hEvent != NULL, "CreateEventW failed: %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Result = IssueNotify(&Notify);
    Error = GetLastError();
    ok(Result != FALSE, "ReadDirectoryChangesW failed: %lu\n", Error);
    ok(WaitForSingleObject(Notify.Overlapped.hEvent, 300) == WAIT_TIMEOUT, "a notification completed without a change\n");

    /* lane A: CancelIo completes the pending notification with ERROR_OPERATION_ABORTED */
    SetLastError(0xdeadbeef);
    Result = CancelIo(Notify.Directory);
    Error = GetLastError();
    ok(Result != FALSE, "CancelIo failed: %lu\n", Error);
    {
        DWORD Bytes = 0;
        ok(WaitForSingleObject(Notify.Overlapped.hEvent, 10000) == WAIT_OBJECT_0, "the cancelled notification did not complete\n");
        SetLastError(0xdeadbeef);
        Result = GetOverlappedResult(Notify.Directory, &Notify.Overlapped, &Bytes, FALSE);
        Error = GetLastError();
        ok(Result == FALSE, "GetOverlappedResult of the cancelled notification succeeded\n");
        ok(Error == ERROR_OPERATION_ABORTED, "GetOverlappedResult of the cancelled notification returned error %lu, expected ERROR_OPERATION_ABORTED(995)\n", Error);
    }

    /* A server may answer a notification with the changes made since the directory handle was
     * opened (the writable probe's file, here): one notification drains them before the lanes */
    ResetEvent(Notify.Overlapped.hEvent);
    IssueNotify(&Notify);
    if (WaitForSingleObject(Notify.Overlapped.hEvent, 5000) == WAIT_OBJECT_0)
    {
        DWORD Bytes = 0;
        GetOverlappedResult(Notify.Directory, &Notify.Overlapped, &Bytes, FALSE);
    }
    if (!UncShareIsWritable(Root))
    {
        skip("The share is read-only for this account\n");
        CloseHandle(Notify.Overlapped.hEvent);
        CloseHandle(Notify.Directory);
        return;
    }

    /* lane A: a file created in the directory is FILE_ACTION_ADDED with its name */
    ok(UncScratchPath(Path, _countof(Path), L"notify"), "build the scratch path\n");
    wcscpy(Name, wcsrchr(Path, L'\\') + 1);
    ResetEvent(Notify.Overlapped.hEvent);
    Result = IssueNotify(&Notify);
    ok(Result != FALSE, "ReadDirectoryChangesW failed: %lu\n", GetLastError());
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(scratch) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    Action = WaitNotify(&Notify, 15000, Notify.Name, _countof(Notify.Name));
    ok(Action == FILE_ACTION_ADDED, "the notification action is %lu, expected FILE_ACTION_ADDED(1)\n", Action);
    ok(_wcsicmp(Notify.Name, Name) == 0, "the notification names \"%ls\", expected \"%ls\"\n", Notify.Name, Name);

    /* lane A: a file deleted from the directory is FILE_ACTION_REMOVED with its name */
    ResetEvent(Notify.Overlapped.hEvent);
    Result = IssueNotify(&Notify);
    ok(Result != FALSE, "ReadDirectoryChangesW failed: %lu\n", GetLastError());
    Result = DeleteFileW(Path);
    ok(Result != FALSE, "DeleteFileW(scratch) failed: %lu\n", GetLastError());
    Action = WaitNotify(&Notify, 15000, Notify.Name, _countof(Notify.Name));
    ok(Action == FILE_ACTION_REMOVED, "the notification action is %lu, expected FILE_ACTION_REMOVED(2)\n", Action);
    ok(_wcsicmp(Notify.Name, Name) == 0, "the notification names \"%ls\", expected \"%ls\"\n", Notify.Name, Name);

    /* lane A: a change in a subdirectory is not reported when the subtree is not watched (the
     * subdirectory is a scratch one: the share need not have a "sub") */
    ok(UncScratchPath(Sub, _countof(Sub), L"sub"), "build a scratch subdirectory name\n");
    ok(CreateDirectoryW(Sub, NULL), "CreateDirectoryW(scratch subdirectory) failed: %lu\n", GetLastError());
    ok(UncScratchPath(Path, _countof(Path), L"notify"), "build a scratch name\n");
    wcscpy(Name, wcsrchr(Path, L'\\') + 1);
    StringCchPrintfW(Path, _countof(Path), L"%s\\%s", Sub, Name);
    ResetEvent(Notify.Overlapped.hEvent);
    Result = IssueNotify(&Notify);
    ok(Result != FALSE, "ReadDirectoryChangesW failed: %lu\n", GetLastError());
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW(scratch in sub) failed: %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    Error = WaitForSingleObject(Notify.Overlapped.hEvent, 1500);
    ok(Error == WAIT_TIMEOUT, "a change in a subdirectory was reported although the subtree is not watched: %lu\n", Error);
    DeleteFileW(Path);
    RemoveDirectoryW(Sub);
    CancelIo(Notify.Directory);
    WaitForSingleObject(Notify.Overlapped.hEvent, 10000);

    CloseHandle(Notify.Overlapped.hEvent);
    CloseHandle(Notify.Directory);
}
