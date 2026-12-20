/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window queries and per-window behaviour switches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* FIXME: the argument shapes, results and last errors of this file stand in until measured */

#include "userp.h"

static
PW32K_WINDOW
W32kQueryWindowLocked(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return Window;
}

static
BOOLEAN
W32kWindowOfCurrentProcess(
    _In_ PW32K_WINDOW Window)
{
    return Window->Thread != NULL && Window->Thread->Process == W32kGetCurrentProcess();
}

static
BOOL
W32kGetBehaviorFlag(
    _In_ HWND Handle,
    _In_ ULONG Flag)
{
    PW32K_WINDOW Window;
    BOOL Set;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    Set = Window != NULL && (Window->BehaviorFlags & Flag) != 0;
    W32kLeaveUser();
    return Set;
}

static
BOOL
W32kSetBehaviorFlag(
    _In_ HWND Handle,
    _In_ ULONG Flag,
    _In_ BOOL Enable,
    _In_ BOOLEAN ChildOnly)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kQueryWindowLocked(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (!W32kWindowOfCurrentProcess(Window))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (ChildOnly && !(Window->Style & WS_CHILD))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Enable)
        Window->BehaviorFlags |= Flag;
    else
        Window->BehaviorFlags &= ~Flag;
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserIsTopLevelWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    PW32K_WINDOW Desktop;
    BOOL TopLevel = FALSE;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    if (Window != NULL)
    {
        Desktop = W32kGetDesktopWindow(Window->Desktop);
        TopLevel = Window != Desktop && !(Window->Flags & W32K_WINDOW_MESSAGE) && Window->Parent == Desktop;
    }
    W32kLeaveUser();
    return TopLevel;
}

HWND
APIENTRY
NtUserGetTopLevelWindow(
    _In_ HWND Handle)
{
    HWND Top;

    PAGED_CODE();

    W32kEnterUserShared();
    Top = W32kTopLevelWindow(Handle);
    W32kLeaveUser();
    if (Top == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return Top;
}

HANDLE
APIENTRY
NtUserGetWindowProcessHandle(
    _In_ HWND Handle,
    _In_ ACCESS_MASK DesiredAccess)
{
    PW32K_WINDOW Window;
    PEPROCESS Process = NULL;
    HANDLE ProcessHandle = NULL;
    NTSTATUS Status;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    if (Window != NULL && Window->Thread != NULL && Window->Thread->Process != NULL)
    {
        Process = Window->Thread->Process->Process;
        ObReferenceObject(Process);
    }
    W32kLeaveUser();
    if (Process == NULL)
        return NULL;
    Status = ObOpenObjectByPointer(Process, 0, NULL, DesiredAccess, *PsProcessType, UserMode, &ProcessHandle);
    ObDereferenceObject(Process);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    return ProcessHandle;
}

BOOL
APIENTRY
NtUserCheckWindowThreadDesktop(
    _In_ HWND Handle,
    _In_ DWORD ThreadId)
{
    PW32K_WINDOW Window;
    PETHREAD Thread;
    PW32K_THREAD W32Thread;
    NTSTATUS Status;
    BOOL Same = FALSE;

    PAGED_CODE();

    Status = PsLookupThreadByThreadId(UlongToHandle(ThreadId), &Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    W32Thread = PsGetThreadWin32Thread(Thread);
    if (Window != NULL && W32Thread != NULL)
        Same = ((PW32K_THREAD)W32Thread)->Desktop == Window->Desktop;
    W32kLeaveUser();
    ObDereferenceObject(Thread);
    return Same;
}

BOOL
APIENTRY
NtUserSetChildWindowNoActivate(
    _In_ HWND Handle)
{
    /* TODO: keep a click on a child window marked so from activating its top-level window */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_CHILD_NOACTIVATE, TRUE, TRUE);
}

BOOL
APIENTRY
NtUserIsWindowBroadcastingDpiToChildren(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    BOOL Broadcasting;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    Broadcasting = Window != NULL && (Window->Flags & W32K_WINDOW_CHILD_DPI_MESSAGE) != 0;
    W32kLeaveUser();
    return Broadcasting;
}

BOOL
APIENTRY
NtUserEnableWindowGDIScaledDpiMessage(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    /* TODO: send the DPI change message to windows that GDI scales once DPI changes are sent */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_GDI_SCALED_DPI_MESSAGE, Enable, FALSE);
}

BOOL
APIENTRY
NtUserIsWindowGDIScaledDpiMessageEnabled(
    _In_ HWND Handle)
{
    return W32kGetBehaviorFlag(Handle, W32K_BEHAVIOR_GDI_SCALED_DPI_MESSAGE);
}

BOOL
APIENTRY
NtUserSuppressWindowDisplayChange(
    _In_ HWND Handle,
    _In_ BOOL Suppress)
{
    /* TODO: hold WM_DISPLAYCHANGE back from windows that suppress it */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_DISPLAY_CHANGE_SUPPRESSED, Suppress, FALSE);
}

BOOL
APIENTRY
NtUserIsWindowDisplayChangeSuppressed(
    _In_ HWND Handle)
{
    return W32kGetBehaviorFlag(Handle, W32K_BEHAVIOR_DISPLAY_CHANGE_SUPPRESSED);
}

