/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ReadDirectoryChangesW on a folder of a network share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * Every wait is for a change the test made itself, so none has a time limit. That a change is not reported shows in
 * the next one that is.
 */

#include "precomp.h"
#include <uncshare.h>

typedef struct _WATCH
{
    HANDLE Folder;
    OVERLAPPED Overlapped;
    DWORD Bytes;
    DECLSPEC_ALIGN(8) BYTE Buffer[4096];
} WATCH;

static WCHAR s_Folder[MAX_PATH];

static LPCWSTR
Child(LPCWSTR Name)
{
    static WCHAR Paths[4][MAX_PATH];
    static UINT Next;
    LPWSTR Path = Paths[Next++ % _countof(Paths)];

    StringCchPrintfW(Path, MAX_PATH, L"%s\\%s", s_Folder, Name);
    return Path;
}

static void
Touch(LPCWSTR Name)
{
    HANDLE File = CreateFileW(Child(Name), GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);

    ok(File != INVALID_HANDLE_VALUE, "%ls, error %lu\n", Name, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
}

static BOOL
Open(WATCH *Watch)
{
    HANDLE Event = Watch->Overlapped.hEvent;

    ZeroMemory(Watch, sizeof(*Watch));
    Watch->Overlapped.hEvent = Event ? Event : CreateEventW(NULL, TRUE, FALSE, NULL);
    Watch->Folder = CreateFileW(s_Folder, FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                                OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, NULL);
    ok(Watch->Folder != INVALID_HANDLE_VALUE, "error %lu\n", GetLastError());
    return Watch->Folder != INVALID_HANDLE_VALUE;
}

static void
Start(int Line, WATCH *Watch, DWORD Length, BOOL Tree)
{
    BOOL Result;

    ZeroMemory(Watch->Buffer, sizeof(Watch->Buffer));
    ResetEvent(Watch->Overlapped.hEvent);
    Result = ReadDirectoryChangesW(Watch->Folder, Watch->Buffer, Length, Tree,
                                   FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME, NULL, &Watch->Overlapped, NULL);
    ok_(__FILE__, Line)(Result, "error %lu\n", GetLastError());
    if (!Result)
        SetEvent(Watch->Overlapped.hEvent);
}

/* only a test that fails waits this long */
static BOOL
Await(int Line, WATCH *Watch)
{
    DWORD Wait = WaitForSingleObject(Watch->Overlapped.hEvent, 300000);

    ok_(__FILE__, Line)(Wait == WAIT_OBJECT_0, "the server says nothing, %lu\n", Wait);
    return Wait == WAIT_OBJECT_0;
}

static void
Expect(int Line, WATCH *Watch, DWORD Error)
{
    DWORD Got;

    if (!Await(Line, Watch))
        CancelIoEx(Watch->Folder, &Watch->Overlapped);
    Got = GetOverlappedResult(Watch->Folder, &Watch->Overlapped, &Watch->Bytes, TRUE) ? NO_ERROR : GetLastError();
    ok_(__FILE__, Line)(Got == Error, "error %lu, expected %lu, %lu bytes\n", Got, Error, Watch->Bytes);
}

/* Changes is a list of an action and a name each, ended by an action 0; the server may tell them in several answers */
static void
ExpectChanges(int Line, WATCH *Watch, BOOL Tree, ...)
{
    PFILE_NOTIFY_INFORMATION Entry = NULL;
    DWORD Action;
    va_list Changes;

    va_start(Changes, Tree);
    while ((Action = va_arg(Changes, DWORD)) != 0)
    {
        LPCWSTR Name = va_arg(Changes, LPCWSTR);

        if (Entry == NULL || Entry->NextEntryOffset == 0)
        {
            if (Entry != NULL)
                Start(Line, Watch, sizeof(Watch->Buffer), Tree);
            Expect(Line, Watch, NO_ERROR);
            ok_(__FILE__, Line)(Watch->Bytes >= FIELD_OFFSET(FILE_NOTIFY_INFORMATION, FileName), "%lu bytes for \"%ls\"\n",
                                Watch->Bytes, Name);
            if (Watch->Bytes < FIELD_OFFSET(FILE_NOTIFY_INFORMATION, FileName))
                break;
            Entry = (PFILE_NOTIFY_INFORMATION)Watch->Buffer;
        }
        else
        {
            Entry = (PFILE_NOTIFY_INFORMATION)((PBYTE)Entry + Entry->NextEntryOffset);
        }
        ok_(__FILE__, Line)(Entry->Action == Action && Entry->FileNameLength == wcslen(Name) * sizeof(WCHAR) &&
                            !memcmp(Entry->FileName, Name, Entry->FileNameLength), "action %lu \"%.*ls\", expected %lu \"%ls\"\n",
                            Entry->Action, (int)(Entry->FileNameLength / sizeof(WCHAR)), Entry->FileName, Action, Name);
    }
    va_end(Changes);
    ok_(__FILE__, Line)(Entry == NULL || Entry->NextEntryOffset == 0, "more changes than expected\n");
}

START_TEST(UncReadDirectoryChangesW)
{
    static WATCH Watch, Other;
    WCHAR Root[MAX_PATH];
    DWORD Bytes;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    if (!UncShareIsWritable(Root))
    {
        skip("the share is read-only for this account\n");
        return;
    }
    UncScratchPath(s_Folder, _countof(s_Folder), L"watch");
    ok(CreateDirectoryW(s_Folder, NULL), "%ls, error %lu\n", s_Folder, GetLastError());
    ok(CreateDirectoryW(Child(L"sub"), NULL), "error %lu\n", GetLastError());
    if (!Open(&Watch) || !Open(&Other))
    {
        if (Watch.Folder != INVALID_HANDLE_VALUE)
            CloseHandle(Watch.Folder);
        RemoveDirectoryW(Child(L"sub"));
        RemoveDirectoryW(s_Folder);
        return;
    }

    /* a watch that is called off; its folder is not watched again, which Windows 11 does not tell every server */
    Start(__LINE__, &Watch, sizeof(Watch.Buffer), FALSE);
    ok(CancelIo(Watch.Folder), "error %lu\n", GetLastError());
    Expect(__LINE__, &Watch, ERROR_OPERATION_ABORTED);
    CloseHandle(Watch.Folder);
    ok(Open(&Watch), "error %lu\n", GetLastError());
    Start(__LINE__, &Watch, sizeof(Watch.Buffer), FALSE);
    ok(CancelIoEx(Watch.Folder, &Watch.Overlapped), "error %lu\n", GetLastError());
    Expect(__LINE__, &Watch, ERROR_OPERATION_ABORTED);
    CloseHandle(Watch.Folder);
    ok(Open(&Watch), "error %lu\n", GetLastError());

    Start(__LINE__, &Watch, sizeof(Watch.Buffer), FALSE);
    Touch(L"one");
    ExpectChanges(__LINE__, &Watch, FALSE, FILE_ACTION_ADDED, L"one", 0);
    Start(__LINE__, &Watch, sizeof(Watch.Buffer), FALSE);
    ok(MoveFileW(Child(L"one"), Child(L"two")), "error %lu\n", GetLastError());
    ExpectChanges(__LINE__, &Watch, FALSE, FILE_ACTION_RENAMED_OLD_NAME, L"one", FILE_ACTION_RENAMED_NEW_NAME, L"two", 0);
    Start(__LINE__, &Watch, sizeof(Watch.Buffer), FALSE);
    ok(DeleteFileW(Child(L"two")), "error %lu\n", GetLastError());
    ExpectChanges(__LINE__, &Watch, FALSE, FILE_ACTION_REMOVED, L"two", 0);

    /* a change in a folder below is told to the watch of the tree only */
    Start(__LINE__, &Watch, sizeof(Watch.Buffer), FALSE);
    Start(__LINE__, &Other, sizeof(Other.Buffer), TRUE);
    Touch(L"sub\\below");
    ExpectChanges(__LINE__, &Other, TRUE, FILE_ACTION_ADDED, L"sub\\below", 0);
    Touch(L"three");
    ExpectChanges(__LINE__, &Watch, FALSE, FILE_ACTION_ADDED, L"three", 0);

    /* a buffer too small for the change: success without a byte, the caller lists the folder again */
    Start(__LINE__, &Watch, sizeof(FILE_NOTIFY_INFORMATION), FALSE);
    Touch(L"a name that does not fit");
    Expect(__LINE__, &Watch, NO_ERROR);
    ok(Watch.Bytes == 0, "%lu bytes\n", Watch.Bytes);

    /* the folder is closed under its watch */
    CloseHandle(Watch.Folder);
    ok(Open(&Watch), "error %lu\n", GetLastError());
    Start(__LINE__, &Watch, sizeof(Watch.Buffer), FALSE);
    CloseHandle(Watch.Folder);
    Await(__LINE__, &Watch);
    Bytes = (DWORD)Watch.Overlapped.InternalHigh;
    ok(Watch.Overlapped.Internal == 0x10B /* STATUS_NOTIFY_CLEANUP */ && Bytes == 0, "status %08lx, %lu bytes\n",
       (DWORD)Watch.Overlapped.Internal, Bytes);

    CloseHandle(Other.Folder);
    CloseHandle(Watch.Overlapped.hEvent);
    CloseHandle(Other.Overlapped.hEvent);
    DeleteFileW(Child(L"sub\\below"));
    DeleteFileW(Child(L"three"));
    DeleteFileW(Child(L"a name that does not fit"));
    ok(RemoveDirectoryW(Child(L"sub")), "error %lu\n", GetLastError());
    ok(RemoveDirectoryW(s_Folder), "error %lu\n", GetLastError());
}
