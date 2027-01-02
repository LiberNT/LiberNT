/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shutdown block reasons of windows and the ghosting opt-out of processes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_TAG_BLOCK_REASON 'rB3W'
#define W32K_BLOCK_REASON_MAX_CHARS (UNICODE_STRING_MAX_CHARS - 1)

VOID
W32kShutdownBlockWindowGone(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->BlockReason != NULL)
    {
        ExFreePoolWithTag(Window->BlockReason, W32K_TAG_BLOCK_REASON);
        Window->BlockReason = NULL;
    }
}

static
NTSTATUS
W32kCaptureBlockReason(
    _In_ PCWSTR UserReason,
    _Outptr_ PWSTR *Reason)
{
    PWSTR Captured;
    SIZE_T Length = 0;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    *Reason = NULL;
    _SEH2_TRY
    {
        ProbeForRead(UserReason, sizeof(WCHAR), sizeof(WCHAR));
        while (Length < W32K_BLOCK_REASON_MAX_CHARS && UserReason[Length] != UNICODE_NULL)
            Length++;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Length <= W32K_BLOCK_REASON_MAX_CHARS);

    Captured = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), W32K_TAG_BLOCK_REASON);
    if (Captured == NULL)
        return STATUS_NO_MEMORY;
    _SEH2_TRY
    {
        ProbeForRead(UserReason, Length * sizeof(WCHAR), sizeof(WCHAR));
        RtlCopyMemory(Captured, UserReason, Length * sizeof(WCHAR));
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Captured, W32K_TAG_BLOCK_REASON);
        return Status;
    }
    Captured[Length] = UNICODE_NULL;
    *Reason = Captured;
    return STATUS_SUCCESS;
}

static
PW32K_WINDOW
W32kValidateOwnWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (Window->Thread != W32kGetCurrentThread())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    return Window;
}

/* FIXME: a NULL reason destroys the window's reason; what Windows 11 does with one is not measured */
BOOL
NTAPI
NtUserShutdownBlockReasonCreate(
    _In_ HWND Handle,
    _In_opt_ PCWSTR UserReason,
    _In_ ULONG_PTR Argument3)
{
    PW32K_WINDOW Window;
    PWSTR Reason = NULL;
    NTSTATUS Status;

    PAGED_CODE();
    /* FIXME: the third argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument3);

    if (UserReason != NULL)
    {
        Status = W32kCaptureBlockReason(UserReason, &Reason);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }

    W32kEnterUserExclusive();
    Window = W32kValidateOwnWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        if (Reason != NULL)
            ExFreePoolWithTag(Reason, W32K_TAG_BLOCK_REASON);
        return FALSE;
    }
    W32kShutdownBlockWindowGone(Window);
    Window->BlockReason = Reason;
    /* TODO: the shutdown screen listing the windows that block shutdown and their reasons */
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserShutdownReasonDestroy(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateOwnWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kShutdownBlockWindowGone(Window);
    ASSERT(Window->BlockReason == NULL);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserShutdownBlockReasonQuery(
    _In_ HWND Handle,
    _Out_writes_opt_(*UserCount) PWSTR UserBuffer,
    _Inout_ DWORD *UserCount)
{
    PW32K_WINDOW Window;
    PWSTR Reason = NULL;
    SIZE_T Length = 0;
    DWORD Count = 0;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOL Result = FALSE;

    PAGED_CODE();

    if (UserCount == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserCount, sizeof(*UserCount), sizeof(DWORD));
        Count = *UserCount;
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

    W32kEnterUserShared();
    Window = W32kValidateOwnWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Window->BlockReason == NULL)
    {
        W32kLeaveUser();
        /* FIXME: the last error for a window without a reason stands in until measured */
        W32kSetLastError(ERROR_NOT_FOUND);
        return FALSE;
    }
    Length = wcslen(Window->BlockReason);
    ASSERT(Length <= W32K_BLOCK_REASON_MAX_CHARS);
    if (UserBuffer != NULL && Count > Length)
    {
        Reason = ExAllocatePoolWithTag(PagedPool, (Length + 1) * sizeof(WCHAR), W32K_TAG_BLOCK_REASON);
        if (Reason == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        RtlCopyMemory(Reason, Window->BlockReason, (Length + 1) * sizeof(WCHAR));
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        if (UserBuffer == NULL)
        {
            *UserCount = (DWORD)(Length + 1);
            Result = TRUE;
        }
        else if (Reason == NULL)
        {
            *UserCount = (DWORD)Length;
        }
        else
        {
            ProbeForWrite(UserBuffer, (Length + 1) * sizeof(WCHAR), sizeof(WCHAR));
            RtlCopyMemory(UserBuffer, Reason, (Length + 1) * sizeof(WCHAR));
            *UserCount = (DWORD)(Length + 1);
            Result = TRUE;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
        Result = FALSE;
    }
    _SEH2_END;
    if (Reason != NULL)
        ExFreePoolWithTag(Reason, W32K_TAG_BLOCK_REASON);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (!Result)
        W32kSetLastError(ERROR_INSUFFICIENT_BUFFER);
    return Result;
}

BOOL
NTAPI
NtUserDisableProcessWindowsGhosting(VOID)
{
    PW32K_THREAD W32Thread;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    Status = (W32Thread != NULL) ? W32kEnsureThreadState(W32Thread) : STATUS_INVALID_PARAMETER;
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    ASSERT(W32kFullProcess(W32Thread->Process) != NULL);
    /* TODO: the ghost windows that stand in for hung windows, which this turns off */
    W32kFullProcess(W32Thread->Process)->GhostingDisabled = TRUE;
    W32kLeaveUser();
    return TRUE;
}
