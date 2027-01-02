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
    PW32K_THREAD W32Thread, Current;
    PW32K_INPUT_QUEUE Input;
    NTSTATUS Status;
    BOOL Attached;

    PAGED_CODE();

    Status = W32kLookupSessionThread(ThreadId, &Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* The thread shares the input of the calling thread */
    Attached = Thread == PsGetCurrentThread();
    W32kEnterUserShared();
    W32Thread = PsGetThreadWin32Thread(Thread);
    Current = W32kGetCurrentThread();
    if (!Attached && W32Thread != NULL && W32Thread->FullState != NULL && Current != NULL && Current->FullState != NULL)
    {
        Input = W32kThreadInput(W32Thread);
        Attached = Input != NULL && Input == W32kThreadInput(Current);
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

BOOL
APIENTRY
NtUserGetDesktopID(
    _In_ HDESK DesktopHandle,
    _Out_ PULONGLONG UserId)
{
    PW32K_DESKTOP Desktop;
    ULONGLONG Id;
    NTSTATUS Status;

    PAGED_CODE();

    Status = ObReferenceObjectByHandle(DesktopHandle, DESKTOP_READOBJECTS, ExDesktopObjectType, ExGetPreviousMode(),
                                       (PVOID *)&Desktop, NULL);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Id = Desktop->DesktopId;
    ObDereferenceObject(Desktop);
    _SEH2_TRY
    {
        ProbeForWrite(UserId, sizeof(*UserId), sizeof(ULONG));
        *UserId = Id;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

HDESK
APIENTRY
NtUserGetInputDesktop(VOID)
{
    PW32K_DESKTOP Desktop;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserShared();
    Desktop = W32kGetInputDesktop();
    if (Desktop != NULL)
        ObReferenceObject(Desktop);
    W32kLeaveUser();
    if (Desktop == NULL)
    {
        W32kSetLastError(ERROR_INVALID_FUNCTION);
        return NULL;
    }
    Status = ObOpenObjectByPointer(Desktop, 0, NULL, MAXIMUM_ALLOWED, ExDesktopObjectType, ExGetPreviousMode(),
                                   &Handle);
    ObDereferenceObject(Desktop);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    return (HDESK)Handle;
}
