/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Thread, process and desktop queries
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* FIXME: the argument shapes, results and last errors of this file stand in until measured */

#include "userp.h"

HDESK
APIENTRY
NtUserOpenThreadDesktop(
    _In_ DWORD ThreadId,
    _In_ DWORD Flags,
    _In_ BOOL Inherit,
    _In_ ACCESS_MASK DesiredAccess)
{
    PETHREAD Thread;
    PW32K_THREAD W32Thread;
    PW32K_DESKTOP Desktop = NULL;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();
    /* TODO: DF_ALLOWOTHERACCOUNTHOOK */
    UNREFERENCED_PARAMETER(Flags);

    Status = W32kLookupSessionThread(ThreadId, &Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    W32kEnterUserShared();
    W32Thread = PsGetThreadWin32Thread(Thread);
    if (W32Thread != NULL && W32Thread->Desktop != NULL)
    {
        Desktop = W32Thread->Desktop;
        ObReferenceObject(Desktop);
    }
    W32kLeaveUser();
    ObDereferenceObject(Thread);
    if (Desktop == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    Status = ObOpenObjectByPointer(Desktop, Inherit ? OBJ_INHERIT : 0, NULL, DesiredAccess, ExDesktopObjectType,
                                   ExGetPreviousMode(), &Handle);
    ObDereferenceObject(Desktop);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    return (HDESK)Handle;
}

BOOL
APIENTRY
NtUserThreadMessageQueueAttached(
    _In_ DWORD ThreadId)
{
    PETHREAD Thread;
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    NTSTATUS Status;
    BOOL Attached = FALSE;

    PAGED_CODE();

    Status = W32kLookupSessionThread(ThreadId, &Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    W32Thread = PsGetThreadWin32Thread(Thread);
    if (W32Thread != NULL && W32Thread->FullState != NULL)
    {
        Input = W32kThreadInput(W32Thread);
        Attached = Input != NULL && Input->Threads > 1;
    }
    W32kLeaveUser();
    ObDereferenceObject(Thread);
    return Attached;
}

BOOL
APIENTRY
NtUserCheckProcessSession(
    _In_ DWORD ProcessId)
{
    PEPROCESS Process;
    NTSTATUS Status;
    BOOL Same;

    PAGED_CODE();

    Status = PsLookupProcessByProcessId(UlongToHandle(ProcessId), &Process);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Same = PsGetProcessSessionId(Process) == PsGetCurrentProcessSessionId();
    ObDereferenceObject(Process);
    return Same;
}
