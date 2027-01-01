/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     User Interface Privilege Isolation: integrity levels and the process and window message filters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_UIPI_FILTER 'fM3W'
#define W32K_UIPI_FILTER_GROWTH 8

struct _W32K_UIPI_FILTER
{
    ULONG Count;
    ULONG Capacity;
    UINT Messages[ANYSIZE_ARRAY];
};

/* The mandatory label of the process's primary token */
ULONG
W32kQueryProcessIntegrity(
    _In_ PEPROCESS Process)
{
    PTOKEN_GROUPS Groups = NULL;
    PACCESS_TOKEN Token;
    ULONG Integrity = SECURITY_MANDATORY_UNTRUSTED_RID;
    ULONG Index;
    PSID Sid;
    UCHAR Count;
    NTSTATUS Status;

    PAGED_CODE();

    Token = PsReferencePrimaryToken(Process);
    if (Token == NULL)
        return Integrity;
    Status = SeQueryInformationToken(Token, TokenGroups, (PVOID *)&Groups);
    PsDereferencePrimaryToken(Token);
    if (!NT_SUCCESS(Status))
        return Integrity;
    ASSERT(Groups != NULL);
    for (Index = 0; Index < Groups->GroupCount; Index++)
    {
        if ((Groups->Groups[Index].Attributes & SE_GROUP_INTEGRITY) == 0)
            continue;
        Sid = Groups->Groups[Index].Sid;
        ASSERT(Sid != NULL);
        if (RtlValidSid(Sid))
        {
            Count = *RtlSubAuthorityCountSid(Sid);
            if (Count != 0)
                Integrity = *RtlSubAuthoritySid(Sid, Count - 1);
        }
        break;
    }
    ExFreePool(Groups);
    return Integrity;
}

static
BOOLEAN
W32kFilterContains(
    _In_opt_ PW32K_UIPI_FILTER Filter,
    _In_ UINT Message)
{
    ULONG Index;

    if (Filter == NULL)
        return FALSE;
    ASSERT(Filter->Count <= Filter->Capacity);
    for (Index = 0; Index < Filter->Count; Index++)
    {
        if (Filter->Messages[Index] == Message)
            return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kFilterAdd(
    _Inout_ PW32K_UIPI_FILTER *Filter,
    _In_ UINT Message)
{
    PW32K_UIPI_FILTER Old = *Filter;
    PW32K_UIPI_FILTER New;
    ULONG Capacity;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kFilterContains(Old, Message))
        return TRUE;
    if (Old == NULL || Old->Count == Old->Capacity)
    {
        Capacity = (Old != NULL ? Old->Capacity : 0) + W32K_UIPI_FILTER_GROWTH;
        New = ExAllocatePoolWithTag(PagedPool, FIELD_OFFSET(W32K_UIPI_FILTER, Messages) + Capacity * sizeof(UINT), W32K_TAG_UIPI_FILTER);
        if (New == NULL)
            return FALSE;
        New->Count = 0;
        New->Capacity = Capacity;
        if (Old != NULL)
        {
            RtlCopyMemory(New->Messages, Old->Messages, Old->Count * sizeof(UINT));
            New->Count = Old->Count;
            ExFreePoolWithTag(Old, W32K_TAG_UIPI_FILTER);
        }
        *Filter = New;
    }
    ASSERT((*Filter)->Count < (*Filter)->Capacity);
    (*Filter)->Messages[(*Filter)->Count++] = Message;
    return TRUE;
}

static
VOID
W32kFilterRemove(
    _In_opt_ PW32K_UIPI_FILTER Filter,
    _In_ UINT Message)
{
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    if (Filter == NULL)
        return;
    for (Index = 0; Index < Filter->Count; Index++)
    {
        if (Filter->Messages[Index] == Message)
        {
            Filter->Messages[Index] = Filter->Messages[--Filter->Count];
            return;
        }
    }
}

VOID
W32kFreeUipiFilter(
    _Inout_ PW32K_UIPI_FILTER *Filter)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (*Filter != NULL)
    {
        ExFreePoolWithTag(*Filter, W32K_TAG_UIPI_FILTER);
        *Filter = NULL;
    }
}

