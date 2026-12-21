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

#define W32K_AUTOROTATION_KEY L"\\Registry\\Machine\\Software\\Microsoft\\Windows\\CurrentVersion\\AutoRotation"

typedef struct _W32K_ROTATION_SESSION
{
    BOOLEAN W32kSensorPresent;
    HWND W32kCancelRotationDelayHintWindow;
} W32K_ROTATION_SESSION;

W32K_DEFINE_SESSION_PART(W32kRotationSession, W32K_ROTATION_SESSION, NULL);

#define W32kRotationSessionOf() W32K_FULL_SESSION(W32kRotationSession, W32K_ROTATION_SESSION)
#define W32kSensorPresent (W32kRotationSessionOf()->W32kSensorPresent)

static
NTSTATUS
W32kOpenAutoRotationKey(
    _In_ ACCESS_MASK Access,
    _Out_ PHANDLE Key)
{
    static UNICODE_STRING Path = RTL_CONSTANT_STRING(W32K_AUTOROTATION_KEY);
    OBJECT_ATTRIBUTES Attributes;

    PAGED_CODE();

    InitializeObjectAttributes(&Attributes, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (Access & KEY_SET_VALUE)
        return ZwCreateKey(Key, Access, &Attributes, 0, NULL, REG_OPTION_NON_VOLATILE, NULL);
    return ZwOpenKey(Key, Access, &Attributes);
}

/* The user's rotation lock is the Enable value of the AutoRotation key; a missing value leaves rotation on */
static
BOOLEAN
W32kAutoRotationEnabled(VOID)
{
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Enable");
    UCHAR Buffer[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    PKEY_VALUE_PARTIAL_INFORMATION Value = (PKEY_VALUE_PARTIAL_INFORMATION)Buffer;
    BOOLEAN Enabled = TRUE;
    ULONG Length;
    HANDLE Key;

    PAGED_CODE();
    ASSERT(!W32kIsUserLocked());

    if (!NT_SUCCESS(W32kOpenAutoRotationKey(KEY_QUERY_VALUE, &Key)))
        return TRUE;
    if (NT_SUCCESS(ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, sizeof(Buffer), &Length)) &&
        Value->Type == REG_DWORD && Value->DataLength == sizeof(ULONG))
    {
        Enabled = *(ULONG UNALIGNED *)Value->Data != 0;
    }
    ZwClose(Key);
    return Enabled;
}

BOOL
NTAPI
NtUserGetAutoRotationState(
    _Out_ PAR_STATE UserState)
{
    BOOLEAN Enabled;
    ULONG State;

    PAGED_CODE();

    if (UserState == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Enabled = W32kAutoRotationEnabled();
    W32kEnterUserShared();
    if (!W32kSensorPresent)
    {
        State = AR_NOSENSOR;
    }
    else
    {
        State = Enabled ? AR_ENABLED : AR_DISABLED;
        if (W32kGetSystemMetric(SM_REMOTESESSION) != 0)
            State |= AR_REMOTESESSION;
        if (W32kGetSystemMetric(SM_CMONITORS) > 1)
            State |= AR_MULTIMON;
        /* TODO: the docked and laptop states */
    }
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(UserState, sizeof(*UserState), sizeof(ULONG));
        *UserState = (AR_STATE)State;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}

/* FIXME: who may change the rotation lock, and the slate-mode value Windows keeps beside it, are not measured */
BOOL
APIENTRY
NtUserSetAutoRotation(
    _In_ BOOL Enable)
{
    static UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"Enable");
    ULONG Value = Enable ? 1 : 0;
    NTSTATUS Status;
    HANDLE Key;

    PAGED_CODE();

    Status = W32kOpenAutoRotationKey(KEY_SET_VALUE, &Key);
    if (NT_SUCCESS(Status))
    {
        Status = ZwSetValueKey(Key, &ValueName, 0, REG_DWORD, &Value, sizeof(Value));
        ZwClose(Key);
    }
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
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

/* The sensor service reports whether an orientation sensor is present */
BOOL
APIENTRY
NtUserSetSensorPresence(
    _In_ BOOL Present)
{
    PAGED_CODE();

    /* FIXME: any caller may set the presence until the right Windows checks for it is known */
    W32kEnterUserExclusive();
    W32kSensorPresent = Present != FALSE;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: display rotation; no desktop rotation is ever deferred, so there is none to apply */
BOOL
APIENTRY
NtUserDeferredDesktopRotation(VOID)
{
    PAGED_CODE();
    return TRUE;
}

/* TODO: the rotation delay the hint window cancels; display rotation is not written, so the window is only kept */
BOOL
APIENTRY
NtUserSetCancelRotationDelayHintWindow(
    _In_opt_ HWND Handle)
{
    PAGED_CODE();

    W32kEnterUserExclusive();
    if (Handle != NULL && W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kRotationSessionOf()->W32kCancelRotationDelayHintWindow = Handle;
    W32kLeaveUser();
    return TRUE;
}
