/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Synchronous, overlapped and APC file transfers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

C_ASSERT(FIELD_OFFSET(OVERLAPPED, Internal) == FIELD_OFFSET(IO_STATUS_BLOCK, Status));
C_ASSERT(FIELD_OFFSET(OVERLAPPED, InternalHigh) == FIELD_OFFSET(IO_STATUS_BLOCK, Information));
C_ASSERT(FIELD_OFFSET(OVERLAPPED, Offset) == sizeof(IO_STATUS_BLOCK));

static LARGE_INTEGER
BasepTransferOffset(const OVERLAPPED *Request)
{
    LARGE_INTEGER Offset;

    Offset.LowPart = Request->Offset;
    Offset.HighPart = (LONG)Request->OffsetHigh;
    return Offset;
}

static PVOID
BasepTransferContext(LPOVERLAPPED Request)
{
    return ((ULONG_PTR)Request->hEvent & 1) ? NULL : Request;
}

static BOOL
BasepTransferResult(NTSTATUS Status)
{
    if (NT_SUCCESS(Status) && Status != STATUS_PENDING)
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

static BOOL
BasepTransfer(HANDLE File, PVOID Buffer, DWORD Size, PDWORD Count, LPOVERLAPPED Request, BOOL Write)
{
    IO_STATUS_BLOCK Local;
    PIO_STATUS_BLOCK Result = &Local;
    LARGE_INTEGER Offset;
    PLARGE_INTEGER Position = NULL;
    HANDLE Event = NULL;
    PVOID Context = NULL;
    NTSTATUS Status;

    if (Count)
        *Count = 0;
    File = TranslateStdHandle(File);

    if (Request)
    {
        Offset = BasepTransferOffset(Request);
        Position = &Offset;
        Event = Request->hEvent;
        Context = BasepTransferContext(Request);
        Result = (PIO_STATUS_BLOCK)Request;
        Request->Internal = STATUS_PENDING;
    }

    if (Write)
        Status = NtWriteFile(File, Event, NULL, Context, Result, Buffer, Size, Position, NULL);
    else
        Status = NtReadFile(File, Event, NULL, Context, Result, Buffer, Size, Position, NULL);

    if (!Request)
    {
        if (Status == STATUS_PENDING)
        {
            Status = NtWaitForSingleObject(File, FALSE, NULL);
            if (Status == STATUS_SUCCESS)
                Status = Local.Status;
        }
        if (!Write && Status == STATUS_END_OF_FILE)
            return TRUE;
    }

    /* A part of a message counts only without a request; GetOverlappedResult tells it otherwise */
    if (Count && Status != STATUS_PENDING && (NT_SUCCESS(Status) || (Status == STATUS_BUFFER_OVERFLOW && !Request)))
    {
        ASSERT(Result->Information <= Size);
        *Count = (DWORD)Result->Information;
    }
    return BasepTransferResult(Status);
}

BOOL
WINAPI
ReadFile(HANDLE File, PVOID Buffer, DWORD Size, PDWORD Count, LPOVERLAPPED Request)
{
    return BasepTransfer(File, Buffer, Size, Count, Request, FALSE);
}

BOOL
WINAPI
WriteFile(HANDLE File, LPCVOID Buffer, DWORD Size, PDWORD Count, LPOVERLAPPED Request)
{
    return BasepTransfer(File, (PVOID)Buffer, Size, Count, Request, TRUE);
}

VOID
NTAPI
ApcRoutine(PVOID Context, PIO_STATUS_BLOCK Result, ULONG Reserved)
{
    LPOVERLAPPED_COMPLETION_ROUTINE Complete = (LPOVERLAPPED_COMPLETION_ROUTINE)Context;
    NTSTATUS Status = Result->Status;
    DWORD Error = NT_SUCCESS(Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Status);
    DWORD Count = NT_ERROR(Status) ? 0 : (DWORD)Result->Information;

    UNREFERENCED_PARAMETER(Reserved);
    ASSERT(Complete != NULL);
    Complete(Error, Count, (LPOVERLAPPED)Result);
}

static BOOL
BasepTransferEx(HANDLE File,
                PVOID Buffer,
                DWORD Size,
                LPOVERLAPPED Request,
                LPOVERLAPPED_COMPLETION_ROUTINE Complete,
                BOOL Write)
{
    LARGE_INTEGER Offset;
    NTSTATUS Status;

    if (!Request || !Complete)
        return BasepTransferResult(STATUS_INVALID_PARAMETER);

    File = TranslateStdHandle(File);
    Offset = BasepTransferOffset(Request);

    /* With an APC, the kernel owns the first status write and hEvent belongs to the caller. */
    if (Write)
        Status = NtWriteFile(File, NULL, ApcRoutine, Complete, (PIO_STATUS_BLOCK)Request, Buffer, Size, &Offset, NULL);
    else
        Status = NtReadFile(File, NULL, ApcRoutine, Complete, (PIO_STATUS_BLOCK)Request, Buffer, Size, &Offset, NULL);

    if (!NT_SUCCESS(Status))
        BaseSetLastNTError(Status);
    return !NT_ERROR(Status);
}

BOOL
WINAPI
ReadFileEx(HANDLE File, PVOID Buffer, DWORD Size, LPOVERLAPPED Request, LPOVERLAPPED_COMPLETION_ROUTINE Complete)
{
    return BasepTransferEx(File, Buffer, Size, Request, Complete, FALSE);
}

BOOL
WINAPI
WriteFileEx(HANDLE File, LPCVOID Buffer, DWORD Size, LPOVERLAPPED Request, LPOVERLAPPED_COMPLETION_ROUTINE Complete)
{
    return BasepTransferEx(File, (PVOID)Buffer, Size, Request, Complete, TRUE);
}

static BOOL
BasepSegmentTransfer(HANDLE File,
                     FILE_SEGMENT_ELEMENT *Segments,
                     DWORD Size,
                     LPDWORD Reserved,
                     LPOVERLAPPED Request,
                     BOOL Write)
{
    LARGE_INTEGER Offset;
    NTSTATUS Status;
    PVOID Context;

    if (Reserved || !Request)
        return BasepTransferResult(STATUS_INVALID_PARAMETER);

    Offset = BasepTransferOffset(Request);
    Context = BasepTransferContext(Request);
    Request->Internal = STATUS_PENDING;
    if (Write)
    {
        Status = NtWriteFileGather(File,
                                   Request->hEvent,
                                   NULL,
                                   Context,
                                   (PIO_STATUS_BLOCK)Request,
                                   Segments,
                                   Size,
                                   &Offset,
                                   NULL);
    }
    else
    {
        Status = NtReadFileScatter(File,
                                   Request->hEvent,
                                   NULL,
                                   Context,
                                   (PIO_STATUS_BLOCK)Request,
                                   Segments,
                                   Size,
                                   &Offset,
                                   NULL);
    }

    return BasepTransferResult(Status);
}

BOOL
WINAPI
ReadFileScatter(HANDLE File, FILE_SEGMENT_ELEMENT *Segments, DWORD Size, LPDWORD Reserved, LPOVERLAPPED Request)
{
    return BasepSegmentTransfer(File, Segments, Size, Reserved, Request, FALSE);
}

BOOL
WINAPI
WriteFileGather(HANDLE File, FILE_SEGMENT_ELEMENT *Segments, DWORD Size, LPDWORD Reserved, LPOVERLAPPED Request)
{
    return BasepSegmentTransfer(File, Segments, Size, Reserved, Request, TRUE);
}
