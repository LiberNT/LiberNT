/*
 * PROJECT:     LiberNT Winsock service provider
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Requests to the socket driver and to the protocol helper, and the event each thread waits on
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "provider.h"
#include <pseh/pseh2.h>

typedef struct _THREAD_EVENT
{
    HANDLE Event;
    BOOLEAN Busy;
} THREAD_EVENT, *PTHREAD_EVENT;

static DWORD ThreadEventSlot = FLS_OUT_OF_INDEXES;

static VOID
WINAPI
FreeThreadEvent(
    _In_ PVOID Value)
{
    PTHREAD_EVENT Entry = Value;

    if (!Entry)
        return;
    if (Entry->Event)
        NtClose(Entry->Event);
    HeapFree(GlobalHeap, 0, Entry);
}

VOID
MsafdInitializeEvents(VOID)
{
    ThreadEventSlot = FlsAlloc(FreeThreadEvent);
}

VOID
MsafdUninitializeEvents(VOID)
{
    if (ThreadEventSlot != FLS_OUT_OF_INDEXES)
        FlsFree(ThreadEventSlot);
    ThreadEventSlot = FLS_OUT_OF_INDEXES;
}

static PTHREAD_EVENT
GetThreadEvent(VOID)
{
    PTHREAD_EVENT Entry;

    if (ThreadEventSlot == FLS_OUT_OF_INDEXES)
        return NULL;
    Entry = FlsGetValue(ThreadEventSlot);
    if (Entry)
        return Entry;

    Entry = HeapAlloc(GlobalHeap, HEAP_ZERO_MEMORY, sizeof(*Entry));
    if (!Entry)
        return NULL;
    if (!NT_SUCCESS(NtCreateEvent(&Entry->Event, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE)))
    {
        HeapFree(GlobalHeap, 0, Entry);
        return NULL;
    }
    if (!FlsSetValue(ThreadEventSlot, Entry))
    {
        FreeThreadEvent(Entry);
        return NULL;
    }
    return Entry;
}

/* A completion routine that runs during a wait may call the provider again: it gets an event of its own */
NTSTATUS
MsafdAcquireEvent(
    _Out_ PHANDLE Event,
    _Out_ PBOOLEAN Shared)
{
    PTHREAD_EVENT Entry = GetThreadEvent();

    *Shared = Entry && !Entry->Busy;
    if (!*Shared)
        return NtCreateEvent(Event, EVENT_ALL_ACCESS, NULL, SynchronizationEvent, FALSE);

    Entry->Busy = TRUE;
    *Event = Entry->Event;
    return STATUS_SUCCESS;
}

VOID
MsafdReleaseEvent(
    _In_ HANDLE Event,
    _In_ BOOLEAN Shared,
    _In_ BOOLEAN Reset)
{
    PTHREAD_EVENT Entry;

    if (!Shared)
    {
        NtClose(Event);
        return;
    }
    if (Reset)
        NtResetEvent(Event, NULL);
    Entry = FlsGetValue(ThreadEventSlot);
    if (Entry)
        Entry->Busy = FALSE;
}

INT
MsafdBeginCall(
    _Out_ PMSAFD_CALL Call)
{
    Call->Signaled = FALSE;
    Call->NoAlerts = FALSE;
    return NT_SUCCESS(MsafdAcquireEvent(&Call->Event, &Call->Shared)) ? NO_ERROR : WSAENOBUFS;
}

VOID
MsafdEndCall(
    _In_ PMSAFD_CALL Call)
{
    MsafdReleaseEvent(Call->Event, Call->Shared, Call->Signaled);
}

VOID
MsafdWaitForAlert(
    _In_ HANDLE hObject)
{
    while (WaitForSingleObjectEx(hObject, INFINITE, TRUE) == WAIT_IO_COMPLETION);
}

