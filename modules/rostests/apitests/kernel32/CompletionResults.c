/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Completion modes, dequeue output and final overlapped status
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static VOID
CALLBACK
MarkApc(ULONG_PTR Context)
{
    *(PBOOL)Context = TRUE;
}

START_TEST(CompletionResults)
{
    const ULONG_PTR Key = ~(ULONG_PTR)0x1234;
    DWORD Bytes, Error;
    ULONG Count;
    ULONG_PTR Received;
    OVERLAPPED Request = {0};
    OVERLAPPED_ENTRY Entries[2];
    LPOVERLAPPED Pointer;
    BOOL Result, Called = FALSE;
    HANDLE Port;

    SetLastError(0x1234);
    Result = SetFileCompletionNotificationModes(INVALID_HANDLE_VALUE, 0);
    Error = GetLastError();
    ok_eq_bool(Result, TRUE);
    ok_eq_ulong(Error, 0x1234);
    Result = SetFileCompletionNotificationModes(INVALID_HANDLE_VALUE, 4);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, ERROR_INVALID_PARAMETER);

    Request.Internal = STATUS_PENDING;
    Request.InternalHigh = 73;
    Bytes = 42;
    Result = GetOverlappedResult(INVALID_HANDLE_VALUE, &Request, &Bytes, FALSE);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, ERROR_IO_INCOMPLETE);
    ok_eq_ulong(Bytes, 42);

    Request.Internal = (ULONG)STATUS_BUFFER_OVERFLOW;
    Result = GetOverlappedResult(INVALID_HANDLE_VALUE, &Request, &Bytes, FALSE);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, ERROR_MORE_DATA);
    ok_eq_ulong(Bytes, 73);

    Request.Internal = STATUS_SUCCESS;
    SetLastError(0x1234);
    Result = GetOverlappedResult(INVALID_HANDLE_VALUE, &Request, &Bytes, FALSE);
    Error = GetLastError();
    ok_eq_bool(Result, TRUE);
    ok_eq_ulong(Error, ERROR_SUCCESS);

    Port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    ok(Port != NULL, "Cannot create completion port\n");
    if (!Port)
        return;

    Bytes = 42;
    Received = 23;
    Pointer = &Request;
    Result = GetQueuedCompletionStatus(Port, &Bytes, &Received, &Pointer, 0);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, WAIT_TIMEOUT);
    ok_eq_pointer(Pointer, NULL);
    ok_eq_ulong(Bytes, 42);
    ok_eq_ulongptr(Received, 23);

    Count = 3;
    Result = GetQueuedCompletionStatusEx(Port, Entries, 0, &Count, 0, FALSE);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, ERROR_INVALID_PARAMETER);
    ok_eq_ulong(Count, 3);

    Result = GetQueuedCompletionStatusEx(Port, Entries, 2, &Count, 0, FALSE);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, WAIT_TIMEOUT);
    ok_eq_ulong(Count, 0);

    ok(QueueUserAPC(MarkApc, GetCurrentThread(), (ULONG_PTR)&Called), "APC queue failed\n");
    Count = 3;
    Result = GetQueuedCompletionStatusEx(Port, Entries, 2, &Count, 0, TRUE);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, WAIT_IO_COMPLETION);
    ok_eq_ulong(Count, 0);
    ok_eq_bool(Called, TRUE);

    ok(PostQueuedCompletionStatus(Port, 101, Key, &Request), "Cannot queue packet\n");
    ok(PostQueuedCompletionStatus(Port, 202, 7, NULL), "Cannot queue empty context\n");
    Result = GetQueuedCompletionStatusEx(Port, Entries, 2, &Count, 0, FALSE);
    ok_eq_bool(Result, TRUE);
    ok_eq_ulong(Count, 2);
    if (Result && Count == 2)
    {
        ok_eq_ulongptr(Entries[0].lpCompletionKey, Key);
        ok_eq_pointer(Entries[0].lpOverlapped, &Request);
        ok_eq_ulong(Entries[0].dwNumberOfBytesTransferred, 101);
        ok_eq_ulongptr(Entries[0].Internal, STATUS_SUCCESS);
        ok_eq_ulongptr(Entries[1].lpCompletionKey, 7);
        ok_eq_pointer(Entries[1].lpOverlapped, NULL);
        ok_eq_ulong(Entries[1].dwNumberOfBytesTransferred, 202);
    }
    CloseHandle(Port);
}
