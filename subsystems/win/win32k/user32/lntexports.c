/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The user32.dll exports Windows has beyond those of the Wine sources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "user_private.h"
#include "winternl.h"
#include "wine/exception.h"
#include "rimext.h"

#define ZBID_DESKTOP 1
#define ZBID_IMMERSIVE_RESTRICTED 15
#define ZBID_MAX 18

typedef struct _USER32_LPK_HOOKS
{
    PVOID LpkTabbedTextOut;
    PVOID LpkPSMTextOut;
    PVOID LpkDrawTextEx;
    PVOID LpkEditControl;
} USER32_LPK_HOOKS, *PUSER32_LPK_HOOKS;

USER32_LPK_HOOKS User32LpkHooks;

/* FIXME: the text and edit control code does not call the hooks installed here */
VOID
WINAPI
InitializeLpkHooks(
    _In_ const USER32_LPK_HOOKS *Hooks)
{
    if (Hooks == NULL)
        return;
    User32LpkHooks = *Hooks;
}

BOOL
WINAPI
IsServerSideWindow(
    _In_opt_ HWND Window)
{
    static const PCWSTR Classes[] = { L"#32768", L"#32769", L"#32772", L"Message" };
    WCHAR Name[ARRAYSIZE(L"Message") + 1];
    ULONG Index;

    if (!NtUserIsWindow(Window))
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (GetClassNameW(Window, Name, ARRAYSIZE(Name)) == 0)
        return FALSE;
    for (Index = 0; Index < ARRAYSIZE(Classes); Index++)
    {
        if (_wcsicmp(Name, Classes[Index]) == 0)
            return TRUE;
    }
    return FALSE;
}

BOOL
WINAPI
IsShellManagedWindow(
    _In_opt_ HWND Window)
{
    if (!NtUserIsWindow(Window))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* TODO: the windows under the shell's window management behavior */
    return FALSE;
}

BOOL
WINAPI
IsShellFrameWindow(
    _In_opt_ HWND Window)
{
    if (!NtUserIsWindow(Window))
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* TODO: the frame windows the shell hosts modern applications in */
    return FALSE;
}

