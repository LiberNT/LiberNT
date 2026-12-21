/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interactive control devices: radial controllers and their haptics
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

/* TODO: devices attach from the raw input manager and are parsed from their HID capabilities; none is ever attached, so every device id is unknown */
/* FIXME: the error an unknown device id reports is not measured */
static
BOOL
W32kInteractiveControlUnknownDevice(
    _In_ DWORD DeviceId)
{
    UNREFERENCED_PARAMETER(DeviceId);
    W32kSetLastError(ERROR_DEVICE_NOT_CONNECTED);
    return FALSE;
}

/* FIXME: the layout of the device information is not measured */
BOOL
APIENTRY
NtUserGetInteractiveControlDeviceInfo(
    _In_ DWORD DeviceId,
    _Out_ PVOID Info)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Info);
    return W32kInteractiveControlUnknownDevice(DeviceId);
}

/* FIXME: the layout of the report information is not measured */
BOOL
APIENTRY
NtUserGetInteractiveControlInfo(
    _In_ DWORD DeviceId,
    _Out_ PVOID Info)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Info);
    return W32kInteractiveControlUnknownDevice(DeviceId);
}

/* FIXME: the waveform list layout is not measured */
BOOL
APIENTRY
NtUserGetInteractiveCtrlSupportedWaveforms(
    _In_ DWORD DeviceId,
    _Out_opt_ PVOID Waveforms,
    _Inout_ PULONG Count)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Waveforms);
    UNREFERENCED_PARAMETER(Count);
    return W32kInteractiveControlUnknownDevice(DeviceId);
}

/* FIXME: the usage arguments are not measured: a report, a usage page and a usage stand in */
BOOL
APIENTRY
NtUserInteractiveControlQueryUsage(
    _In_ DWORD DeviceId,
    _In_ DWORD Report,
    _In_ USHORT UsagePage,
    _In_ USHORT Usage,
    _Out_ PLONG Value)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Report);
    UNREFERENCED_PARAMETER(UsagePage);
    UNREFERENCED_PARAMETER(Usage);
    UNREFERENCED_PARAMETER(Value);
    return W32kInteractiveControlUnknownDevice(DeviceId);
}

/* FIXME: the haptic feedback data layout is not measured */
BOOL
APIENTRY
NtUserSendInteractiveControlHapticsReport(
    _In_ DWORD DeviceId,
    _In_reads_bytes_(Size) PVOID Feedback,
    _In_ ULONG Size)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Feedback);
    UNREFERENCED_PARAMETER(Size);
    return W32kInteractiveControlUnknownDevice(DeviceId);
}

BOOL
APIENTRY
NtUserSetInteractiveControlFocus(
    _In_ DWORD DeviceId,
    _In_ DWORD Promotion,
    _In_opt_ HWND Handle)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Promotion);
    W32kEnterUserShared();
    if (Handle != NULL && W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kLeaveUser();
    return W32kInteractiveControlUnknownDevice(DeviceId);
}

/* FIXME: the component type, resolution and haptics mode arguments are not measured */
BOOL
APIENTRY
NtUserSetInteractiveCtrlRotationAngle(
    _In_ DWORD DeviceId,
    _In_ DWORD Component,
    _In_ LONG Resolution,
    _In_ DWORD HapticsMode,
    _Out_opt_ PDWORD PreviousMode)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Component);
    UNREFERENCED_PARAMETER(Resolution);
    UNREFERENCED_PARAMETER(HapticsMode);
    UNREFERENCED_PARAMETER(PreviousMode);
    return W32kInteractiveControlUnknownDevice(DeviceId);
}

/* FIXME: the argument order is not measured: the device, the access asked for and the window that takes it stand in */
BOOL
APIENTRY
NtUserAcquireInteractiveControlBackgroundAccess(
    _In_ DWORD DeviceId,
    _In_ UINT Access,
    _In_ HWND Handle)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Access);
    W32kEnterUserShared();
    if (W32kValidateWindow(Handle) == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kLeaveUser();
    return W32kInteractiveControlUnknownDevice(DeviceId);
}
