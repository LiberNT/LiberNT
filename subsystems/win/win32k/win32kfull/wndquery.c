/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window queries and per-window behaviour switches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* FIXME: the argument shapes, results and last errors of this file stand in until measured */

#include "userp.h"

/* The style bits the window states of Windows 11 reach */
#define W32K_WINDOW_STATE_STYLES 0x02B90A20UL
#define W32K_WINDOW_STATE_EXSTYLES 0x00020300UL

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
    _In_ BOOL Enable,
    _In_ ULONG_PTR Argument3)
{
    /* FIXME: the third argument is not measured and is ignored */
    UNREFERENCED_PARAMETER(Argument3);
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
    _In_ BOOL Enable,
    _In_opt_ PVOID Reserved)
{
    UNREFERENCED_PARAMETER(Reserved);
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
    _In_ HWND Handle)
{
    /* TODO: queue the DPI changes of a window that defers them until it restores them */
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_DPI_CHANGES_DEFERRED, TRUE, FALSE);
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

/* The high byte of a window state names a byte of the window, 8 to 11 of its extended style and 12 to 15 of its style, and
 * the low byte the bits in it */
static
BOOL
W32kChangeWindowState(
    _In_ HWND Handle,
    _In_ UINT State,
    _In_ BOOLEAN Set)
{
    ULONG Byte = (State >> 8) & 0xFF;
    ULONG StyleMask = 0;
    ULONG ExStyleMask = 0;
    PW32K_WINDOW Window;

    PAGED_CODE();

    if (Byte >= 8 && Byte < 12)
        ExStyleMask = ((State & 0xFF) << ((Byte - 8) * 8)) & W32K_WINDOW_STATE_EXSTYLES;
    else if (Byte >= 12 && Byte < 16)
        StyleMask = ((State & 0xFF) << ((Byte - 12) * 8)) & W32K_WINDOW_STATE_STYLES;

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
    /* TODO: the states outside the two styles */
    if (StyleMask != 0 || ExStyleMask != 0)
    {
        Window->Style = Set ? (Window->Style | StyleMask) : (Window->Style & ~StyleMask);
        Window->ExStyle = Set ? (Window->ExStyle | ExStyleMask) : (Window->ExStyle & ~ExStyleMask);
        W32kUpdateWindowView(Window);
        if (StyleMask & (WS_VSCROLL | WS_HSCROLL | WS_CLIPCHILDREN))
            W32kInvalidateDces();
    }
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserSetWindowState(
    _In_ HWND Handle,
    _In_ UINT State)
{
    return W32kChangeWindowState(Handle, State, TRUE);
}

BOOL
APIENTRY
NtUserClearWindowState(
    _In_ HWND Handle,
    _In_ UINT State)
{
    return W32kChangeWindowState(Handle, State, FALSE);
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

static
PW32K_FULL_PROCESS
W32kCallerFullProcess(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return NULL;
    }
    ASSERT(W32kFullProcess(W32Thread->Process) != NULL);
    return W32kFullProcess(W32Thread->Process);
}

/* TODO: no window is filtered from the enumerations of a desktop application yet, so the switch changes nothing */
BOOL
APIENTRY
NtUserDisableProcessWindowFiltering(VOID)
{
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();

    W32kEnterUserExclusive();
    FullProcess = W32kCallerFullProcess();
    if (FullProcess != NULL)
        FullProcess->WindowFilteringDisabled = TRUE;
    W32kLeaveUser();
    return FullProcess != NULL;
}

/* TODO: the UIAccess z-order band its top-level windows join */
BOOL
APIENTRY
NtUserSetProcessUIAccessZorder(VOID)
{
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();

    if (!W32kProcessHasUIAccess(PsGetCurrentProcess()))
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    FullProcess = W32kCallerFullProcess();
    if (FullProcess != NULL)
        FullProcess->UIAccessZorder = TRUE;
    W32kLeaveUser();
    return FullProcess != NULL;
}

/* RegisterMessagePumpHook counts its registrations on the thread; the hook itself runs in user32 */
BOOL
APIENTRY
NtUserDoInitMessagePumpHook(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Thread == NULL)
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (!NT_SUCCESS(Status))
    {
        W32kLeaveUser();
        W32kSetLastNtError(Status);
        return FALSE;
    }
    Queue = W32kThreadQueue(W32Thread);
    ASSERT(Queue != NULL);
    ASSERT(Queue->MessagePumpHooks < MAXULONG);
    Queue->MessagePumpHooks++;
    W32kLeaveUser();
    return TRUE;
}

BOOL
APIENTRY
NtUserDoUninitMessagePumpHook(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue;
    BOOL Result = FALSE;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;
    W32kEnterUserExclusive();
    Queue = W32kThreadQueue(W32Thread);
    if (Queue != NULL && Queue->MessagePumpHooks != 0)
    {
        Queue->MessagePumpHooks--;
        Result = TRUE;
    }
    W32kLeaveUser();
    /* FIXME: the last error of an unbalanced uninit is not measured */
    return Result;
}

/* FIXME: what the IME level selects and who may set it are not measured; the window keeps the value of its process */
DWORD
APIENTRY
NtUserGetAppImeLevel(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;
    DWORD Level = 0;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    if (Window != NULL)
        Level = Window->AppImeLevel;
    W32kLeaveUser();
    return Level;
}

