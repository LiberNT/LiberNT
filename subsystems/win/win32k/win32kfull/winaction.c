/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window actions, intercept windows, cloak notifications and the move-size loop entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_WAK_VALID (WAK_VISIBILITY | WAK_POSITION | WAK_SIZE | WAK_INSERT_AFTER | WAK_ACTIVATE | \
                        WAK_PLACEMENT_STATE | WAK_NORMAL_RECT | WAK_MOVE_TO_MONITOR | WAK_FIT_TO_MONITOR | \
                        WAK_DISPLAY_CHANGE | WAK_SYSTEM_OPERATION)
#define W32K_WAM_VALID (WAM_FRAME_BOUNDS | WAM_ACTIVATE_FOREGROUND | WAM_ACTIVATE_INPUT | WAM_ACTIVATE_NO_ZORDER | \
                        WAM_INSERT_AFTER_NO_OWNER | WAM_RESTORE_TO_NORMAL | WAM_RESTORE_TO_MAXIMIZED | \
                        WAM_RESTORE_TO_ARRANGED | WAM_WORK_AREA | WAM_DPI | WAM_SCALED_TO_MONITOR)

static
BOOLEAN
W32kIsTopLevelWindow(
    _In_ PW32K_WINDOW Window)
{
    return !(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)) && Window->Parent != NULL &&
           (Window->Parent->Flags & W32K_WINDOW_DESKTOP);
}

