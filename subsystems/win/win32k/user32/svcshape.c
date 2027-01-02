/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The user32.dll exports whose system service takes another argument list
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "user_private.h"
#include "lightcolors.h"

DWORD WINAPI SetProcessInteractionFlags(DWORD Flags, DWORD Mask);

INT
WINAPI
ReleaseDC(
    _In_opt_ HWND Window,
    _In_ HDC Dc)
{
    return NtUserReleaseDC(Window, Dc);
}

SHORT
WINAPI
VkKeyScanExW(
    _In_ WCHAR Char,
    _In_opt_ HKL Layout)
{
    return (SHORT)NtUserVkKeyScanEx(Char, Layout);
}

UINT
WINAPI
MapVirtualKeyExW(
    _In_ UINT Code,
    _In_ UINT Type,
    _In_opt_ HKL Layout)
{
    return NtUserMapVirtualKeyEx(Code, Type, Layout);
}

BOOL
WINAPI
DrawIconEx(
    _In_ HDC Dc,
    _In_ INT X,
    _In_ INT Y,
    _In_ HICON Icon,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Step,
    _In_opt_ HBRUSH Brush,
    _In_ UINT Flags)
{
    return NtUserDrawIconEx(Dc, X, Y, Icon, Width, Height, Step, Brush, Flags);
}

BOOL
WINAPI
SetMenu(
    _In_ HWND Window,
    _In_opt_ HMENU Menu)
{
    return NtUserSetMenu(Window, Menu);
}

/* FIXME: the arguments passed as 0 below are not measured */
DWORD
WINAPI
SetProcessInteractionFlags(
    _In_ DWORD Flags,
    _In_ DWORD Mask)
{
    return NtUserSetProcessInteractionFlags(Flags, Mask, 0);
}

BOOL
WINAPI
SetSysColors(
    _In_ INT Count,
    _In_reads_(Count) CONST INT *Indices,
    _In_reads_(Count) CONST COLORREF *Colors)
{
    return SetSystemColorTable(Count, Indices, Colors);
}

BOOL
WINAPI
ShutdownBlockReasonCreate(
    _In_ HWND Window,
    _In_ LPCWSTR Reason)
{
    return NtUserShutdownBlockReasonCreate(Window, Reason, 0);
}

BOOL
WINAPI
SwitchDesktop(
    _In_ HDESK Desktop)
{
    return NtUserSwitchDesktop(Desktop, 0, 0);
}
