/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Synchronous and overlapped byte-range locks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

C_ASSERT(FIELD_OFFSET(OVERLAPPED, Internal) == FIELD_OFFSET(IO_STATUS_BLOCK, Status));
C_ASSERT(FIELD_OFFSET(OVERLAPPED, InternalHigh) == FIELD_OFFSET(IO_STATUS_BLOCK, Information));
C_ASSERT(FIELD_OFFSET(OVERLAPPED, Offset) == sizeof(IO_STATUS_BLOCK));

static BOOL
BasepRangeResult(NTSTATUS Status)
{
    if (NT_SUCCESS(Status) && Status != STATUS_PENDING)
        return TRUE;

    BaseSetLastNTError(Status);
    return FALSE;
}

static LARGE_INTEGER
BasepRangeValue(DWORD Low, DWORD High)
{
    LARGE_INTEGER Value;

    Value.LowPart = Low;
    Value.HighPart = (LONG)High;
    return Value;
}

BOOL
WINAPI
LockFile(HANDLE File, DWORD OffsetLow, DWORD OffsetHigh, DWORD LengthLow, DWORD LengthHigh)
{
    LARGE_INTEGER Offset = BasepRangeValue(OffsetLow, OffsetHigh);
    LARGE_INTEGER Length = BasepRangeValue(LengthLow, LengthHigh);
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;
    HANDLE Event;

    /* A different operation can signal the same overlapped file handle. */
    Status = NtCreateEvent(&Event, SYNCHRONIZE | EVENT_MODIFY_STATE, NULL, SynchronizationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return BasepRangeResult(Status);

    Status = NtLockFile(File, Event, NULL, NULL, &Result, &Offset, &Length, 0, TRUE, TRUE);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(Event, FALSE, NULL);
        ASSERT(Status == STATUS_SUCCESS);
        if (Status == STATUS_SUCCESS)
            Status = Result.Status;
    }

    NtClose(Event);
    return BasepRangeResult(Status);
}

BOOL
WINAPI
LockFileEx(HANDLE File, DWORD Flags, DWORD Reserved, DWORD LengthLow, DWORD LengthHigh, LPOVERLAPPED Request)
{
    LARGE_INTEGER Offset, Length;
    PVOID Context;
    NTSTATUS Status;

    if (Reserved || !Request)
        return BasepRangeResult(STATUS_INVALID_PARAMETER);

    Offset = BasepRangeValue(Request->Offset, Request->OffsetHigh);
    Length = BasepRangeValue(LengthLow, LengthHigh);
    Context = ((ULONG_PTR)Request->hEvent & 1) ? NULL : Request;
    Request->Internal = STATUS_PENDING;
    Status = NtLockFile(File,
                        Request->hEvent,
                        NULL,
                        Context,
                        (PIO_STATUS_BLOCK)Request,
                        &Offset,
                        &Length,
                        0,
                        (Flags & LOCKFILE_FAIL_IMMEDIATELY) != 0,
                        (Flags & LOCKFILE_EXCLUSIVE_LOCK) != 0);
    return BasepRangeResult(Status);
}

BOOL
WINAPI
UnlockFile(HANDLE File, DWORD OffsetLow, DWORD OffsetHigh, DWORD LengthLow, DWORD LengthHigh)
{
    LARGE_INTEGER Offset = BasepRangeValue(OffsetLow, OffsetHigh);
    LARGE_INTEGER Length = BasepRangeValue(LengthLow, LengthHigh);
    IO_STATUS_BLOCK Result;

    return BasepRangeResult(NtUnlockFile(File, &Result, &Offset, &Length, 0));
}

BOOL
WINAPI
UnlockFileEx(HANDLE File, DWORD Reserved, DWORD LengthLow, DWORD LengthHigh, LPOVERLAPPED Request)
{
    LARGE_INTEGER Offset, Length;

    if (Reserved || !Request)
        return BasepRangeResult(STATUS_INVALID_PARAMETER);

    Offset = BasepRangeValue(Request->Offset, Request->OffsetHigh);
    Length = BasepRangeValue(LengthLow, LengthHigh);
    return BasepRangeResult(NtUnlockFile(File, (PIO_STATUS_BLOCK)Request, &Offset, &Length, 0));
}