static
ULONG
W32kThreadIntegrity(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Thread->Process);

    if (FullProcess != NULL)
        return FullProcess->IntegrityLevel;
    return W32kQueryProcessIntegrity(W32Thread->Process->Process);
}

/*
 * A message from a process of lower integrity than the window's reaches it only through the process or window filter,
 * and a password field keeps its text from every other process.
 */
BOOLEAN
W32kMessageFilterAllows(
    _In_opt_ PW32K_THREAD Sender,
    _In_ PW32K_WINDOW Window,
    _In_ UINT Message)
{
    PW32K_FULL_PROCESS Receiver;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Sender == NULL || Window->Thread == NULL || Sender->Process == Window->Thread->Process)
        return TRUE;
    if ((Message == WM_GETTEXT || Message == EM_GETLINE || Message == EM_SETPASSWORDCHAR) &&
        W32kGuardsPassword(Window, Sender->Process))
        return FALSE;
    Receiver = W32kFullProcess(Window->Thread->Process);
    if (Receiver == NULL || W32kThreadIntegrity(Sender) >= Receiver->IntegrityLevel)
        return TRUE;
    /* FIXME: every message below WM_USER passes, not only the system messages that must */
    if (Message < WM_USER)
        return TRUE;
    return W32kFilterContains(Receiver->MessageFilter, Message) || W32kFilterContains(Window->MessageFilter, Message);
}

BOOLEAN
W32kIsLowerIntegrity(
    _In_ PW32K_THREAD W32Thread,
    _In_ PW32K_THREAD Other)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (W32Thread->Process == Other->Process)
        return FALSE;
    return W32kThreadIntegrity(W32Thread) < W32kThreadIntegrity(Other);
}

/* A message a lower integrity process posts to a thread reaches it only through the filter of the thread's process */
BOOLEAN
W32kThreadMessageFilterAllows(
    _In_opt_ PW32K_THREAD Sender,
    _In_ PW32K_THREAD Receiver,
    _In_ UINT Message)
{
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Sender == NULL || !W32kIsLowerIntegrity(Sender, Receiver))
        return TRUE;
    /* FIXME: every message below WM_USER passes, not only the system messages that must */
    if (Message < WM_USER)
        return TRUE;
    FullProcess = W32kFullProcess(Receiver->Process);
    return FullProcess != NULL && W32kFilterContains(FullProcess->MessageFilter, Message);
}

/* Input the current thread injects reaches a window of higher integrity only when its process has UI access */
BOOLEAN
W32kInjectedInputAllowed(
    _In_ PW32K_WINDOW Window)
{
    PW32K_THREAD Injector = W32kGetCurrentThread();

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Injector == NULL || Window->Thread == NULL || !W32kIsLowerIntegrity(Injector, Window->Thread))
        return TRUE;
    return W32kProcessHasUIAccess(Injector->Process->Process);
}

static
BOOLEAN
W32kMayChangeMessageFilter(
    _In_ PW32K_THREAD W32Thread)
{
    PW32K_FULL_PROCESS FullProcess = W32kFullProcess(W32Thread->Process);

    ASSERT(FullProcess != NULL);
    return FullProcess->IntegrityLevel > SECURITY_MANDATORY_LOW_RID;
}

