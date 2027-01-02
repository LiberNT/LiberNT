/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The immersive application manager key of a session and the threads it grants access to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

typedef struct _W32K_IAM_SESSION
{
    ULONG_PTR Key;
    BOOLEAN KeyAcquired;
} W32K_IAM_SESSION, *PW32K_IAM_SESSION;

W32K_DEFINE_SESSION_PART(W32kIamSession, W32K_IAM_SESSION, NULL);

#define W32kIamSessionOf() W32K_FULL_SESSION(W32kIamSession, W32K_IAM_SESSION)

/* FIXME: Windows makes the key through a callback into the acquiring process; a random key of pointer width stands in, as the 32-bit stack sizes allow */
BOOL
APIENTRY
NtUserAcquireIAMKey(
    _Out_ PULONG_PTR UserKey)
{
    PW32K_IAM_SESSION Session;
    LARGE_INTEGER Counter;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG64 Random;
    ULONG_PTR Key;
    ULONG Seed;

    PAGED_CODE();

    if (UserKey == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Session = W32kIamSessionOf();
    if (Session->KeyAcquired)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Counter = KeQueryPerformanceCounter(NULL);
    Seed = Counter.LowPart ^ HandleToULong(PsGetCurrentProcessId());
    Random = ((ULONG64)RtlRandomEx(&Seed) << 32) | RtlRandomEx(&Seed);
    Random ^= (ULONG64)Counter.QuadPart;
    Key = (ULONG_PTR)Random;
    Session->Key = Key;
    Session->KeyAcquired = TRUE;
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserKey, sizeof(*UserKey), sizeof(ULONG_PTR));
        *UserKey = Key;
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

/* TODO: the hotkeys and activations an IAM thread receives; the grant is only kept on the thread */
BOOL
APIENTRY
NtUserEnableIAMAccess(
    _In_ ULONG_PTR Key,
    _In_ BOOL Enable)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_IAM_SESSION Session;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Session = W32kIamSessionOf();
    if (!Session->KeyAcquired || Session->Key != Key)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
        W32kThreadQueue(W32Thread)->IamAccess = Enable != FALSE;
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}