BOOL
APIENTRY
NtUserEnableWindowResizeOptimization(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    /* TODO: let the compositor stretch the old content of a window that asked for it while it resizes */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_RESIZE_OPTIMIZATION, Enable, FALSE);
}

BOOL
APIENTRY
NtUserEnableResizeLayoutSynchronization(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    /* TODO: hold the composition of a resize until the window confirms its new layout */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_RESIZE_LAYOUT_SYNC, Enable, FALSE);
}

BOOL
APIENTRY
NtUserIsResizeLayoutSynchronizationEnabled(
    _In_ HWND Handle)
{
    return W32kGetBehaviorFlag(Handle, W32K_BEHAVIOR_RESIZE_LAYOUT_SYNC);
}

BOOL
APIENTRY
NtUserEnableMouseInPointerForWindow(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    /* TODO: deliver the mouse of a window marked so as pointer messages */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_MOUSE_IN_POINTER, Enable, FALSE);
}

BOOL
APIENTRY
NtUserEnableWindowShellWindowManagementBehavior(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    /* TODO: let the shell arrange windows marked so */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_SHELL_MANAGEMENT, Enable, FALSE);
}

BOOL
APIENTRY
NtUserMarkWindowForRawMouse(
    _In_ HWND Handle)
{
    /* TODO: send the unaccelerated mouse moves to windows marked so */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_RAW_MOUSE, TRUE, FALSE);
}

BOOL
APIENTRY
NtUserDeferWindowDpiChanges(
    _In_ HWND Handle,
    _In_ BOOL Defer)
{
    /* TODO: queue the DPI changes of a window that defers them until it restores them */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_DPI_CHANGES_DEFERRED, Defer, FALSE);
}

BOOL
APIENTRY
NtUserRestoreWindowDpiChanges(
    _In_ HWND Handle)
{
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_DPI_CHANGES_DEFERRED, FALSE, FALSE);
}

BOOL
APIENTRY
NtUserEnableModernAppWindowKeyboardIntercept(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    /* TODO: route the keyboard of a window marked so through its intercept */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_MODERN_KEYBOARD_INTERCEPT, Enable, FALSE);
}

BOOL
APIENTRY
NtUserGetWindowBand(
    _In_ HWND Handle,
    _Out_ PDWORD Band)
{
    PW32K_WINDOW Window;
    DWORD Value = 0;
    BOOL Found;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    Found = Window != NULL;
    if (Found)
        Value = Window->Band;
    W32kLeaveUser();
    if (!Found)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForWrite(Band, sizeof(*Band), sizeof(ULONG));
        *Band = Value;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Found = FALSE;
    }
    _SEH2_END;
    if (!Found)
        W32kSetLastError(ERROR_NOACCESS);
    return Found;
}

BOOL
APIENTRY
NtUserSetWindowBand(
    _In_ HWND Handle,
    _In_opt_ HWND InsertAfter,
    _In_ DWORD Band)
{
    PW32K_WINDOW Window;
    W32K_THREAD_LOCK Lock;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kQueryWindowLocked(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (!W32kWindowOfCurrentProcess(Window))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    /* TODO: order the windows of each band above the windows of the bands below it */
    Window->Band = Band;
    W32kThreadLock(Window, &Lock);
    W32kSetWindowPos(Window, InsertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserSetWindowState(
    _In_ HWND Handle,
    _In_ UINT State)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kQueryWindowLocked(Handle);
    if (Window != NULL)
        Window->ClientState |= State;
    W32kLeaveUser();
    return Window != NULL;
}

BOOL
APIENTRY
NtUserClearWindowState(
    _In_ HWND Handle,
    _In_ UINT State)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kQueryWindowLocked(Handle);
    if (Window != NULL)
        Window->ClientState &= ~State;
    W32kLeaveUser();
    return Window != NULL;
}

BOOL
APIENTRY
NtUserGetWindowMinimizeRect(
    _In_ HWND Handle,
    _Out_ LPRECT Rect)
{
    PW32K_WINDOW Window;
    RECT Value = { 0, 0, 0, 0 };
    BOOL Found;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    Found = Window != NULL;
    if (Found)
    {
        /* FIXME: the rectangle the shell gives through HSHELL_GETMINRECT; the minimized position stands in */
        Value.left = Window->MinPosition.x;
        Value.top = Window->MinPosition.y;
        Value.right = Value.left + W32kGetSystemMetric(SM_CXMINIMIZED);
        Value.bottom = Value.top + W32kGetSystemMetric(SM_CYMINIMIZED);
    }
    W32kLeaveUser();
    if (!Found)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForWrite(Rect, sizeof(*Rect), sizeof(ULONG));
        *Rect = Value;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Found = FALSE;
    }
    _SEH2_END;
    if (!Found)
        W32kSetLastError(ERROR_NOACCESS);
    return Found;
}

BOOL
APIENTRY
NtUserSetMsgBox(
    _In_ HWND Handle)
{
    /* TODO: what Windows does differently for a window marked as a message box */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_MESSAGE_BOX, TRUE, FALSE);
}

/* FIXME: whether this switch is per process rather than per window stands in until measured */
BOOL
APIENTRY
NtUserEnableShellWindowManagementBehavior(
    _In_ HWND Handle,
    _In_ BOOL Enable)
{
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_SHELL_MANAGEMENT, Enable, FALSE);
}
