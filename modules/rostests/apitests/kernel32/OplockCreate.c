/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test oplock break and concurrent-create completion semantics
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include "precomp.h"

#ifndef FSCTL_REQUEST_BATCH_OPLOCK
#define FSCTL_REQUEST_BATCH_OPLOCK 0x00090008
#endif
#ifndef ERROR_OPLOCK_GRANTED
#define ERROR_OPLOCK_GRANTED 654
#endif

#define OPLOCK_TIMEOUT_MS 10000

typedef struct _OPENER
{
    WCHAR Path[MAX_PATH];
    HANDLE Handle;
    HANDLE Thread;
    DWORD Error;
    volatile LONG Done;
    BOOL CompleteIfOplocked;
} OPENER;

static DWORD WINAPI
OpenProc(
    _In_ LPVOID Parameter)
{
    OPENER *Opener = Parameter;
    DWORD Flags = FILE_ATTRIBUTE_NORMAL;

    if (Opener->CompleteIfOplocked)
        Flags |= FILE_FLAG_OPEN_REPARSE_POINT;

    Opener->Handle = CreateFileW(Opener->Path,
                                 GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 NULL,
                                 OPEN_EXISTING,
                                 Flags,
                                 NULL);
    Opener->Error = Opener->Handle == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    InterlockedExchange(&Opener->Done, 1);
    return 0;
}

/*
 * A write open that conflicts with a held batch oplock must not fail or
 * produce garbage: on Windows 11 it blocks until the break is acknowledged
 * and then returns a valid, usable handle. The break notification itself is
 * delivered through the oplock FSCTL of the holder.
 */
START_TEST(OplockCreate)
{
    WCHAR TempPath[MAX_PATH];
    WCHAR Path[MAX_PATH];
    HANDLE Holder;
    OVERLAPPED Ovl;
    DWORD Length;
    DWORD Got;
    DWORD Error;
    OPENER Opener;
    DWORD Wait;
    BYTE Byte = 0x5f;
    BOOL Broke;

    Length = GetTempPathW(MAX_PATH, TempPath);
    if (Length == 0 || Length >= MAX_PATH)
    {
        skip("no temporary path\n");
        return;
    }
    swprintf(Path, MAX_PATH, L"%lsoplock%lu.bin", TempPath, GetCurrentProcessId());

    Holder = CreateFileW(Path,
                         GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL,
                         CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL,
                         NULL);
    ok(Holder != INVALID_HANDLE_VALUE, "create failed with %lu\n", GetLastError());
    if (Holder == INVALID_HANDLE_VALUE)
        return;

    /* request a batch oplock, overlapped so the break notification pends */
    ZeroMemory(&Ovl, sizeof(Ovl));
    Ovl.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Ovl.hEvent != NULL, "event creation failed\n");

    Error = ERROR_SUCCESS;
    if (!DeviceIoControl(Holder, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, &Got, &Ovl))
        Error = GetLastError();
    ok(Error == ERROR_IO_PENDING || Error == ERROR_OPLOCK_GRANTED || Error == ERROR_SUCCESS,
       "batch oplock request failed with %lu\n", Error);

    /* the conflicting open in a second thread must be blocked by the oplock */
    ZeroMemory(&Opener, sizeof(Opener));
    wcscpy(Opener.Path, Path);
    Opener.Thread = CreateThread(NULL, 0, OpenProc, &Opener, 0, NULL);
    ok(Opener.Thread != NULL, "opener thread failed with %lu\n", GetLastError());
    if (Opener.Thread == NULL)
        goto Cleanup;

    Wait = WaitForSingleObject(Opener.Thread, 500);
    ok(Wait == WAIT_TIMEOUT, "conflicting open did not block on the batch oplock\n");

    /* closing the holder acknowledges the break; the open must then complete */
    CloseHandle(Holder);
    Holder = INVALID_HANDLE_VALUE;

    Wait = WaitForSingleObject(Opener.Thread, OPLOCK_TIMEOUT_MS);
    ok(Wait == WAIT_OBJECT_0, "conflicting open did not complete after the holder closed\n");
    ok(Opener.Done == 1, "opener thread finished without reporting\n");
    ok(Opener.Handle != NULL && Opener.Handle != INVALID_HANDLE_VALUE,
       "conflicting open failed with %lu, expected a valid handle\n", Opener.Error);

    /* the resulting handle must be fully usable, not a shell */
    if (Opener.Handle != NULL && Opener.Handle != INVALID_HANDLE_VALUE)
    {
        ok(WriteFile(Opener.Handle, &Byte, 1, &Got, NULL) && Got == 1,
           "write through the conflicting handle failed with %lu\n", GetLastError());
        CloseHandle(Opener.Handle);
    }
    CloseHandle(Opener.Thread);

    /* fresh file, batch oplock again: the break notification must arrive on conflict */
    Holder = CreateFileW(Path,
                         GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL,
                         CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL,
                         NULL);
    ok(Holder != INVALID_HANDLE_VALUE, "recreate failed with %lu\n", GetLastError());
    if (Holder == INVALID_HANDLE_VALUE)
        goto Cleanup;

    ResetEvent(Ovl.hEvent);
    ZeroMemory(&Ovl, sizeof(Ovl));
    Ovl.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Error = ERROR_SUCCESS;
    if (!DeviceIoControl(Holder, FSCTL_REQUEST_BATCH_OPLOCK, NULL, 0, NULL, 0, &Got, &Ovl))
        Error = GetLastError();
    ok(Error == ERROR_IO_PENDING || Error == ERROR_OPLOCK_GRANTED || Error == ERROR_SUCCESS,
       "second batch oplock request failed with %lu\n", Error);

    ZeroMemory(&Opener, sizeof(Opener));
    wcscpy(Opener.Path, Path);
    Opener.Thread = CreateThread(NULL, 0, OpenProc, &Opener, 0, NULL);
    ok(Opener.Thread != NULL, "opener thread failed with %lu\n", GetLastError());

    /* the oplock break must be signalled to the holder */
    Broke = WaitForSingleObject(Ovl.hEvent, OPLOCK_TIMEOUT_MS) == WAIT_OBJECT_0;
    ok(Broke, "batch oplock break notification never completed\n");

    CloseHandle(Holder);
    Holder = INVALID_HANDLE_VALUE;
    WaitForSingleObject(Opener.Thread, OPLOCK_TIMEOUT_MS);
    ok(Opener.Handle != NULL && Opener.Handle != INVALID_HANDLE_VALUE,
       "second conflicting open failed with %lu, expected a valid handle\n", Opener.Error);
    if (Opener.Handle != NULL && Opener.Handle != INVALID_HANDLE_VALUE)
        CloseHandle(Opener.Handle);
    CloseHandle(Opener.Thread);

Cleanup:
    if (Holder != INVALID_HANDLE_VALUE)
        CloseHandle(Holder);
    if (Ovl.hEvent)
        CloseHandle(Ovl.hEvent);
    DeleteFileW(Path);
}