BOOL
APIENTRY
NtUserSetAppImeLevel(
    _In_ HWND Handle,
    _In_ DWORD Level)
{
    PW32K_WINDOW Window;
    BOOL Result = FALSE;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kQueryWindowLocked(Handle);
    if (Window != NULL && !W32kWindowOfCurrentProcess(Window))
        W32kSetLastError(ERROR_ACCESS_DENIED);
    else if (Window != NULL)
    {
        Window->AppImeLevel = Level;
        Result = TRUE;
    }
    W32kLeaveUser();
    return Result;
}

/* FIXME: where the forced translation applies in keyboard input is not measured; the process keeps the switch */
BOOL
APIENTRY
NtUserForceEnableNumpadTranslation(
    _In_ BOOL Enable)
{
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();

    W32kEnterUserExclusive();
    FullProcess = W32kCallerFullProcess();
    if (FullProcess != NULL)
        FullProcess->NumpadTranslationForced = Enable != FALSE;
    W32kLeaveUser();
    return FullProcess != NULL;
}

/* FIXME: what the kernel does with the language pack entry points a process registers is not measured; the process keeps them */
BOOL
APIENTRY
NtUserRegisterLPK(
    _In_ DWORD EntryPoints)
{
    PW32K_FULL_PROCESS FullProcess;

    PAGED_CODE();

    W32kEnterUserExclusive();
    FullProcess = W32kCallerFullProcess();
    if (FullProcess != NULL)
        FullProcess->LpkEntryPoints = EntryPoints;
    W32kLeaveUser();
    return FullProcess != NULL;
}

/* TODO: the immersive owner of a window; none is kept, so disabling it is only recorded on the window */
BOOL
APIENTRY
NtUserDisableImmersiveOwner(
    _In_ HWND Handle)
{
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_IMMERSIVE_OWNER_DISABLED, TRUE, FALSE);
}

/* TODO: the start screen glass the shell shows; there is none to show */
BOOL
APIENTRY
NtUserShowStartGlass(
    _In_ DWORD Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    return TRUE;
}

static
BOOL
W32kForceWindowDpi(
    _In_ HWND Handle,
    _In_ UINT Dpi)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    if (Dpi != 0 && (Dpi < USER_DEFAULT_SCREEN_DPI / 4 || Dpi > USER_DEFAULT_SCREEN_DPI * 16))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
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
    Window->ForcedDpi = Dpi;
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the DPI range and the rights of the caller are not measured; a window of the caller's process takes a DPI from 24 to 1536, 0 lifts it */
BOOL
APIENTRY
NtUserForceWindowToDpiForTest(
    _In_ HWND Handle,
    _In_ UINT Dpi)
{
    return W32kForceWindowDpi(Handle, Dpi);
}

/* FIXME: what else setting a window's DPI changes is not measured; the window reports the DPI from then on */
BOOL
APIENTRY
NtUserSetDpiForWindow(
    _In_ HWND Handle,
    _In_ UINT Dpi)
{
    return W32kForceWindowDpi(Handle, Dpi);
}

/* FIXME: the layout of the DPI information is not measured; the window's DPI fills its first UINT */
BOOL
APIENTRY
NtUserGetCurrentDpiInfoForWindow(
    _In_ HWND Handle,
    _Out_ PUINT Info)
{
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Dpi;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Dpi = W32kWindowDpiLocked(Window);
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(Info, sizeof(*Info), sizeof(UINT));
        *Info = Dpi;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* FIXME: the coordinate space of the result is not measured; a monitor's own rectangle, or its work area for a nonzero Work, is returned */
BOOL
APIENTRY
NtUserGetOwnerTransformedMonitorRect(
    _In_ HWND Handle,
    _In_ HMONITOR Monitor,
    _In_ BOOL Work,
    _Out_ PRECT UserRect)
{
    PW32K_WINDOW Window;
    RECT Rect, WorkRect;
    NTSTATUS Status = STATUS_SUCCESS;
    BOOLEAN Found;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kQueryWindowLocked(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Found = W32kGetMonitorHandleRectsLocked(Monitor, &Rect, &WorkRect);
    W32kLeaveUser();
    if (!Found)
    {
        W32kSetLastError(ERROR_INVALID_MONITOR_HANDLE);
        return FALSE;
    }
    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *UserRect = Work ? WorkRect : Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* TODO: an overlay window keeps its attributes over the windows it covers; the notification is only kept on the window */
/* FIXME: the second argument is not measured: whether the window is an overlay stands in */
BOOL
APIENTRY
NtUserNotifyOverlayWindow(
    _In_ HWND Handle,
    _In_ BOOL Overlay)
{
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_OVERLAY, Overlay, FALSE);
}

/* TODO: the shell asks the window for its own dock targets while it is dragged; the registration is only kept */
BOOL
APIENTRY
NtUserRegisterForCustomDockTargets(
    _In_ HWND Handle)
{
    return W32kSetBehaviorFlag(Handle, W32K_BEHAVIOR_CUSTOM_DOCK_TARGETS, TRUE, FALSE);
}
