/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Sends and receives on their way to the driver: waiting for the end, or leaving it to a completion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"
#include <pseh/pseh2.h>

/* With this bit in the event no packet goes to the completion port */
#define EVENT_WITHOUT_PACKET ((ULONG_PTR)1)

static DWORD
ReceivedFlags(
    _In_ NTSTATUS Status)
{
    switch (Status)
    {
        case STATUS_RECEIVE_PARTIAL:
            return MSG_PARTIAL;
        case STATUS_RECEIVE_EXPEDITED:
            return MSG_OOB;
        case STATUS_RECEIVE_PARTIAL_EXPEDITED:
            return MSG_PARTIAL | MSG_OOB;
        default:
            return 0;
    }
}

ULONG
MsafdTransferFlags(
    _In_ PSOCKET_INFORMATION Socket,
    _In_opt_ LPWSAOVERLAPPED Overlapped,
    _In_opt_ LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine)
{
    ULONG Flags = Socket->SharedData->NonBlocking ? AFD_IMMEDIATE : 0;

    if (Overlapped)
        Flags |= Routine ? AFD_OVERLAPPED | AFD_SKIP_FIO : AFD_OVERLAPPED;
    return Flags;
}

static VOID
NTAPI
CallCompletionRoutine(
    _In_ PVOID Context,
    _In_ PIO_STATUS_BLOCK Iosb,
    _In_ ULONG Reserved)
{
    LPWSAOVERLAPPED_COMPLETION_ROUTINE Routine = (LPWSAOVERLAPPED_COMPLETION_ROUTINE)Context;

    UNREFERENCED_PARAMETER(Reserved);
    Routine(TranslateNtStatusError(Iosb->Status), (DWORD)Iosb->Information, (LPWSAOVERLAPPED)Iosb, ReceivedFlags(Iosb->Status));
}

static NTSTATUS
CallTransfer(
    _In_ const MSAFD_TRANSFER *Transfer,
    _In_opt_ HANDLE Event,
    _In_opt_ PIO_APC_ROUTINE Routine,
    _In_opt_ PVOID Context,
    _Inout_ PIO_STATUS_BLOCK Iosb)
{
    return NtDeviceIoControlFile((HANDLE)Transfer->Socket->Handle, Event, Routine, Context, Iosb, Transfer->Code, Transfer->Request,
                                 Transfer->RequestLength, NULL, 0);
}

static INT
WaitForTransfer(
    _In_ const MSAFD_TRANSFER *Transfer,
    _Inout_ PIO_STATUS_BLOCK Iosb,
    _Out_ PNTSTATUS Status)
{
    MSAFD_CALL Call;
    INT Error = MsafdBeginCall(&Call);

    if (Error != NO_ERROR)
        return Error;
    *Status = CallTransfer(Transfer, Call.Event, NULL, NULL, Iosb);
    Call.Signaled = *Status != STATUS_PENDING;
    if (*Status == STATUS_PENDING)
        *Status = MsafdWaitForCompletion(Transfer->Socket, Call.Event, Iosb, Transfer->Timeout);
    MsafdEndCall(&Call);
    return NO_ERROR;
}

/* The driver has one status for a handle that is no socket and for one that is no event */
static BOOLEAN
IsBadEvent(
    _In_opt_ HANDLE Event)
{
    EVENT_BASIC_INFORMATION Information;

    return Event && !NT_SUCCESS(NtQueryEvent(Event, EventBasicInformation, &Information, sizeof(Information), NULL));
}

/* The handle of a socket without the overlapped attribute: the request has ended when the call returns, and no packet is made */
static INT
CompleteTransfer(
    _In_ const MSAFD_TRANSFER *Transfer,
    _In_opt_ HANDLE Event,
    _Out_ PNTSTATUS Status)
{
    PIO_STATUS_BLOCK Iosb = (PIO_STATUS_BLOCK)Transfer->Overlapped;
    BOOLEAN IsSignaled;
    MSAFD_CALL Call;
    INT Error;

    if (IsBadEvent(Event))
        return ERROR_INVALID_HANDLE;
    Error = MsafdBeginCall(&Call);
    if (Error != NO_ERROR)
        return Error;
    if (Event)
        NtResetEvent(Event, NULL);
    *Status = CallTransfer(Transfer, Call.Event, Transfer->Routine ? CallCompletionRoutine : NULL, (PVOID)Transfer->Routine, Iosb);
    Call.Signaled = *Status != STATUS_PENDING;
    IsSignaled = !NT_ERROR(*Status);
    if (*Status == STATUS_PENDING)
    {
        WaitForSingleObject(Call.Event, INFINITE);
        *Status = (NTSTATUS)Transfer->Overlapped->Internal;
    }
    MsafdEndCall(&Call);
    if (Event && IsSignaled)
        SetEvent(Event);
    return NO_ERROR;
}

