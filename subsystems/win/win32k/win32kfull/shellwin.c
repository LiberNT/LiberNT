/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Shell window services: core window roles, bridge children, edge listeners and the shell's own window moves
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

static
PW32K_WINDOW
W32kShellWindowLocked(
    _In_ HWND Handle,
    _In_ BOOLEAN OwnProcess)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if (OwnProcess && (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess()))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    return Window;
}

/* TODO: a core window's role changes how it activates and composes; the role is only kept */
/* FIXME: the role values are not measured */
BOOL
APIENTRY
NtUserSetCoreWindow(
    _In_ HWND Handle,
    _In_ DWORD Role)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kShellWindowLocked(Handle, TRUE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Window->CoreWindowRole = Role;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: a component window shares activation and foreground with its host; the pairing is only kept */
/* FIXME: the arguments are not measured: the host, the component and whether it is added or removed stand in */
BOOL
APIENTRY
NtUserSetCoreWindowPartner(
    _In_ HWND HostHandle,
    _In_ HWND ComponentHandle,
    _In_ BOOL Add)
{
    PW32K_WINDOW Host, Component;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Host = W32kShellWindowLocked(HostHandle, FALSE);
    Component = Host != NULL ? W32kShellWindowLocked(ComponentHandle, TRUE) : NULL;
    if (Component == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Host == Component)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Add)
        Component->CoreWindowHost = HostHandle;
    else if (Component->CoreWindowHost == HostHandle)
        Component->CoreWindowHost = NULL;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: a bridge window hosts a child of another process as if it were its own; the child is only kept */
BOOL
APIENTRY
NtUserSetBridgeWindowChild(
    _In_ HWND BridgeHandle,
    _In_opt_ HWND ChildHandle)
{
    PW32K_WINDOW Bridge;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Bridge = W32kShellWindowLocked(BridgeHandle, TRUE);
    if (Bridge == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (ChildHandle != NULL && W32kShellWindowLocked(ChildHandle, FALSE) == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Bridge->BridgeChild = ChildHandle;
    W32kLeaveUser();
    return TRUE;
}

/* TODO: edge gestures at the screen sides are reported to the listener; the listener is only kept on its window */
/* FIXME: the arguments are not measured: the listener, the edge and the window stand in */
BOOL
APIENTRY
NtUserRegisterEdgy(
    _In_opt_ PVOID Listener,
    _In_ DWORD Location,
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kShellWindowLocked(Handle, TRUE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Window->EdgyListener = Listener;
    Window->EdgyLocation = Listener != NULL ? Location : 0;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the arguments are not measured: SetWindowPos without its flags stands in, and the window is not activated */
BOOL
APIENTRY
NtUserShellSetWindowPos(
    _In_ HWND Handle,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height)
{
    PAGED_CODE();

    return NtUserSetWindowPos(Handle, InsertAfter, X, Y, Width, Height,
                              SWP_NOACTIVATE | (InsertAfter == NULL ? SWP_NOZORDER : 0));
}

/* FIXME: the fifth argument is not measured and is ignored; the hotkey is registered like RegisterHotKey */
BOOL
APIENTRY
NtUserShellRegisterHotKey(
    _In_opt_ HWND Handle,
    _In_ INT Id,
    _In_ UINT Modifiers,
    _In_ UINT VirtualKey,
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    return NtUserRegisterHotKey(Handle, Id, Modifiers, VirtualKey);
}

/* TODO: moving a window to another desktop or band for the shell; the window is checked and the move refused */
BOOL
APIENTRY
NtUserShellMigrateWindow(
    _In_ HWND Handle,
    _In_opt_ HWND Target,
    _In_ DWORD Flags)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Target);
    UNREFERENCED_PARAMETER(Flags);
    W32kEnterUserShared();
    Window = W32kShellWindowLocked(Handle, FALSE);
    W32kLeaveUser();
    if (Window == NULL)
        return FALSE;
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: moving the keyboard focus to the next element in a direction; the window is checked and the move refused */
BOOL
APIENTRY
NtUserNavigateFocus(
    _In_ HWND Handle,
    _In_ DWORD Direction)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Direction);
    W32kEnterUserShared();
    Window = W32kShellWindowLocked(Handle, FALSE);
    W32kLeaveUser();
    if (Window == NULL)
        return FALSE;
    W32kSetLastError(ERROR_NOT_FOUND);
    return FALSE;
}

/* TODO: base windows of the minimal user environment; there is none, so none is created */
BOOL
APIENTRY
NtUserCreateBaseWindow(
    _In_ PVOID Parameters,
    _In_ ULONG Size,
    _Out_opt_ HWND *Window)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Parameters);
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Window);
    W32kSetLastError(ERROR_INVALID_FUNCTION);
    return FALSE;
}

/* TODO: base windows of the minimal user environment; no window is one */
DWORD
APIENTRY
NtUserGetMinuserIdForBaseWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kShellWindowLocked(Handle, FALSE);
    W32kLeaveUser();
    if (Window != NULL)
        W32kSetLastError(ERROR_INVALID_PARAMETER);
    return 0;
}
