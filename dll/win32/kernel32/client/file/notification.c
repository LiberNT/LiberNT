/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Notification of changes below a directory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include "../../include/fileops.h"

#define NDEBUG
#include <debug.h>

/* Nobody reads what a change handle reports, the handle only becomes signaled */
static IO_STATUS_BLOCK UnusedStatus;
static FILE_NOTIFY_INFORMATION UnusedChanges[2];

static NTSTATUS
RequestSignal(
    _In_ HANDLE Directory,
    _In_ ULONG Filter,
    _In_ BOOLEAN WatchTree)
{
    return NtNotifyChangeDirectoryFile(Directory, NULL, NULL, NULL, &UnusedStatus, UnusedChanges,
                                       sizeof(UnusedChanges), Filter, WatchTree);
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstChangeNotificationW(
    _In_ LPCWSTR lpPathName,
    _In_ BOOL bWatchSubtree,
    _In_ DWORD dwNotifyFilter)
{
    OBJECT_ATTRIBUTES Attributes;
    UNICODE_STRING Name;
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;
    HANDLE Directory;

    if (!BasepGetNtPath(lpPathName, &Name, NULL))
        return INVALID_HANDLE_VALUE;

    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&Directory, FILE_LIST_DIRECTORY | SYNCHRONIZE, &Attributes, &Io, FILE_SHARE_ALL,
                        FILE_DIRECTORY_FILE | FILE_OPEN_FOR_BACKUP_INTENT);
    RtlFreeUnicodeString(&Name);
    if (NT_SUCCESS(Status))
    {
        Status = RequestSignal(Directory, dwNotifyFilter, bWatchSubtree != FALSE);
        if (NT_SUCCESS(Status))
            return Directory;
        NtClose(Directory);
    }
    BaseSetLastNTError(Status);
    return INVALID_HANDLE_VALUE;
}

/*
 * @implemented
 */
HANDLE
WINAPI
FindFirstChangeNotificationA(
    _In_ LPCSTR lpPathName,
    _In_ BOOL bWatchSubtree,
    _In_ DWORD dwNotifyFilter)
{
    UNICODE_STRING Name;
    HANDLE Directory;

    if (!Basep8BitStringToDynamicUnicodeString(&Name, lpPathName))
        return INVALID_HANDLE_VALUE;
    Directory = FindFirstChangeNotificationW(Name.Buffer, bWatchSubtree, dwNotifyFilter);
    RtlFreeUnicodeString(&Name);
    return Directory;
}

/*
 * @implemented
 */
BOOL
WINAPI
FindNextChangeNotification(
    _In_ HANDLE hChangeHandle)
{
    /* the filter and the tree flag of the first request stay in force, but the filter has to be a valid one */
    NTSTATUS Status = RequestSignal(hChangeHandle, FILE_NOTIFY_CHANGE_SECURITY, TRUE);

    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/*
 * @implemented
 */
BOOL
WINAPI
FindCloseChangeNotification(
    _In_ HANDLE hChangeHandle)
{
    return CloseHandle(hChangeHandle);
}

static VOID
CallRoutine(
    _In_ LPOVERLAPPED_COMPLETION_ROUTINE Routine,
    _In_ PIO_STATUS_BLOCK Io)
{
    DWORD Error = NT_SUCCESS(Io->Status) ? ERROR_SUCCESS : RtlNtStatusToDosError(Io->Status);

    Routine(Error, Error == ERROR_SUCCESS ? (DWORD)Io->Information : 0, CONTAINING_RECORD(Io, OVERLAPPED, Internal));
}

static VOID
NTAPI
CompletePlain(
    _In_ PVOID ApcContext,
    _In_ PIO_STATUS_BLOCK Io,
    _In_ ULONG Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);
    CallRoutine((LPOVERLAPPED_COMPLETION_ROUTINE)ApcContext, Io);
}

typedef struct _NOTIFICATION_CONTEXT
{
    PACTIVATION_CONTEXT ActivationContext;
    LPOVERLAPPED_COMPLETION_ROUTINE Routine;
} NOTIFICATION_CONTEXT, *PNOTIFICATION_CONTEXT;

static VOID
FreeContext(
    _In_opt_ PNOTIFICATION_CONTEXT Context)
{
    if (!Context)
        return;
    ASSERT(Context->ActivationContext != NULL);
    RtlReleaseActivationContext(Context->ActivationContext);
    RtlFreeHeap(RtlGetProcessHeap(), 0, Context);
}