/* The event of a call with a completion routine belongs to the application */
static INT
StartTransfer(
    _In_ const MSAFD_TRANSFER *Transfer,
    _Out_ PNTSTATUS Status)
{
    LPWSAOVERLAPPED Overlapped = Transfer->Overlapped;
    ULONG_PTR Event = 0;
    INT Error = NO_ERROR;

    _SEH2_TRY
    {
        if (!Transfer->Routine)
            Event = (ULONG_PTR)Overlapped->hEvent;
        Overlapped->Internal = STATUS_PENDING;
        Overlapped->InternalHigh = 0;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    if (Error != NO_ERROR)
        return Error;

    if (!(Transfer->Socket->SharedData->CreateFlags & WSA_FLAG_OVERLAPPED))
        return CompleteTransfer(Transfer, (HANDLE)(Event & ~EVENT_WITHOUT_PACKET), Status);
    if (Transfer->Routine)
    {
        *Status = CallTransfer(Transfer, NULL, CallCompletionRoutine, (PVOID)Transfer->Routine, (PIO_STATUS_BLOCK)Overlapped);
        return NO_ERROR;
    }
    *Status = CallTransfer(Transfer, (HANDLE)(Event & ~EVENT_WITHOUT_PACKET), NULL, Event & EVENT_WITHOUT_PACKET ? NULL : Overlapped,
                           (PIO_STATUS_BLOCK)Overlapped);
    if ((*Status == STATUS_INVALID_HANDLE || *Status == STATUS_OBJECT_TYPE_MISMATCH)
        && IsBadEvent((HANDLE)(Event & ~EVENT_WITHOUT_PACKET)))
        return ERROR_INVALID_HANDLE;
    return NO_ERROR;
}

/* The data has moved: what cannot be stored is an error of a call that waits, the others have their completion */
static INT
StoreResult(
    _In_ const MSAFD_TRANSFER *Transfer,
    _In_ const IO_STATUS_BLOCK *Iosb,
    _In_ NTSTATUS Status,
    _In_ INT Error)
{
    INT Result = Error;

    _SEH2_TRY
    {
        if (Transfer->Flags)
            *Transfer->Flags = ReceivedFlags(Status);
        if (Error == NO_ERROR || (Status == STATUS_BUFFER_OVERFLOW && !Transfer->Overlapped))
        {
            if (Transfer->Bytes)
                *Transfer->Bytes = (DWORD)Iosb->Information;
            else if (!Transfer->Overlapped)
                Result = WSAEFAULT;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        if (!Transfer->Overlapped)
            Result = WSAEFAULT;
        else if (Error == NO_ERROR)
            Result = WSA_IO_PENDING;
    }
    _SEH2_END;
    return Result;
}

INT
MsafdTransfer(
    _Inout_ PMSAFD_TRANSFER Transfer)
{
    IO_STATUS_BLOCK Iosb = { { STATUS_PENDING } };
    NTSTATUS Status = STATUS_PENDING;
    INT Error;

    Error = Transfer->Overlapped ? StartTransfer(Transfer, &Status) : WaitForTransfer(Transfer, &Iosb, &Status);
    if (Error != NO_ERROR)
        return Error;

    /* A warning has a completion like a success */
    Error = Transfer->Overlapped && NT_WARNING(Status) ? WSA_IO_PENDING : TranslateNtStatusError(Status);
    Transfer->Moved = Error == NO_ERROR && !Transfer->Overlapped ? Iosb.Information : 0;
    return StoreResult(Transfer, Transfer->Overlapped ? (PIO_STATUS_BLOCK)Transfer->Overlapped : &Iosb, Status, Error);
}

BOOL
WSPAPI
WSPGetOverlappedResult(
    SOCKET Handle,
    LPWSAOVERLAPPED Overlapped,
    LPDWORD Bytes,
    BOOL Wait,
    LPDWORD Flags,
    LPINT lpErrno)
{
    INT Error = NO_ERROR;
    NTSTATUS Status;
    DWORD Moved;

    _SEH2_TRY
    {
        if (!GetOverlappedResult((HANDLE)Handle, Overlapped, &Moved, Wait))
            Error = !Wait && GetLastError() == ERROR_IO_INCOMPLETE ? WSA_IO_INCOMPLETE
                                                                  : MsafdCompletionError((NTSTATUS)Overlapped->Internal);
        if (Error != WSA_IO_INCOMPLETE)
        {
            Status = (NTSTATUS)Overlapped->Internal;
            *Bytes = (DWORD)Overlapped->InternalHigh;
            if (Error == NO_ERROR)
                *Flags = ReceivedFlags(Status);
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return MsafdReturn(Error, lpErrno) == NO_ERROR;
}
