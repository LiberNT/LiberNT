/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests that work can be queued while the loader lock is held, as in the entry point of a DLL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <ndk/ldrfuncs.h>

static
DWORD
WINAPI
WorkItem(
    _In_ PVOID Parameter)
{
    SetEvent(Parameter);
    return 0;
}

static
VOID
CALLBACK
Completion(
    _In_ DWORD Error,
    _In_ DWORD Transferred,
    _In_ LPOVERLAPPED Overlapped)
{
    ok(Error == ERROR_SUCCESS, "the write failed, error %lu\n", Error);
    ok(Transferred == 1, "%lu bytes were written\n", Transferred);
    SetEvent((HANDLE)Overlapped->Pointer);
}

START_TEST(WorkItemLoaderLock)
{
    static const struct
    {
        PCSTR Name;
        ULONG Flags;
    } Items[] =
    {
        { "io", WT_EXECUTEINIOTHREAD },
        { "persistent io", WT_EXECUTEINPERSISTENTIOTHREAD },
        { "default", WT_EXECUTEDEFAULT },
        { "long", WT_EXECUTELONGFUNCTION },
        { "long io", WT_EXECUTEINIOTHREAD | WT_EXECUTELONGFUNCTION },
        { "persistent", WT_EXECUTEINPERSISTENTTHREAD },
        { "default again", WT_EXECUTEDEFAULT },
    };
    WCHAR Directory[MAX_PATH], Path[MAX_PATH];
    HANDLE Events[ARRAYSIZE(Items)], Written, File;
    static OVERLAPPED Overlapped;
    ULONG_PTR Cookie = 0;
    NTSTATUS Status;
    ULONG i;
    BOOL Result;

    for (i = 0; i < ARRAYSIZE(Items); i++)
    {
        Events[i] = CreateEventW(NULL, TRUE, FALSE, NULL);
        ok(Events[i] != NULL, "CreateEventW failed, error %lu\n", GetLastError());
    }
    Written = CreateEventW(NULL, TRUE, FALSE, NULL);
    GetTempPathW(ARRAYSIZE(Directory), Directory);
    GetTempFileNameW(Directory, L"wil", 0, Path);
    File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFileW failed, error %lu\n", GetLastError());

    Status = LdrLockLoaderLock(0, NULL, &Cookie);
    ok(Status == STATUS_SUCCESS, "LdrLockLoaderLock gave %#lx\n", Status);
    for (i = 0; i < ARRAYSIZE(Items); i++)
    {
        Result = QueueUserWorkItem(WorkItem, Events[i], Items[i].Flags);
        ok(Result, "%s: QueueUserWorkItem failed, error %lu\n", Items[i].Name, GetLastError());
        if (!Result)
            SetEvent(Events[i]);
    }
    Result = BindIoCompletionCallback(File, Completion, 0);
    ok(Result, "BindIoCompletionCallback failed, error %lu\n", GetLastError());
    Status = LdrUnlockLoaderLock(0, Cookie);
    ok(Status == STATUS_SUCCESS, "LdrUnlockLoaderLock gave %#lx\n", Status);

    for (i = 0; i < ARRAYSIZE(Items); i++)
    {
        ok(WaitForSingleObject(Events[i], INFINITE) == WAIT_OBJECT_0, "%s: the item did not run\n", Items[i].Name);
        CloseHandle(Events[i]);
    }
    Overlapped.Pointer = Written;
    Result = WriteFile(File, "x", 1, NULL, &Overlapped) || GetLastError() == ERROR_IO_PENDING;
    ok(Result, "WriteFile failed, error %lu\n", GetLastError());
    if (Result)
        ok(WaitForSingleObject(Written, INFINITE) == WAIT_OBJECT_0, "the completion did not run\n");
    CloseHandle(File);
    CloseHandle(Written);
}
