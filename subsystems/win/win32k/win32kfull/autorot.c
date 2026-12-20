/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The auto-rotation state and the orientation preferences of a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_ORIENTATION_VALID \
    (ORIENTATION_PREFERENCE_LANDSCAPE | ORIENTATION_PREFERENCE_PORTRAIT | \
     ORIENTATION_PREFERENCE_LANDSCAPE_FLIPPED | ORIENTATION_PREFERENCE_PORTRAIT_FLIPPED)

BOOL
NTAPI
NtUserGetAutoRotationState(
    _Out_ PAR_STATE UserState)
{
    PAGED_CODE();

    if (UserState == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserState, sizeof(*UserState), sizeof(ULONG));
        /* TODO: the orientation sensor, and the docked, laptop, remote session and multiple monitor states */
        *UserState = AR_NOSENSOR;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

BOOL
NTAPI
NtUserGetDisplayAutoRotationPreferences(
    _Out_ ORIENTATION_PREFERENCE *UserOrientation)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess;
    ORIENTATION_PREFERENCE Orientation = ORIENTATION_PREFERENCE_NONE;

    PAGED_CODE();

    if (UserOrientation == NULL)
    {
        /* FIXME: the last error of a NULL pointer stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (W32Thread != NULL)
    {
        W32kEnterUserShared();
        FullProcess = W32kFullProcess(W32Thread->Process);
        if (FullProcess != NULL)
            Orientation = FullProcess->OrientationPreference;
        W32kLeaveUser();
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserOrientation, sizeof(*UserOrientation), sizeof(ULONG));
        *UserOrientation = Orientation;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

BOOL
NTAPI
NtUserSetDisplayAutoRotationPreferences(
    _In_ ORIENTATION_PREFERENCE Orientation)
{
    PW32K_THREAD W32Thread;
    NTSTATUS Status;

    PAGED_CODE();

    if ((ULONG)Orientation & ~(ULONG)W32K_ORIENTATION_VALID)
    {
        /* FIXME: the last error of an unknown preference stands in until measured */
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
    ASSERT(W32kFullProcess(W32Thread->Process) != NULL);
    /* TODO: the screen follows the preference of the foreground process once the display can rotate */
    W32kFullProcess(W32Thread->Process)->OrientationPreference = Orientation;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserGetDisplayAutoRotationPreferencesByProcessId(
    _In_ DWORD ProcessId,
    _Out_ ORIENTATION_PREFERENCE *UserOrientation,
    _Out_ BOOL *UserRotated)
{
    ORIENTATION_PREFERENCE Orientation = ORIENTATION_PREFERENCE_NONE;
    PW32K_FULL_PROCESS FullProcess;
    PW32K_PROCESS W32Process;
    PEPROCESS Process;
    NTSTATUS Status;

    PAGED_CODE();

    if (UserOrientation == NULL || UserRotated == NULL)
    {
        /* FIXME: the last error of a NULL pointer stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = PsLookupProcessByProcessId(UlongToHandle(ProcessId), &Process);
    if (!NT_SUCCESS(Status))
    {
        /* FIXME: the last error of an unknown process stands in until measured */
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (PsGetProcessSessionId(Process) == PsGetCurrentProcessSessionId())
    {
        W32kEnterUserShared();
        W32Process = PsGetProcessWin32Process(Process);
        FullProcess = (W32Process != NULL) ? W32kFullProcess(W32Process) : NULL;
        if (FullProcess != NULL)
            Orientation = FullProcess->OrientationPreference;
        W32kLeaveUser();
    }
    ObDereferenceObject(Process);

    _SEH2_TRY
    {
        ProbeForWrite(UserOrientation, sizeof(*UserOrientation), sizeof(ULONG));
        ProbeForWrite(UserRotated, sizeof(*UserRotated), sizeof(ULONG));
        *UserOrientation = Orientation;
        /* TODO: the screen follows the preference of the foreground process once the display can rotate */
        *UserRotated = FALSE;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}