HWND
WINAPI
GetModernAppWindow(
    _In_opt_ HWND Window)
{
    if (!NtUserIsWindow(Window))
    {
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    /* TODO: the window of the modern application a shell frame hosts */
    SetLastError(ERROR_INVALID_PARAMETER);
    return NULL;
}

BOOL
WINAPI
GetProcessUIContextInformation(
    _In_ HANDLE Process,
    _Out_writes_bytes_(2 * sizeof(ULONG)) PULONG Information)
{
    PROCESS_BASIC_INFORMATION Basic;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(Process, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    if (!NT_SUCCESS(Status) || (ULONG_PTR)Basic.UniqueProcessId == 4)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    __TRY
    {
        Information[0] = 0;
        Information[1] = 0;
    }
    __EXCEPT_PAGE_FAULT
    {
        SetLastError(ERROR_NOACCESS);
        return FALSE;
    }
    __ENDTRY

    /* TODO: the UI context and flags of an immersive process */
    return TRUE;
}

BOOL
WINAPI
IsImmersiveProcess(
    _In_ HANDLE Process)
{
    ULONG Information[2];

    return GetProcessUIContextInformation(Process, Information) &&
           (Information[0] == 1 || Information[0] == 2);
}

static
BOOL
User32BandAllowed(
    _In_ DWORD Band)
{
    if (Band > ZBID_MAX || Band == ZBID_IMMERSIVE_RESTRICTED)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    /* FIXME: the window manager is not given the band; the bands above the desktop, which need UIAccess or the immersive broker, are refused here */
    if (Band > ZBID_DESKTOP)
    {
        SetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    return TRUE;
}

HWND
WINAPI
CreateWindowInBand(
    _In_ DWORD ExStyle,
    _In_opt_ LPCWSTR ClassName,
    _In_opt_ LPCWSTR WindowName,
    _In_ DWORD Style,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_opt_ HWND Parent,
    _In_opt_ HMENU Menu,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ LPVOID Parameter,
    _In_ DWORD Band)
{
    if (!User32BandAllowed(Band))
        return NULL;
    return CreateWindowExW(ExStyle, ClassName, WindowName, Style, X, Y, Width, Height, Parent, Menu, Instance, Parameter);
}

HWND
WINAPI
CreateWindowInBandEx(
    _In_ DWORD ExStyle,
    _In_opt_ LPCWSTR ClassName,
    _In_opt_ LPCWSTR WindowName,
    _In_ DWORD Style,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_opt_ HWND Parent,
    _In_opt_ HMENU Menu,
    _In_opt_ HINSTANCE Instance,
    _In_opt_ LPVOID Parameter,
    _In_ DWORD Band,
    _In_ DWORD TypeFlags)
{
    /* TODO: the window type flags the last argument carries */
    UNREFERENCED_PARAMETER(TypeFlags);
    return CreateWindowInBand(ExStyle, ClassName, WindowName, Style, X, Y, Width, Height, Parent, Menu, Instance,
                              Parameter, Band);
}

HDWP
WINAPI
DeferWindowPosAndBand(
    _In_ HDWP DeferHandle,
    _In_ HWND Window,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags,
    _In_ DWORD Band)
{
    return NtUserDeferWindowPosAndBand(DeferHandle, Window, InsertAfter, X, Y, Width, Height, Flags, Band, 0);
}

BOOL
WINAPI
IsThreadDesktopComposited(VOID)
{
    /* TODO: the composition state of the thread's desktop once the window manager tracks a compositor */
    return FALSE;
}

HWND
WINAPI
GetSendMessageReceiver(
    _In_ DWORD ThreadId)
{
    return NtUserGetSendMessageReceiver(ThreadId);
}

BOOL
WINAPI
GetWinStationInfo(
    _In_ ULONG_PTR Information)
{
    return NtUserGetWinStationInfo(Information);
}

BOOL
WINAPI
NotifyOverlayWindow(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    return NtUserNotifyOverlayWindow(Argument1, Argument2);
}

BOOL
WINAPI
RegisterGhostWindow(
    _In_ HWND GhostWindow,
    _In_ HWND HungWindow)
{
    return NtUserRegisterGhostWindow(GhostWindow, HungWindow);
}

BOOL
WINAPI
DwmLockScreenUpdates(
    _In_ BOOL Lock)
{
    return NtUserDwmLockScreenUpdates(Lock);
}

INT
WINAPI
SetWindowRgnEx(
    _In_ HWND Window,
    _In_opt_ HRGN Region,
    _In_ BOOL Redraw)
{
    return NtUserSetWindowRgnEx(Window, Region, Redraw);
}

DWORD
WINAPI
CreateSystemThreads(
    _In_opt_ PVOID Parameter)
{
    /* TODO: what the thread parameter selects */
    UNREFERENCED_PARAMETER(Parameter);
    return NtUserCreateSystemThreads();
}

/* FIXME: zero-filled; the window manager does not publish its shared information or the client message thunks here */
DECLSPEC_ALIGN(16) UCHAR User32SharedInfo[576];
ULONG_PTR User32ScSendMessage[73];

NTSTATUS
WINAPI
RIMRegisterForInput(
    _In_ DWORD InputTypes,
    _In_opt_ PUNICODE_STRING DeviceName,
    _In_opt_ DWORD UsageCount,
    _In_reads_opt_(UsageCount) RIM_USAGE_AND_PAGE *Usages,
    _In_ HANDLE PnpEvent,
    _In_opt_ HANDLE Timer,
    _In_opt_ PVOID Context,
    _In_opt_ RIMDEVCHANGECALLBACKPROC Callback,
    _Out_ PHANDLE Handle)
{
    return NtRIMRegisterForInputEx(InputTypes, DeviceName, UsageCount, Usages, PnpEvent, Timer, NULL, Context,
                                   Callback, Handle);
}