BOOL
NTAPI
NtUserChangeWindowMessageFilter(
    _In_ UINT Message,
    _In_ DWORD Flag)
{
    PW32K_THREAD W32Thread;
    PW32K_FULL_PROCESS FullProcess;
    NTSTATUS Status;
    BOOL Result = FALSE;

    PAGED_CODE();

    if (Flag != MSGFLT_ADD && Flag != MSGFLT_REMOVE)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Status = (W32Thread != NULL) ? W32kEnsureThreadState(W32Thread) : STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (!W32kMayChangeMessageFilter(W32Thread))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    FullProcess = W32kFullProcess(W32Thread->Process);
    ASSERT(FullProcess != NULL);
    if (Message < WM_USER)
    {
        Result = TRUE;
    }
    else if (Flag == MSGFLT_ADD)
    {
        Result = W32kFilterAdd(&FullProcess->MessageFilter, Message);
        if (!Result)
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
    }
    else
    {
        W32kFilterRemove(FullProcess->MessageFilter, Message);
        Result = TRUE;
    }
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserChangeWindowMessageFilterEx(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ DWORD Action,
    _Inout_opt_ PCHANGEFILTERSTRUCT UserChange)
{
    PW32K_THREAD W32Thread;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_WINDOW Window;
    BOOLEAN Higher, Allowed;
    DWORD ExtStatus = MSGFLTINFO_NONE;
    DWORD Size = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOL Result = TRUE;

    PAGED_CODE();

    if (UserChange != NULL)
    {
        _SEH2_TRY
        {
            ProbeForWrite(UserChange, sizeof(*UserChange), sizeof(DWORD));
            Size = UserChange->cbSize;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
        if (Size != sizeof(*UserChange))
        {
            W32kSetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
    }
    if (Action != MSGFLT_RESET && Action != MSGFLT_ALLOW && Action != MSGFLT_DISALLOW)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Status = (W32Thread != NULL) ? W32kEnsureThreadState(W32Thread) : STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (!W32kMayChangeMessageFilter(W32Thread) || Window->Thread == NULL || Window->Thread->Process != W32Thread->Process)
    {
        /* FIXME: the last error for a window of another process stands in until measured */
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    FullProcess = W32kFullProcess(W32Thread->Process);
    ASSERT(FullProcess != NULL);

    /* FIXME: every message below WM_USER counts as allowed above the window, not only the system messages that must pass */
    Higher = Message < WM_USER || W32kFilterContains(FullProcess->MessageFilter, Message);
    Allowed = Message >= WM_USER && W32kFilterContains(Window->MessageFilter, Message);
    switch (Action)
    {
        case MSGFLT_ALLOW:
            if (Allowed)
                ExtStatus = MSGFLTINFO_ALREADYALLOWED_FORWND;
            else if (Message >= WM_USER)
                Result = W32kFilterAdd(&Window->MessageFilter, Message);
            break;
        case MSGFLT_DISALLOW:
            if (Higher)
                ExtStatus = MSGFLTINFO_ALLOWED_HIGHER;
            else if (!Allowed)
                ExtStatus = MSGFLTINFO_ALREADYDISALLOWED_FORWND;
            W32kFilterRemove(Window->MessageFilter, Message);
            break;
        default:
            ASSERT(Action == MSGFLT_RESET);
            W32kFreeUipiFilter(&Window->MessageFilter);
            break;
    }
    W32kLeaveUser();
    if (!Result)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    if (UserChange != NULL)
    {
        _SEH2_TRY
        {
            UserChange->ExtStatus = ExtStatus;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }
    return TRUE;
}

/* FIXME: the argument shape is not measured; a process reaches another of equal or lower integrity, or with UIAccess */
BOOL
APIENTRY
NtUserCheckAccessForIntegrityLevel(
    _In_ DWORD SourceProcessId,
    _In_ DWORD TargetProcessId,
    _Out_ PBOOL UserAllowed)
{
    PEPROCESS Source = NULL;
    PEPROCESS Target = NULL;
    NTSTATUS Status;
    BOOL Allowed;

    PAGED_CODE();

    Status = PsLookupProcessByProcessId(ULongToHandle(SourceProcessId), &Source);
    if (NT_SUCCESS(Status))
        Status = PsLookupProcessByProcessId(ULongToHandle(TargetProcessId), &Target);
    if (!NT_SUCCESS(Status))
    {
        if (Source != NULL)
            ObDereferenceObject(Source);
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Allowed = W32kQueryProcessIntegrity(Source) >= W32kQueryProcessIntegrity(Target) || W32kProcessHasUIAccess(Source);
    ObDereferenceObject(Target);
    ObDereferenceObject(Source);
    _SEH2_TRY
    {
        ProbeForWrite(UserAllowed, sizeof(*UserAllowed), sizeof(ULONG));
        *UserAllowed = Allowed;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    return TRUE;
}
