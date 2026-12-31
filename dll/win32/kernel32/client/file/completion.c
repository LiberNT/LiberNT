/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     I/O completion ports, notification settings and overlapped results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <debug.h>

C_ASSERT(sizeof(OVERLAPPED_ENTRY) == sizeof(FILE_IO_COMPLETION_INFORMATION));
C_ASSERT(FIELD_OFFSET(OVERLAPPED_ENTRY, lpCompletionKey) == FIELD_OFFSET(FILE_IO_COMPLETION_INFORMATION, KeyContext));
C_ASSERT(FIELD_OFFSET(OVERLAPPED_ENTRY, lpOverlapped) == FIELD_OFFSET(FILE_IO_COMPLETION_INFORMATION, ApcContext));
C_ASSERT(FIELD_OFFSET(OVERLAPPED_ENTRY, Internal) == FIELD_OFFSET(FILE_IO_COMPLETION_INFORMATION, IoStatusBlock.Status));
C_ASSERT(FIELD_OFFSET(OVERLAPPED_ENTRY, dwNumberOfBytesTransferred) ==
         FIELD_OFFSET(FILE_IO_COMPLETION_INFORMATION, IoStatusBlock.Information));

static BOOL
BasepCompletionResult(NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;

    BaseSetLastNTError(Status);
    return FALSE;
}

static BOOL
BasepDequeueResult(NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_SUCCESS:
            return TRUE;
        case STATUS_TIMEOUT:
            SetLastError(WAIT_TIMEOUT);
            break;
        case STATUS_USER_APC:
            SetLastError(WAIT_IO_COMPLETION);
            break;
        case STATUS_ABANDONED_WAIT_0:
            SetLastError(ERROR_ABANDONED_WAIT_0);
            break;
        default:
            BaseSetLastNTError(Status);
            break;
    }
    return FALSE;
}

HANDLE
WINAPI
CreateIoCompletionPort(HANDLE File, HANDLE Existing, ULONG_PTR Key, DWORD Concurrency)
{
    FILE_COMPLETION_INFORMATION Association;
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;
    HANDLE Port = Existing;

    if (!Existing)
    {
        Status = NtCreateIoCompletion(&Port, IO_COMPLETION_ALL_ACCESS, NULL, Concurrency);
        if (!BasepCompletionResult(Status))
            return NULL;
        ASSERT(Port != NULL);
        if (File == INVALID_HANDLE_VALUE)
            return Port;
    }
    else if (File == INVALID_HANDLE_VALUE)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Association.Port = Port;
    Association.Key = (PVOID)Key;
    Status = NtSetInformationFile(File, &Result, &Association, sizeof(Association), FileCompletionInformation);
    if (!NT_SUCCESS(Status))
    {
        if (!Existing)
            NtClose(Port);
        BaseSetLastNTError(Status);
        return NULL;
    }
    return Port;
}

BOOL
WINAPI
PostQueuedCompletionStatus(HANDLE Port, DWORD Bytes, ULONG_PTR Key, LPOVERLAPPED Request)
{
    return BasepCompletionResult(NtSetIoCompletion(Port, (PVOID)Key, Request, STATUS_SUCCESS, Bytes));
}

BOOL
WINAPI
GetQueuedCompletionStatus(HANDLE Port,
                          LPDWORD Bytes,
                          PULONG_PTR Key,
                          LPOVERLAPPED *Request,
                          DWORD Milliseconds)
{
    LARGE_INTEGER Timeout;
    IO_STATUS_BLOCK Result;
    PVOID PacketKey, Context;
    NTSTATUS Status;

    Status = NtRemoveIoCompletion(Port, &PacketKey, &Context, &Result, BaseFormatTimeOut(&Timeout, Milliseconds));
    if (!BasepDequeueResult(Status))
    {
        *Request = NULL;
        return FALSE;
    }

    *Request = Context;
    *Key = (ULONG_PTR)PacketKey;
    *Bytes = (DWORD)Result.Information;
    return BasepCompletionResult(Result.Status);
}

BOOL
WINAPI
GetQueuedCompletionStatusEx(HANDLE Port,
                            LPOVERLAPPED_ENTRY Entries,
                            ULONG Capacity,
                            PULONG Removed,
                            DWORD Milliseconds,
                            BOOL Alertable)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    if (!Capacity)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Status = NtRemoveIoCompletionEx(Port,
                                    (PFILE_IO_COMPLETION_INFORMATION)Entries,
                                    Capacity,
                                    Removed,
                                    BaseFormatTimeOut(&Timeout, Milliseconds),
                                    Alertable != FALSE);
    return BasepDequeueResult(Status);
}

BOOL
WINAPI
GetOverlappedResult(HANDLE File, LPOVERLAPPED Request, LPDWORD Bytes, BOOL Wait)
{
    NTSTATUS Status;
    HANDLE Object;

    Status = (NTSTATUS)ReadULongPtrAcquire(&Request->Internal);
    if (Status == STATUS_PENDING)
    {
        if (!Wait)
        {
            SetLastError(ERROR_IO_INCOMPLETE);
            return FALSE;
        }
        Object = Request->hEvent ? Request->hEvent : File;
        if (WaitForSingleObject(Object, INFINITE) != WAIT_OBJECT_0)
            return FALSE;
        Status = (NTSTATUS)ReadULongPtrAcquire(&Request->Internal);
    }

    *Bytes = (DWORD)Request->InternalHigh;
    BaseSetLastNTError(Status);
    return NT_SUCCESS(Status);
}

BOOL
WINAPI
BindIoCompletionCallback(HANDLE File, LPOVERLAPPED_COMPLETION_ROUTINE Callback, ULONG Flags)
{
    return BasepCompletionResult(RtlSetIoCompletionCallback(File, (PIO_APC_ROUTINE)Callback, Flags));
}

BOOL
WINAPI
SetFileCompletionNotificationModes(HANDLE File, UCHAR Modes)
{
    FILE_IO_COMPLETION_NOTIFICATION_INFORMATION Settings;
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;

    if (!Modes)
        return TRUE;
    if (Modes & ~(FILE_SKIP_COMPLETION_PORT_ON_SUCCESS | FILE_SKIP_SET_EVENT_ON_HANDLE))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    Settings.Flags = Modes;
    Status = NtSetInformationFile(File, &Result, &Settings, sizeof(Settings), FileIoCompletionNotificationInformation);
    return BasepCompletionResult(Status);
}

BOOL
WINAPI
SetFileIoOverlappedRange(HANDLE File, PUCHAR Start, ULONG Length)
{
    FILE_IOSTATUSBLOCK_RANGE_INFORMATION Range;
    IO_STATUS_BLOCK Result;
    NTSTATUS Status;

    Range.IoStatusBlockRange = Start;
    Range.Length = Length;
    Status = NtSetInformationFile(File, &Result, &Range, sizeof(Range), FileIoStatusBlockRangeInformation);
    return BasepCompletionResult(Status);
}