NTSTATUS
MsafdWaitForCompletion(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ HANDLE hObject,
    _In_ PIO_STATUS_BLOCK IoStatusBlock,
    _In_ DWORD Timeout)
{
    IO_STATUS_BLOCK CancelStatus;
    ULONGLONG Now, Deadline;
    DWORD Result;

    /* Without the overlapped attribute the driver ends the request itself */
    if (!(Socket->SharedData->CreateFlags & WSA_FLAG_OVERLAPPED) || !Timeout || Timeout == INFINITE)
    {
        MsafdWaitForAlert(hObject);
        return IoStatusBlock->Status;
    }

    Deadline = GetTickCount64() + Timeout;
    do
    {
        Now = GetTickCount64();
        Result = WaitForSingleObjectEx(hObject, Now < Deadline ? (DWORD)(Deadline - Now) : 0, TRUE);
    } while (Result == WAIT_IO_COMPLETION);
    if (Result != WAIT_TIMEOUT)
        return IoStatusBlock->Status;

    NtCancelIoFileEx((HANDLE)Socket->Handle, IoStatusBlock, &CancelStatus);
    MsafdWaitForAlert(hObject);
    return IoStatusBlock->Status == STATUS_CANCELLED ? STATUS_TIMEOUT : IoStatusBlock->Status;
}

NTSTATUS
MsafdCallDriver(
    _Inout_ PMSAFD_CALL Call,
    _In_ SOCKET Handle,
    _In_ ULONG Code,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK Iosb = { { STATUS_PENDING } };
    NTSTATUS Status;

    if (Call->Signaled)
        NtResetEvent(Call->Event, NULL);
    Status = NtDeviceIoControlFile((HANDLE)Handle, Call->Event, NULL, NULL, &Iosb, Code, Input, InputLength, Output, OutputLength);
    Call->Signaled = Status != STATUS_PENDING;
    if (Status == STATUS_PENDING)
    {
        if (Call->NoAlerts)
            WaitForSingleObject(Call->Event, INFINITE);
        else
            MsafdWaitForAlert(Call->Event);
        Status = Iosb.Status;
    }
    if (Information)
        *Information = Iosb.Information;
    return Status;
}

/* The program learns of the end through its structure. The lowest bit of the event keeps that away from a completion port */
NTSTATUS
MsafdStartOverlapped(
    _In_ SOCKET Handle,
    _Inout_ LPOVERLAPPED Overlapped,
    _In_ ULONG Code,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength)
{
    const ULONG_PTR Event = (ULONG_PTR)Overlapped->hEvent;

    Overlapped->Internal = STATUS_PENDING;
    Overlapped->InternalHigh = 0;
    return NtDeviceIoControlFile((HANDLE)Handle, (HANDLE)(Event & ~(ULONG_PTR)1), NULL, Event & 1 ? NULL : Overlapped,
                                 (PIO_STATUS_BLOCK)Overlapped, Code, Input, InputLength, Output, OutputLength);
}

/* Without an overlapped structure the call waits for the end */
NTSTATUS
MsafdStartOrWait(
    _In_ SOCKET Handle,
    _Inout_opt_ LPOVERLAPPED Overlapped,
    _In_ ULONG Code,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength)
{
    MSAFD_CALL Call;
    NTSTATUS Status;

    if (Overlapped)
        return MsafdStartOverlapped(Handle, Overlapped, Code, Input, InputLength, NULL, 0);
    if (MsafdBeginCall(&Call) != NO_ERROR)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = MsafdCallDriver(&Call, Handle, Code, Input, InputLength, NULL, 0, NULL);
    MsafdEndCall(&Call);
    return Status;
}

INT
MsafdGetInformation(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ ULONG Class,
    _Out_ PLARGE_INTEGER Value)
{
    AFD_INFO Info = { Class };
    NTSTATUS Status;

    Status = MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_GET_INFO, &Info, sizeof(Info), &Info, sizeof(Info), NULL);
    Value->QuadPart = Status == STATUS_SUCCESS ? Info.Information.LargeInteger.QuadPart : 0;
    return TranslateNtStatusError(Status);
}