/* No context is needed when the thread has no activation context */
static NTSTATUS
CaptureContext(
    _In_ LPOVERLAPPED_COMPLETION_ROUTINE Routine,
    _Outptr_result_maybenull_ PNOTIFICATION_CONTEXT *Captured)
{
    PACTIVATION_CONTEXT ActivationContext;
    PNOTIFICATION_CONTEXT Context;
    NTSTATUS Status = RtlGetActiveActivationContext(&ActivationContext);

    *Captured = NULL;
    if (!NT_SUCCESS(Status) || !ActivationContext)
        return Status;
    Context = RtlAllocateHeap(RtlGetProcessHeap(), 0, sizeof(*Context));
    if (!Context)
    {
        RtlReleaseActivationContext(ActivationContext);
        return STATUS_NO_MEMORY;
    }
    Context->ActivationContext = ActivationContext;
    Context->Routine = Routine;
    *Captured = Context;
    return STATUS_SUCCESS;
}

/* The routine runs in the activation context of the thread that asked for it */
static VOID
NTAPI
CompleteInContext(
    _In_ PVOID ApcContext,
    _In_ PIO_STATUS_BLOCK Io,
    _In_ ULONG Reserved)
{
    RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_EXTENDED Frame = { sizeof(Frame), 1 };
    PNOTIFICATION_CONTEXT Context = ApcContext;

    UNREFERENCED_PARAMETER(Reserved);
    RtlActivateActivationContextUnsafeFast(&Frame, Context->ActivationContext);
    _SEH2_TRY
    {
        CallRoutine(Context->Routine, Io);
    }
    _SEH2_FINALLY
    {
        RtlDeactivateActivationContextUnsafeFast(&Frame);
        FreeContext(Context);
    }
    _SEH2_END;
}

static NTSTATUS
WaitForChanges(
    _In_ HANDLE Directory,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length,
    _In_ BOOLEAN Subtree,
    _In_ ULONG Filter,
    _Out_opt_ PDWORD Returned)
{
    IO_STATUS_BLOCK Io;
    NTSTATUS Status;

    Status = NtNotifyChangeDirectoryFile(Directory, NULL, NULL, NULL, &Io, Buffer, Length, Filter, Subtree);
    if (Status == STATUS_PENDING)
    {
        Status = NtWaitForSingleObject(Directory, FALSE, NULL);
        if (NT_SUCCESS(Status))
            Status = Io.Status;
    }
    if (NT_SUCCESS(Status) && Returned)
        *Returned = (DWORD)Io.Information;
    return Status;
}

/*
 * @implemented
 */
BOOL
WINAPI
ReadDirectoryChangesW(
    _In_ HANDLE hDirectory,
    _Out_ LPVOID lpBuffer,
    _In_ DWORD nBufferLength,
    _In_ BOOL bWatchSubtree,
    _In_ DWORD dwNotifyFilter,
    _Out_opt_ LPDWORD lpBytesReturned,
    _Inout_opt_ LPOVERLAPPED lpOverlapped,
    _In_opt_ LPOVERLAPPED_COMPLETION_ROUTINE lpCompletionRoutine)
{
    PNOTIFICATION_CONTEXT Captured = NULL;
    PIO_APC_ROUTINE Routine = NULL;
    HANDLE Event = NULL;
    PVOID Context;
    NTSTATUS Status;

    if (!lpOverlapped)
        return BasepStatusResult(WaitForChanges(hDirectory, lpBuffer, nBufferLength, bWatchSubtree != FALSE, dwNotifyFilter,
                                                lpBytesReturned));

    if (!lpCompletionRoutine)
    {
        Event = lpOverlapped->hEvent;
        /* the low bit keeps the result from the completion port */
        Context = ((ULONG_PTR)Event & 1) ? NULL : lpOverlapped;
    }
    else
    {
        if (!BasepStatusResult(CaptureContext(lpCompletionRoutine, &Captured)))
            return FALSE;
        Routine = Captured ? CompleteInContext : CompletePlain;
        Context = Captured ? (PVOID)Captured : (PVOID)lpCompletionRoutine;
    }

    lpOverlapped->Internal = STATUS_PENDING;
    Status = NtNotifyChangeDirectoryFile(hDirectory, Event, Routine, Context, (PIO_STATUS_BLOCK)lpOverlapped, lpBuffer,
                                         nBufferLength, dwNotifyFilter, bWatchSubtree != FALSE);
    if (NT_ERROR(Status))
    {
        FreeContext(Captured);
        return BasepStatusResult(Status);
    }
    return TRUE;
}
