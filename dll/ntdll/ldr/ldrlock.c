/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The loader lock for callers outside the loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

/* A cookie holds the thread that took the lock above this bit, and is odd so that it is never zero */
#ifdef _WIN64
#define LDRP_COOKIE_THREAD_SHIFT 48
#else
#define LDRP_COOKIE_THREAD_SHIFT 16
#endif
#define LDRP_COOKIE_COUNT_MASK 0xFFFE

C_ASSERT(LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS == LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS);

static LONG LdrpLoaderLockAcquisitionCount;

static
ULONG_PTR
LdrpGetCookieThread(VOID)
{
    return (ULONG_PTR)NtCurrentTeb()->ClientId.UniqueThread & 0xFFF;
}

static
NTSTATUS
LdrpFailLockCall(
    _In_ ULONG Flags,
    _In_ NTSTATUS Status)
{
    if (Flags & LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS)
        RtlRaiseStatus(Status);
    return Status;
}

static
VOID
LdrpTakeLoaderLock(
    _In_ BOOLEAN TryOnly,
    _Out_opt_ PULONG Disposition,
    _Out_ PULONG_PTR Cookie)
{
    ULONG Count;

    if (TryOnly && !RtlTryEnterCriticalSection(&LdrpLoaderLock))
    {
        *Disposition = LDR_LOCK_LOADER_LOCK_DISPOSITION_LOCK_NOT_ACQUIRED;
        return;
    }
    if (!TryOnly)
        RtlEnterCriticalSection(&LdrpLoaderLock);

    if (Disposition != NULL)
        *Disposition = LDR_LOCK_LOADER_LOCK_DISPOSITION_LOCK_ACQUIRED;
    Count = InterlockedIncrement(&LdrpLoaderLockAcquisitionCount);
    *Cookie = (LdrpGetCookieThread() << LDRP_COOKIE_THREAD_SHIFT) | (Count & LDRP_COOKIE_COUNT_MASK) | 1;
}

NTSTATUS
NTAPI
LdrLockLoaderLock(
    _In_ ULONG Flags,
    _Out_opt_ PULONG Disposition,
    _Out_opt_ PULONG_PTR Cookie)
{
    const BOOLEAN TryOnly = (Flags & LDR_LOCK_LOADER_LOCK_FLAG_TRY_ONLY) != 0;
    NTSTATUS Status = STATUS_SUCCESS;

    if (Disposition != NULL)
        *Disposition = LDR_LOCK_LOADER_LOCK_DISPOSITION_INVALID;
    if (Cookie != NULL)
        *Cookie = 0;

    if (Flags & ~(LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS | LDR_LOCK_LOADER_LOCK_FLAG_TRY_ONLY))
        return LdrpFailLockCall(Flags, STATUS_INVALID_PARAMETER_1);
    if (Cookie == NULL)
        return LdrpFailLockCall(Flags, STATUS_INVALID_PARAMETER_3);
    if (TryOnly && Disposition == NULL)
        return LdrpFailLockCall(Flags, STATUS_INVALID_PARAMETER_2);

    /* The process has a single thread yet */
    if (LdrpInLdrInit)
        return STATUS_SUCCESS;

    if (Flags & LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS)
    {
        LdrpTakeLoaderLock(TryOnly, Disposition, Cookie);
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        LdrpTakeLoaderLock(TryOnly, Disposition, Cookie);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
NTAPI
LdrUnlockLoaderLock(
    _In_ ULONG Flags,
    _In_opt_ ULONG_PTR Cookie)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Flags & ~LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS)
        return LdrpFailLockCall(Flags, STATUS_INVALID_PARAMETER_1);
    if (Cookie == 0)
        return STATUS_SUCCESS;
    if (Cookie >> LDRP_COOKIE_THREAD_SHIFT != LdrpGetCookieThread())
        return LdrpFailLockCall(Flags, STATUS_INVALID_PARAMETER_2);

    if (Flags & LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS)
    {
        RtlLeaveCriticalSection(&LdrpLoaderLock);
        return STATUS_SUCCESS;
    }

    _SEH2_TRY
    {
        RtlLeaveCriticalSection(&LdrpLoaderLock);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}