static
PW32K_WINDOW
W32kValidateProcessWindow(
    _In_ HWND Handle,
    _In_ BOOLEAN TopLevel)
{
    PW32K_WINDOW Window;

    ASSERT(W32kIsUserLocked());

    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    /* FIXME: the last errors of a window of another process or a child window stand in until measured */
    if (Window->Thread == NULL || Window->Thread->Process != W32kGetCurrentProcess())
    {
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    if (TopLevel && !W32kIsTopLevelWindow(Window))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return Window;
}

BOOL
NTAPI
NtUserConvertToInterceptWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateProcessWindow(Handle, TRUE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* TODO: send the system's own actions on an intercept window as WM_INTERCEPTED_WINDOW_ACTION instead of applying them */
    Window->Flags |= W32K_WINDOW_INTERCEPT;
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserIsInterceptWindow(
    _In_ HWND Handle,
    _Out_ BOOL *IsIntercept)
{
    PW32K_WINDOW Window;
    BOOL Intercept;

    PAGED_CODE();

    W32kEnterUserShared();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    Intercept = (Window->Flags & W32K_WINDOW_INTERCEPT) != 0;
    W32kLeaveUser();
    _SEH2_TRY
    {
        ProbeForWrite(IsIntercept, sizeof(*IsIntercept), sizeof(ULONG));
        *IsIntercept = Intercept;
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
NtUserRegisterCloakedNotification(
    _In_ HWND Handle,
    _In_ BOOL Register)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateProcessWindow(Handle, FALSE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    /* TODO: WM_CLOAKED_STATE_CHANGED once the compositor reports cloak changes to win32k */
    if (Register)
        Window->Flags |= W32K_WINDOW_CLOAKED_NOTIFY;
    else
        Window->Flags &= ~W32K_WINDOW_CLOAKED_NOTIFY;
    W32kLeaveUser();
    return TRUE;
}

static
VOID
W32kFitRectToWork(
    _Inout_ PRECT Rect,
    _In_ const RECT *Work)
{
    LONG Width = Rect->right - Rect->left;
    LONG Height = Rect->bottom - Rect->top;

    Width = min(Width, Work->right - Work->left);
    Height = min(Height, Work->bottom - Work->top);
    Rect->left = max(Work->left, min(Rect->left, Work->right - Width));
    Rect->top = max(Work->top, min(Rect->top, Work->bottom - Height));
    Rect->right = Rect->left + Width;
    Rect->bottom = Rect->top + Height;
}

static
BOOLEAN
W32kApplyPlacementState(
    _Inout_ PW32K_WINDOW Window,
    _In_ const WINDOW_ACTION *Action)
{
    BOOLEAN Activate = (Action->kinds & WAK_ACTIVATE) != 0;

    ASSERT(W32kIsUserLockedExclusive());

    switch (Action->placementState)
    {
        case WPS_MAXIMIZED:
            /* FIXME: maximizing activates the window even without WAK_ACTIVATE */
            if (!(Window->Style & WS_MAXIMIZE))
                W32kShowWindow(Window, SW_MAXIMIZE);
            break;
        case WPS_MINIMIZED:
            if (!(Window->Style & WS_MINIMIZE))
                W32kShowWindow(Window, SW_SHOWMINNOACTIVE);
            if (!W32kWindowAlive(Window))
                return FALSE;
            if (Action->modifiers & WAM_RESTORE_TO_MAXIMIZED)
                Window->Flags |= W32K_WINDOW_RESTORE_MAX;
            else if (Action->modifiers & (WAM_RESTORE_TO_NORMAL | WAM_RESTORE_TO_ARRANGED))
                Window->Flags &= ~W32K_WINDOW_RESTORE_MAX;
            break;
        case WPS_ARRANGED:
        case WPS_NORMAL:
            /* TODO: the arranged (snapped) state; until then an arranged window is restored to normal */
            if (Window->Style & (WS_MINIMIZE | WS_MAXIMIZE))
            {
                Window->Flags &= ~W32K_WINDOW_RESTORE_MAX;
                W32kShowWindow(Window, Activate ? SW_RESTORE : SW_SHOWNOACTIVATE);
            }
            break;
        default:
            ASSERT(FALSE);
            break;
    }
    return W32kWindowAlive(Window);
}

static
BOOLEAN
W32kApplyWindowActionLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ const WINDOW_ACTION *Action)
{
    UINT Flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE;
    RECT Rect, Monitor, Work, TargetMonitor, TargetWork;
    HWND InsertAfter = NULL;
    BOOLEAN Restored;

    ASSERT(W32kIsUserLockedExclusive());

    /* TODO: WAM_DPI, WAM_SCALED_TO_MONITOR and WAM_WORK_AREA, which need a DPI per window */
    /* FIXME: WAM_FRAME_BOUNDS takes the window rectangle as the visible bounds, with no invisible resize border */
    /* TODO: WAK_DISPLAY_CHANGE and WAK_SYSTEM_OPERATION, which only matter once actions are intercepted */
    if ((Action->kinds & WAK_PLACEMENT_STATE) && !W32kApplyPlacementState(Window, Action))
        return FALSE;

    Rect = Window->WindowRect;
    Restored = !(Window->Style & (WS_MINIMIZE | WS_MAXIMIZE));
    if (Action->kinds & WAK_NORMAL_RECT)
    {
        if (Restored)
        {
            Rect = Action->normalRect;
            Flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
        }
        else
        {
            Window->NormalRect = Action->normalRect;
            W32kUpdateWindowView(Window);
        }
    }
    if (Action->kinds & WAK_POSITION)
    {
        W32kOffsetRect(&Rect, Action->position.x - Rect.left, Action->position.y - Rect.top);
        Flags &= ~SWP_NOMOVE;
    }
    if (Action->kinds & WAK_SIZE)
    {
        Rect.right = Rect.left + Action->size.cx;
        Rect.bottom = Rect.top + Action->size.cy;
        Flags &= ~SWP_NOSIZE;
    }
    if ((Action->kinds & WAK_MOVE_TO_MONITOR) && Restored)
    {
        RECT Point = { Action->pointOnMonitor.x, Action->pointOnMonitor.y,
                       Action->pointOnMonitor.x + 1, Action->pointOnMonitor.y + 1 };

        if (W32kGetMonitorRectsLocked(&Rect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work) &&
            W32kGetMonitorRectsLocked(&Point, MONITOR_DEFAULTTONEAREST, &TargetMonitor, &TargetWork))
        {
            W32kOffsetRect(&Rect, TargetWork.left - Work.left, TargetWork.top - Work.top);
            W32kFitRectToWork(&Rect, &TargetWork);
            Flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
        }
    }
    if ((Action->kinds & WAK_FIT_TO_MONITOR) && Restored &&
        W32kGetMonitorRectsLocked(&Rect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work))
    {
        W32kFitRectToWork(&Rect, &Work);
        Flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
    }
    if (Action->kinds & WAK_INSERT_AFTER)
    {
        InsertAfter = Action->insertAfter;
        Flags &= ~SWP_NOZORDER;
        if (Action->modifiers & WAM_INSERT_AFTER_NO_OWNER)
            Flags |= SWP_NOOWNERZORDER;
    }
    if (Action->kinds & WAK_ACTIVATE)
    {
        Flags &= ~SWP_NOACTIVATE;
        if ((Action->modifiers & WAM_ACTIVATE_NO_ZORDER) && !(Action->kinds & WAK_INSERT_AFTER))
            Flags |= SWP_NOZORDER;
    }
    if (Action->kinds & WAK_VISIBILITY)
        Flags |= Action->visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW;

    if (Flags == (SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE))
        return TRUE;
    return W32kSetWindowPos(Window, InsertAfter, Rect.left, Rect.top, Rect.right - Rect.left,
                            Rect.bottom - Rect.top, Flags);
}

BOOL
NTAPI
NtUserApplyWindowAction(
    _In_ HWND Handle,
    _In_ WINDOW_ACTION *UserAction)
{
    W32K_THREAD_LOCK WindowLock;
    WINDOW_ACTION Action;
    PW32K_WINDOW Window;
    BOOLEAN Done;

    PAGED_CODE();

    _SEH2_TRY
    {
        ProbeForRead(UserAction, sizeof(*UserAction), sizeof(ULONG));
        Action = *UserAction;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    /* FIXME: the last error of an invalid action stands in until measured */
    if ((Action.kinds & ~W32K_WAK_VALID) || (Action.modifiers & ~W32K_WAM_VALID) ||
        ((Action.kinds & WAK_PLACEMENT_STATE) && (ULONG)Action.placementState > WPS_ARRANGED) ||
        ((Action.kinds & WAK_SIZE) && (Action.size.cx < 0 || Action.size.cy < 0)))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateProcessWindow(Handle, TRUE);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    Done = W32kApplyWindowActionLocked(Window, &Action);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return Done;
}

/* FIXME: the cursor point is taken as two coordinates, which keeps the argument slots equal on every architecture, until the shape is measured */
BOOL
NTAPI
NtUserEnterMoveSizeLoop(
    _In_ HWND Handle,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ MOVESIZE_OPERATION Operation)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    WPARAM Command;

    PAGED_CODE();

    if (Operation < MSO_SIZE_LEFT || Operation > MSO_MOVE)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    C_ASSERT(MSO_SIZE_LEFT == WMSZ_LEFT);
    C_ASSERT(MSO_SIZE_BOTTOMRIGHT == WMSZ_BOTTOMRIGHT);
    Command = Operation == MSO_MOVE ? SC_MOVE + HTCAPTION : SC_SIZE + Operation;

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    /* FIXME: the loop runs only on a window of the calling thread; the last error of another thread's window stands in until measured */
    if (Window->Thread != W32kGetCurrentThread() || !W32kIsTopLevelWindow(Window))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kThreadLock(Window, &WindowLock);
    W32kSendMessage(Window, WM_SYSCOMMAND, Command, MAKELPARAM(X, Y), FALSE);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return TRUE;
}