INT
MsafdSetInformation(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket,
    _In_ ULONG Class,
    _In_ ULONG Value)
{
    AFD_INFO Info = { Class };

    Info.Information.Ulong = Value;
    return TranslateNtStatusError(MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_SET_INFO, &Info, sizeof(Info), NULL, 0, NULL));
}

/* The driver opens the transport objects again for each request; the socket keeps the last pair */
INT
MsafdRefreshTdiHandles(
    _Inout_ PMSAFD_CALL Call,
    _Inout_ PSOCKET_INFORMATION Socket)
{
    AFD_TDI_HANDLE_DATA Handles = { NULL, NULL };
    ULONG Flags = AFD_ADDRESS_HANDLE | AFD_CONNECTION_HANDLE;
    HANDLE Address, Connection;
    NTSTATUS Status;

    Status = MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_GET_TDI_HANDLES, &Flags, sizeof(Flags), &Handles, sizeof(Handles), NULL);
    if (!NT_SUCCESS(Status))
        return TranslateNtStatusError(Status);

    Address = InterlockedExchangePointer(&Socket->TdiAddressHandle, Handles.TdiAddressHandle);
    Connection = InterlockedExchangePointer(&Socket->TdiConnectionHandle, Handles.TdiConnectionHandle);
    if (Address)
        NtClose(Address);
    if (Connection)
        NtClose(Connection);
    return NO_ERROR;
}

/* The state that a process finds when it gets this socket by its handle */
INT
MsafdStoreContext(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket)
{
    SOCKET_CONTEXT Context;

    RtlZeroMemory(&Context, sizeof(Context));
    Context.SharedData = *Socket->SharedData;
    Context.SharedData.ContextUpdatePending = FALSE;
    Context.LocalAddress = Socket->SharedData->WSLocalAddress;
    Context.RemoteAddress = Socket->SharedData->WSRemoteAddress;
    return TranslateNtStatusError(MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_SET_CONTEXT, &Context, sizeof(Context), NULL, 0,
                                                  NULL));
}

/* The driver knows the end of a nonblocking connect before the work item that waits for it */
BOOLEAN
MsafdDriverConnected(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket)
{
    SOCK_SHARED_INFO Shared;

    if (Socket->SharedData->State == SocketConnected)
        return TRUE;
    return MsafdCallDriver(Call, Socket->Handle, IOCTL_AFD_GET_CONTEXT, NULL, 0, &Shared, sizeof(Shared), NULL) == STATUS_SUCCESS
           && Shared.State == SocketConnected;
}

BOOLEAN
MsafdProgramConnected(
    _Inout_ PMSAFD_CALL Call,
    _In_ PSOCKET_INFORMATION Socket)
{
    if (Socket->SharedData->State == SocketConnected)
        return TRUE;
    return !Socket->SharedData->ContextUpdatePending && MsafdDriverConnected(Call, Socket);
}

INT
MsafdNotifyHelper(
    _In_ PSOCKET_INFORMATION Socket,
    _In_ DWORD Event)
{
    if (!(Socket->HelperEvents & Event) || !Socket->HelperContext)
        return NO_ERROR;
    return Socket->HelperData->WSHNotify(Socket->HelperContext, Socket->Handle, Socket->TdiAddressHandle, Socket->TdiConnectionHandle,
                                         Event);
}

/* One side of the copy belongs to the application */
INT
MsafdCopy(
    _Out_writes_bytes_(Length) PVOID Target,
    _In_reads_bytes_(Length) const VOID *Source,
    _In_ SIZE_T Length)
{
    INT Error = NO_ERROR;

    _SEH2_TRY
    {
        RtlCopyMemory(Target, Source, Length);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Error = WSAEFAULT;
    }
    _SEH2_END;
    return Error;
}

INT
MsafdReturn(
    _In_ INT Error,
    _Out_opt_ LPINT ErrorPointer)
{
    if (ErrorPointer)
        *ErrorPointer = Error;
    return Error == NO_ERROR ? NO_ERROR : SOCKET_ERROR;
}
