/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An open that waits for an oplock break ends when it is cancelled or its thread is terminated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <winioctl.h>
#include <ndk/iofuncs.h>

#ifndef FSCTL_REQUEST_BATCH_OPLOCK
#define FSCTL_REQUEST_BATCH_OPLOCK CTL_CODE(FILE_DEVICE_FILE_SYSTEM, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

#define UNTOUCHED 0x5A5A5A5A

/* only a test that fails waits this long */
#define WAIT_LIMIT 120000

typedef enum _ENDING
{
    EndByCancel,
    EndByTermination,
    EndByHolder
} ENDING;

typedef struct _OPENER
{
    PCWSTR Path;
    HANDLE File;
    DWORD Error;
} OPENER, *POPENER;

static
DWORD
WINAPI
OpenerThread(
    _In_ PVOID Parameter)
{
    POPENER Opener = Parameter;

    Opener->File = CreateFileW(Opener->Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, 0, NULL);
    Opener->Error = Opener->File == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    return 0;
}

static
HANDLE
HoldFile(
    _In_ PCWSTR Path,
    _Out_ LPOVERLAPPED Overlapped)
{
    HANDLE Holder;
    DWORD Count;

    ZeroMemory(Overlapped, sizeof(*Overlapped));
    Overlapped->hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Overlapped->hEvent != NULL, "CreateEventW failed with %lu\n", GetLastError());
    if (Overlapped->hEvent == NULL)
        return INVALID_HANDLE_VALUE;

    Holder = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, CREATE_ALWAYS, FILE_FLAG_OVERLAPPED, NULL);
    ok(Holder != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Holder != INVALID_HANDLE_VALUE &&
        !DeviceIoControl(Holder, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, &Count, Overlapped) &&
        GetLastError() == ERROR_IO_PENDING)
    {
        return Holder;
    }

    ok(FALSE, "The oplock was not granted, error %lu\n", GetLastError());
    if (Holder != INVALID_HANDLE_VALUE)
        CloseHandle(Holder);
    CloseHandle(Overlapped->hEvent);
    return INVALID_HANDLE_VALUE;
}

/* The opener runs above the test on the same processor: once the holder is told of the break and the test goes on,
 * the opener waits, and whatever ends its wait has ended it before the test closes the holder */
static
BOOL
TestEnding(
    _In_ PCWSTR Path,
    _In_ ENDING Ending)
{
    IO_STATUS_BLOCK IoStatus;
    OVERLAPPED Overlapped;
    static OPENER Opener;
    HANDLE Holder, Thread, File, Events[2];
    NTSTATUS Status;
    DWORD ExitCode, Result;
    BOOL Resumed;
    DWORD Expected = Ending == EndByCancel ? ERROR_OPERATION_ABORTED : Ending == EndByHolder ? ERROR_SUCCESS : UNTOUCHED;

    Holder = HoldFile(Path, &Overlapped);
    if (Holder == INVALID_HANDLE_VALUE)
        return TRUE;

    Opener.Path = Path;
    Opener.File = INVALID_HANDLE_VALUE;
    Opener.Error = UNTOUCHED;
    Thread = CreateThread(NULL, 0, OpenerThread, &Opener, CREATE_SUSPENDED, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (Thread != NULL)
    {
        ok(SetThreadAffinityMask(Thread, 1) != 0, "SetThreadAffinityMask failed with %lu\n", GetLastError());
        ok(SetThreadPriority(Thread, THREAD_PRIORITY_TIME_CRITICAL), "SetThreadPriority failed with %lu\n", GetLastError());
        Resumed = ResumeThread(Thread) == 1;
        ok(Resumed, "ResumeThread failed with %lu\n", GetLastError());
        if (!Resumed)
            TerminateThread(Thread, 0x4321);
        Events[0] = Overlapped.hEvent;
        Events[1] = Thread;
        Result = WaitForMultipleObjects(ARRAYSIZE(Events), Events, FALSE, WAIT_LIMIT);
        ok(Result == WAIT_OBJECT_0, "The holder was not told of the break: %lu, error %lu\n", Result, GetLastError());

        if (Result == WAIT_OBJECT_0 && Ending == EndByCancel)
        {
            ok(CancelSynchronousIo(Thread), "CancelSynchronousIo failed with %lu\n", GetLastError());
        }
        else if (Result == WAIT_OBJECT_0 && Ending == EndByTermination)
        {
            ok(TerminateThread(Thread, 0x4321), "TerminateThread failed with %lu\n", GetLastError());
        }
        else if (Result == WAIT_OBJECT_0)
        {
            Status = NtCancelSynchronousIoFile(Thread, &IoStatus, &IoStatus);
            ok(Status == STATUS_NOT_FOUND, "Cancelling another request returned 0x%lx\n", Status);
        }
    }

    CloseHandle(Holder);
    CloseHandle(Overlapped.hEvent);

    if (Thread != NULL)
    {
        Result = WaitForSingleObject(Thread, WAIT_LIMIT);
        ok(Result == WAIT_OBJECT_0, "Ending %d: the thread does not end: %lu, error %lu\n", Ending, Result, GetLastError());
        if (Result != WAIT_OBJECT_0)
        {
            CloseHandle(Thread);
            return FALSE;
        }
        ok(GetExitCodeThread(Thread, &ExitCode) && ExitCode == (Ending == EndByTermination ? 0x4321 : 0),
           "The exit code is 0x%lx\n", ExitCode);
        CloseHandle(Thread);
        ok(Opener.Error == Expected, "Ending %d: the open ended with %lu instead of %lu\n", Ending, Opener.Error, Expected);
        if (Opener.File != INVALID_HANDLE_VALUE)
            CloseHandle(Opener.File);
    }

    File = CreateFileW(Path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Ending %d: the file is still open, error %lu\n", Ending, GetLastError());
    if (File != INVALID_HANDLE_VALUE)
        CloseHandle(File);
    return TRUE;
}

START_TEST(CancelWaitingOpen)
{
    static WCHAR Path[MAX_PATH];
    WCHAR TempPath[MAX_PATH];
    DWORD_PTR Affinity;

    if (!GetTempPathW(ARRAYSIZE(TempPath), TempPath) || !GetTempFileNameW(TempPath, L"cwo", 0, Path))
    {
        skip("There is no temporary file, error %lu\n", GetLastError());
        return;
    }

    Affinity = SetThreadAffinityMask(GetCurrentThread(), 1);
    ok(Affinity != 0, "SetThreadAffinityMask failed with %lu\n", GetLastError());

    SetLastError(ERROR_SUCCESS);
    ok(!CancelSynchronousIo(GetCurrentThread()) && GetLastError() == ERROR_NOT_FOUND,
       "Cancelling without a request ended with %lu\n", GetLastError());

    if (!TestEnding(Path, EndByHolder) || !TestEnding(Path, EndByCancel) || !TestEnding(Path, EndByTermination))
        skip("A thread that does not end keeps the file\n");

    if (Affinity != 0)
        SetThreadAffinityMask(GetCurrentThread(), Affinity);
    DeleteFileW(Path);
}
