/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The compositor's private calls into win32k, one per operation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <wine/ntgdi.h>
#include <libernt/dwmframe.h>
#include "../include/w32kdwm.h"

static
LONG
DwmKmCall(
    _In_ W32K_DWM_ROUTINE Routine,
    _In_ ULONG_PTR Param)
{
    W32K_DWM_CALL Call;

    Call.Routine = (ULONG)Routine;
    Call.Reserved = 0;
    Call.Param = (ULONGLONG)Param;
    return NtGdiExtEscape(NULL, NULL, 0, W32K_DWM_ESCAPE, (INT)sizeof(Call), (const char *)&Call, 0, NULL);
}

LONG
NTAPI
DwmKmAttach(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmAttach, Param);
}

LONG
NTAPI
DwmKmGetFrame(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmGetFrame, Param);
}

BOOL
NTAPI
DwmKmIsEnabled(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmIsEnabled, Param) > 0;
}

LONG
NTAPI
DwmKmOpenSurface(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmOpenSurface, Param);
}

LONG
NTAPI
DwmKmDxSurface(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmDxSurface, Param);
}

LONG
NTAPI
DwmKmSetBlur(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmSetBlur, Param);
}

LONG
NTAPI
DwmKmSetGpuOutput(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmSetGpuOutput, Param);
}

LONG
NTAPI
DwmKmFlush(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmFlush, Param);
}

LONG
NTAPI
DwmKmPresented(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmPresented, Param);
}

LONG
NTAPI
DwmKmDComposition(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmDComposition, Param);
}

LONG
NTAPI
DwmKmChrome(
    _In_ ULONG_PTR Param)
{
    return DwmKmCall(W32kDwmChrome, Param);
}

LONG
NTAPI
DwmKmCloak(
    _In_ HWND Window,
    _In_ BOOL Cloak)
{
    return DwmKmCall(Cloak ? W32kDwmCloak : W32kDwmUncloak, (ULONG_PTR)Window);
}

BOOL
NTAPI
DwmKmIsCloaked(
    _In_ HWND Window)
{
    return DwmKmCall(W32kDwmIsCloaked, (ULONG_PTR)Window) > 0;
}
