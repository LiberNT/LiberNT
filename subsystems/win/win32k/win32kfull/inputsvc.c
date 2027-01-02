/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Input service controls: touchpad, digitizer calibration and mapping, manipulation threads and event messages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* FIXME: the input service identifiers are not measured; this many are kept */
#define W32K_INPUT_SERVICES 8

typedef struct _W32K_INPUT_SERVICE_SESSION
{
    BOOL TouchpadDisabled;
    DWORD ServiceState[W32K_INPUT_SERVICES];
    DWORD ManipulationThreadId;
} W32K_INPUT_SERVICE_SESSION;

W32K_DEFINE_SESSION_PART(W32kInputServiceSession, W32K_INPUT_SERVICE_SESSION, NULL);

#define W32kInputServiceSessionOf() W32K_FULL_SESSION(W32kInputServiceSession, W32K_INPUT_SERVICE_SESSION)

static
BOOLEAN
W32kInputServiceCallerTrusted(VOID)
{
    if (SeSinglePrivilegeCheck(SeExports->SeTcbPrivilege, UserMode))
        return TRUE;
    W32kSetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
}

static
BOOL
W32kNoDigitizer(VOID)
{
    W32kSetLastError(ERROR_DEVICE_NOT_CONNECTED);
    return FALSE;
}

/* TODO: touchpad contacts are not held back while the touchpad is disabled; the setting is only kept */
/* FIXME: who may disable the touchpad is not measured; any caller of the session may */
BOOL
APIENTRY
NtUserEnableTouchPad(
    _In_ BOOL Enable)
{
    PAGED_CODE();

    W32kEnterUserExclusive();
    W32kInputServiceSessionOf()->TouchpadDisabled = !Enable;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the settings of a touchpad without a precision touchpad driver; there is none */
BOOL
APIENTRY
NtUserDownlevelTouchpad(
    _In_ DWORD Code,
    _Inout_opt_ PVOID Data)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Code);
    UNREFERENCED_PARAMETER(Data);
    return W32kNoDigitizer();
}

/* FIXME: the validation states are not measured; every window reports 0 */
DWORD
APIENTRY
NtUserGetTouchValidationStatus(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    W32kLeaveUser();
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return 0;
}

/* FIXME: the services and their states are not measured; a state is kept for each of the first identifiers */
BOOL
APIENTRY
NtUserSetInputServiceState(
    _In_ DWORD Service,
    _In_ DWORD State)
{
    PAGED_CODE();

    if (!W32kInputServiceCallerTrusted())
        return FALSE;
    if (Service >= W32K_INPUT_SERVICES)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserExclusive();
    W32kInputServiceSessionOf()->ServiceState[Service] = State;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: mouse input to the window is not rate limited; the window is checked and the timer accepted */
/* FIXME: the arguments after the window are not measured */
BOOL
APIENTRY
NtUserSetMouseInputRateLimitingTimer(
    _In_ HWND Handle,
    _In_ UINT Elapse,
    _In_ DWORD Flags,
    _In_ DWORD Reserved)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Elapse);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Reserved);
    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kLeaveUser();
    return TRUE;
}

/* TODO: the calibration of a pen or touch digitizer; no digitizer is attached */
BOOL
APIENTRY
NtUserSetCalibrationData(
    _In_ PVOID Device,
    _In_opt_ PCUNICODE_STRING Name,
    _In_ ULONG Size,
    _In_reads_bytes_opt_(Size) PVOID Data)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Data);
    if (!W32kInputServiceCallerTrusted())
        return FALSE;
    return W32kNoDigitizer();
}

/* TODO: the display a pen or touch digitizer is mapped to; no digitizer is attached */
BOOL
APIENTRY
NtUserSetDisplayMapping(
    _In_ PVOID Device,
    _In_opt_ PVOID Mapping)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Mapping);
    if (!W32kInputServiceCallerTrusted())
        return FALSE;
    return W32kNoDigitizer();
}

/* TODO: the container a digitizer belongs to; no digitizer is attached */
BOOL
APIENTRY
NtUserGetInputContainerId(
    _In_ HANDLE Device,
    _Out_opt_ GUID *ContainerId,
    _In_ DWORD Flags,
    _In_ DWORD Reserved)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(ContainerId);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Reserved);
    return W32kNoDigitizer();
}

/* TODO: the manipulation thread receives the direct manipulation input of the session; it is only kept */
BOOL
APIENTRY
NtUserRegisterManipulationThread(
    _In_ DWORD ThreadId)
{
    PAGED_CODE();

    if (!W32kInputServiceCallerTrusted())
        return FALSE;
    W32kEnterUserExclusive();
    W32kInputServiceSessionOf()->ManipulationThreadId = ThreadId;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the event message delivery is not measured; the message is posted to the window's thread */
BOOL
APIENTRY
NtUserSendEventMessage(
    _In_ HWND Handle,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_WINDOW Window;
    BOOLEAN Posted;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || Window->Thread == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (!W32kMessageFilterAllows(W32kGetCurrentThread(), Window, Message))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Posted = W32kPostMessage(W32kThreadQueue(Window->Thread), Handle, Message, WParam, LParam);
    W32kLeaveUser();
    if (!Posted)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_QUOTA);
        return FALSE;
    }
    return TRUE;
}

/* TODO: keyboard input the input service hands to a window; the input service does not exist, so nothing is taken */
BOOL
APIENTRY
NtUserPostKeyboardInputMessage(
    _In_ PVOID Input,
    _In_ ULONG Size,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Flags);
    if (!W32kInputServiceCallerTrusted())
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the event the input service waits on for new input; the input service does not exist */
HANDLE
APIENTRY
NtUserGetInputEvent(
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    if (!W32kInputServiceCallerTrusted())
        return NULL;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return NULL;
}

/* TODO: gestures injected for a window; there is no gesture engine to take them */
BOOL
APIENTRY
NtUserInjectGesture(
    _In_ HWND Handle,
    _In_ DWORD Gesture,
    _In_ DWORD Flags,
    _In_opt_ PVOID Data,
    _In_ ULONG Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Gesture);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Size);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: inertia a manipulation reports carries on past the last contact; there is no inertia processor */
BOOL
APIENTRY
NtUserReportInertia(
    _In_ HWND Handle,
    _In_ DWORD Flags,
    _In_ LONG VelocityX,
    _In_ LONG VelocityY,
    _In_ DWORD Time,
    _In_opt_ PVOID Data)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Handle);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(VelocityX);
    UNREFERENCED_PARAMETER(VelocityY);
    UNREFERENCED_PARAMETER(Time);
    UNREFERENCED_PARAMETER(Data);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: the ink feedback the ink processor draws; there is no ink processor */
BOOL
APIENTRY
NtUserProcessInkFeedbackCommand(
    _In_ UINT Command,
    _In_reads_bytes_opt_(Size) PVOID Data,
    _In_ UINT Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Command);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Size);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}
