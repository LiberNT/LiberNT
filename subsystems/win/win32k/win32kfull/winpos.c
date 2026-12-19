/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window positions: SetWindowPos, ShowWindow and the frame geometry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"

#define W32K_SWP_AGG_NOGEOMETRYCHANGE (SWP_NOSIZE | SWP_NOMOVE | W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE)
#define W32K_SWP_AGG_NOPOSCHANGE (W32K_SWP_AGG_NOGEOMETRYCHANGE | SWP_NOZORDER)
#define W32K_SWP_AGG_STATUSFLAGS (W32K_SWP_AGG_NOPOSCHANGE | SWP_FRAMECHANGED | SWP_HIDEWINDOW | SWP_SHOWWINDOW)
#define W32K_SWP_AGG_NOCLIENTCHANGE (W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE)
#define W32K_SWP_VALID_FLAGS 0xFFFF
#define W32K_SWP_NOT_DEFERRABLE (SWP_ASYNCWINDOWPOS | SWP_DEFERERASE | SWP_NOSENDCHANGING)
#define W32K_DEFER_DEFAULT_COUNT 8

typedef struct _W32K_DEFER_POS
{
    W32K_USER_OBJECT Header;
    ULONG Count;
    ULONG Capacity;
    PWINDOWPOS Positions;
} W32K_DEFER_POS, *PW32K_DEFER_POS;

VOID
W32kAdjustWindowRect(
    _Inout_ PRECT Rect,
    _In_ ULONG Style,
    _In_ BOOLEAN Menu,
    _In_ ULONG ExStyle)
{
    LONG Adjust = 0;

    if ((ExStyle & (WS_EX_STATICEDGE | WS_EX_DLGMODALFRAME)) == WS_EX_STATICEDGE)
        Adjust = 1;
    else if ((ExStyle & WS_EX_DLGMODALFRAME) || (Style & (WS_THICKFRAME | WS_DLGFRAME)))
        Adjust = 2;
    if (Style & WS_THICKFRAME)
        Adjust += W32K_CX_FRAME - W32K_CX_DLGFRAME;
    if ((Style & (WS_BORDER | WS_DLGFRAME)) || (ExStyle & WS_EX_DLGMODALFRAME))
        Adjust++;

    Rect->left -= Adjust;
    Rect->top -= Adjust;
    Rect->right += Adjust;
    Rect->bottom += Adjust;

    if ((Style & WS_CAPTION) == WS_CAPTION)
        Rect->top -= (ExStyle & WS_EX_TOOLWINDOW) ? W32K_CY_SMCAPTION : W32K_CY_CAPTION;
    if (Menu)
        Rect->top -= W32K_CY_MENU;
    if (ExStyle & WS_EX_CLIENTEDGE)
    {
        Rect->left -= W32K_CX_EDGE;
        Rect->top -= W32K_CX_EDGE;
        Rect->right += W32K_CX_EDGE;
        Rect->bottom += W32K_CX_EDGE;
    }
}

VOID
W32kOffsetWindowTree(
    _Inout_ PW32K_WINDOW Window,
    _In_ LONG Dx,
    _In_ LONG Dy)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    for (Entry = Window->Children.Flink; Entry != &Window->Children; Entry = Entry->Flink)
    {
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        W32kOffsetRect(&Child->WindowRect, Dx, Dy);
        W32kOffsetRect(&Child->ClientRect, Dx, Dy);
        W32kOffsetWindowTree(Child, Dx, Dy);
        W32kUpdateWindowView(Child);
    }
}

static
VOID
W32kParentOrigin(
    _In_ PW32K_WINDOW Window,
    _Out_ PLONG X,
    _Out_ PLONG Y)
{
    *X = (Window->Parent != NULL) ? Window->Parent->ClientRect.left : 0;
    *Y = (Window->Parent != NULL) ? Window->Parent->ClientRect.top : 0;
}

static
BOOLEAN
W32kIsFirstSibling(
    _In_ PW32K_WINDOW Window)
{
    return Window->Parent != NULL && Window->Parent->Children.Flink == &Window->SiblingLink;
}

static
BOOLEAN
W32kIsLastSibling(
    _In_ PW32K_WINDOW Window)
{
    return Window->Parent != NULL && Window->Parent->Children.Blink == &Window->SiblingLink;
}

static
BOOLEAN
W32kCheckInsertAfter(
    _In_ PW32K_WINDOW Window,
    _Inout_ PWINDOWPOS Pos,
    _Out_ PBOOLEAN Ignore)
{
    PW32K_WINDOW After;

    *Ignore = FALSE;
    if (Pos->flags & SWP_NOZORDER)
        return TRUE;

    if (Pos->hwndInsertAfter == (HWND)(ULONG_PTR)0xFFFF)
        Pos->hwndInsertAfter = HWND_TOPMOST;
    else if (Pos->hwndInsertAfter == (HWND)(ULONG_PTR)0xFFFE)
        Pos->hwndInsertAfter = HWND_NOTOPMOST;

    if (Pos->hwndInsertAfter == HWND_TOP || Pos->hwndInsertAfter == HWND_BOTTOM ||
        Pos->hwndInsertAfter == HWND_TOPMOST || Pos->hwndInsertAfter == HWND_NOTOPMOST)
        return TRUE;

    After = W32kValidateWindow(Pos->hwndInsertAfter);
    if (After == NULL || After->Parent == NULL)
        return FALSE;
    if (After->Parent != Window->Parent)
        *Ignore = TRUE;
    return TRUE;
}

static
VOID
W32kFixupPositionFlags(
    _In_ PW32K_WINDOW Window,
    _Inout_ PWINDOWPOS Pos,
    _In_ LPCRECT OldWindow)
{
    PW32K_WINDOW After;

    if (Pos->x < -32768)
        Pos->x = -32768;
    else if (Pos->x > 32767)
        Pos->x = 32767;
    if (Pos->y < -32768)
        Pos->y = -32768;
    else if (Pos->y > 32767)
        Pos->y = 32767;
    if (Pos->cx < 0)
        Pos->cx = 0;
    else if (Pos->cx > 32767)
        Pos->cx = 32767;
    if (Pos->cy < 0)
        Pos->cy = 0;
    else if (Pos->cy > 32767)
        Pos->cy = 32767;

    if (Window->Parent == NULL || !(Window->Parent->Style & WS_VISIBLE))
        Pos->flags |= SWP_NOREDRAW;

    if (Window->Style & WS_VISIBLE)
    {
        Pos->flags &= ~SWP_SHOWWINDOW;
    }
    else
    {
        Pos->flags &= ~SWP_HIDEWINDOW;
        if (!(Pos->flags & SWP_SHOWWINDOW))
            Pos->flags |= SWP_NOREDRAW;
    }

    if (OldWindow->right - OldWindow->left == Pos->cx && OldWindow->bottom - OldWindow->top == Pos->cy)
        Pos->flags |= SWP_NOSIZE;
    if (OldWindow->left == Pos->x && OldWindow->top == Pos->y)
        Pos->flags |= SWP_NOMOVE;

    if ((Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD &&
        !(Pos->flags & (SWP_NOACTIVATE | SWP_HIDEWINDOW)) &&
        ((Pos->flags & SWP_NOZORDER) ||
         (Pos->hwndInsertAfter != HWND_TOPMOST && Pos->hwndInsertAfter != HWND_NOTOPMOST)))
    {
        Pos->flags &= ~SWP_NOZORDER;
        Pos->hwndInsertAfter = HWND_TOP;
    }

    if (Pos->flags & SWP_NOZORDER)
        return;

    if (Pos->hwndInsertAfter == HWND_TOP || Pos->hwndInsertAfter == HWND_TOPMOST ||
        Pos->hwndInsertAfter == HWND_NOTOPMOST)
    {
        /* TODO: the topmost band: HWND_TOPMOST and HWND_NOTOPMOST move the window between bands */
        if (W32kIsFirstSibling(Window))
            Pos->flags |= SWP_NOZORDER;
    }
    else if (Pos->hwndInsertAfter == HWND_BOTTOM)
    {
        if (!(Window->ExStyle & WS_EX_TOPMOST) && W32kIsLastSibling(Window))
            Pos->flags |= SWP_NOZORDER;
    }
    else
    {
        After = W32kValidateWindow(Pos->hwndInsertAfter);
        if (After == Window ||
            (After != NULL && Window->SiblingLink.Blink == &After->SiblingLink))
            Pos->flags |= SWP_NOZORDER;
    }
}

BOOLEAN
W32kSetWindowPos(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK WindowLock;
    NCCALCSIZE_PARAMS Calc;
    WINDOWPOS CalcPos;
    WINDOWPOS Pos;
    RECT OldWindow;
    RECT OldClient;
    RECT NewWindow;
    RECT NewClient;
    LONG OriginX;
    LONG OriginY;
    LONG Dx;
    LONG Dy;
    UINT OriginalFlags = Flags;
    BOOLEAN Ignore;
    W32K_RGN OldVisible;
    RECT OldScreenWindow;
    RECT OldScreenClient;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE | W32K_WINDOW_KERNEL_DESTROYED))
        return FALSE;

    RtlZeroMemory(&Pos, sizeof(Pos));
    Pos.hwnd = W32kWindowHandle(Window);
    Pos.hwndInsertAfter = InsertAfter;
    Pos.x = X;
    Pos.y = Y;
    Pos.cx = Width;
    Pos.cy = Height;
    Pos.flags = Flags;

    if (!W32kCheckInsertAfter(Window, &Pos, &Ignore))
        return FALSE;
    if (Ignore)
        return TRUE;

    if (!(Pos.flags & SWP_NOMOVE))
    {
        Pos.x = max(min(Pos.x, 32767), -32768);
        Pos.y = max(min(Pos.y, 32767), -32768);
    }
    if (!(Pos.flags & SWP_NOSIZE))
    {
        Pos.cx = max(min(Pos.cx, 32767), 0);
        Pos.cy = max(min(Pos.cy, 32767), 0);
    }

    W32kThreadLock(Window, &WindowLock);

    if (!(Pos.flags & SWP_NOSENDCHANGING) &&
        !((Pos.flags & W32K_SWP_AGG_NOCLIENTCHANGE) && (Pos.flags & SWP_SHOWWINDOW)))
    {
        W32kSendMessage(Window, WM_WINDOWPOSCHANGING, 0, (LPARAM)&Pos, TRUE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        {
            W32kThreadUnlock(&WindowLock);
            return FALSE;
        }
    }

    W32kParentOrigin(Window, &OriginX, &OriginY);
    OldWindow = Window->WindowRect;
    OldClient = Window->ClientRect;
    W32kOffsetRect(&OldWindow, -OriginX, -OriginY);
    W32kOffsetRect(&OldClient, -OriginX, -OriginY);
    NewWindow = OldWindow;
    NewClient = OldClient;

    if (!(Pos.flags & SWP_NOSIZE))
    {
        /* TODO: the minimized size of a WS_MINIMIZE window */
        NewWindow.right = NewWindow.left + Pos.cx;
        NewWindow.bottom = NewWindow.top + Pos.cy;
    }
    if (!(Pos.flags & SWP_NOMOVE))
    {
        NewWindow.left = Pos.x;
        NewWindow.top = Pos.y;
        NewWindow.right += Pos.x - OldWindow.left;
        NewWindow.bottom += Pos.y - OldWindow.top;
        W32kOffsetRect(&NewClient, Pos.x - OldWindow.left, Pos.y - OldWindow.top);
    }
    Pos.flags |= W32K_SWP_NOCLIENTMOVE | W32K_SWP_NOCLIENTSIZE;

    if (Pos.flags & SWP_NOMOVE)
    {
        Pos.x = OldWindow.left;
        Pos.y = OldWindow.top;
    }
    if (Pos.flags & SWP_NOSIZE)
    {
        Pos.cx = OldWindow.right - OldWindow.left;
        Pos.cy = OldWindow.bottom - OldWindow.top;
    }
    W32kFixupPositionFlags(Window, &Pos, &OldWindow);

    if ((Pos.flags & (SWP_FRAMECHANGED | SWP_NOSIZE)) != SWP_NOSIZE)
    {
        Calc.rgrc[0] = NewWindow;
        Calc.rgrc[1] = OldWindow;
        Calc.rgrc[2] = OldClient;
        CalcPos = Pos;
        Calc.lppos = &CalcPos;
        /* TODO: the WVR_* result and CS_HREDRAW/CS_VREDRAW once windows repaint */
        W32kSendMessage(Window, WM_NCCALCSIZE, TRUE, (LPARAM)&Calc, TRUE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        {
            W32kThreadUnlock(&WindowLock);
            return FALSE;
        }
        NewClient = Calc.rgrc[0];
        if (NewClient.left != OldClient.left || NewClient.top != OldClient.top)
            Pos.flags &= ~W32K_SWP_NOCLIENTMOVE;
        if (NewClient.right - NewClient.left != OldClient.right - OldClient.left ||
            NewClient.bottom - NewClient.top != OldClient.bottom - OldClient.top)
            Pos.flags &= ~W32K_SWP_NOCLIENTSIZE;
    }
    else if (!(Pos.flags & SWP_NOMOVE) && (NewClient.left != OldClient.left || NewClient.top != OldClient.top))
    {
        Pos.flags &= ~W32K_SWP_NOCLIENTMOVE;
    }

    OldScreenWindow = Window->WindowRect;
    OldScreenClient = Window->ClientRect;
    if (!W32kGetWindowVisibleRegion(Window, DCX_WINDOW, &OldVisible))
        W32kRgnInitialize(&OldVisible);

    W32kParentOrigin(Window, &OriginX, &OriginY);
    W32kOffsetRect(&NewWindow, OriginX, OriginY);
    W32kOffsetRect(&NewClient, OriginX, OriginY);
    Dx = NewClient.left - Window->ClientRect.left;
    Dy = NewClient.top - Window->ClientRect.top;
    Window->WindowRect = NewWindow;
    Window->ClientRect = NewClient;
    if (Dx != 0 || Dy != 0)
        W32kOffsetWindowTree(Window, Dx, Dy);

    if (!(Pos.flags & SWP_NOZORDER) && Window->Parent != NULL)
        W32kLinkWindow(Window, Window->Parent, Pos.hwndInsertAfter);
    if (Pos.flags & SWP_SHOWWINDOW)
        Window->Style |= WS_VISIBLE;
    else if (Pos.flags & SWP_HIDEWINDOW)
        Window->Style &= ~WS_VISIBLE;
    W32kUpdateWindowView(Window);
    W32kInvalidateDces();
    W32kExposeWindowPos(Window, &OldScreenWindow, &OldScreenClient, &OldVisible, Pos.flags);
    W32kRgnFree(&OldVisible);
    if (Pos.flags & SWP_HIDEWINDOW)
        W32kHideWindowCaret(Window);
    else if (Pos.flags & SWP_SHOWWINDOW)
        W32kShowWindowCaret(Window);

    if (!(Pos.flags & (SWP_NOACTIVATE | SWP_HIDEWINDOW)))
    {
        if ((Window->Style & (WS_CHILD | WS_POPUP)) == WS_CHILD)
            W32kSendMessage(Window, WM_CHILDACTIVATE, 0, 0, FALSE);
        else if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            W32kActivateShownWindow(Window);
    }

    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) &&
        (Pos.flags & W32K_SWP_AGG_STATUSFLAGS) != W32K_SWP_AGG_NOPOSCHANGE &&
        !((OriginalFlags & W32K_SWP_AGG_NOCLIENTCHANGE) && (OriginalFlags & SWP_SHOWWINDOW)))
    {
        Pos.x = NewWindow.left - OriginX;
        Pos.y = NewWindow.top - OriginY;
        Pos.cx = NewWindow.right - NewWindow.left;
        Pos.cy = NewWindow.bottom - NewWindow.top;
        W32kSendMessage(Window, WM_WINDOWPOSCHANGED, 0, (LPARAM)&Pos, TRUE);
    }

    W32kThreadUnlock(&WindowLock);
    return TRUE;
}

static
BOOLEAN
W32kShowCommandChangesState(
    _In_ PW32K_WINDOW Window,
    _In_ INT Command)
{
    switch (Command)
    {
        case SW_SHOWMINNOACTIVE:
        case SW_MINIMIZE:
        case SW_FORCEMINIMIZE:
        case SW_SHOWMINIMIZED:
        case SW_SHOWMAXIMIZED:
            return TRUE;
        case SW_RESTORE:
        case SW_SHOWNORMAL:
        case SW_SHOWDEFAULT:
            return (Window->Style & (WS_MINIMIZE | WS_MAXIMIZE)) != 0;
        default:
            return FALSE;
    }
}

BOOLEAN
W32kShowWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Command)
{
    BOOLEAN WasVisible = (Window->Style & WS_VISIBLE) != 0;
    BOOLEAN Show = (Command != SW_HIDE);
    UINT Flags = 0;
    RECT Client;
    LONG OriginX;
    LONG OriginY;
    WPARAM SizeType;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (W32kShowCommandChangesState(Window, Command) && W32kIsHooked(WH_CBT) &&
        (W32kCallHooks(WH_CBT, HCBT_MINMAX, (WPARAM)W32kWindowHandle(Window), Command, NULL, 0, NULL, 0) != 0 ||
         (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)))
        return WasVisible;

    switch (Command)
    {
        case SW_HIDE:
            if (!WasVisible)
                return FALSE;
            /* TODO: activation: only a window other than the active one keeps SWP_NOACTIVATE and SWP_NOZORDER */
            Flags |= SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER;
            break;
        case SW_SHOWMINNOACTIVE:
        case SW_MINIMIZE:
        case SW_FORCEMINIMIZE:
        case SW_SHOWMINIMIZED:
        case SW_SHOWMAXIMIZED:
            /* FIXME: minimizing and maximizing only show the window; the placement state machine is not done */
            Flags |= SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            if (Command == SW_SHOWMINNOACTIVE || Command == SW_MINIMIZE || Command == SW_FORCEMINIMIZE)
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            break;
        case SW_SHOWNA:
            Flags |= SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            if (Window->Style & WS_CHILD)
                Flags |= SWP_NOZORDER;
            break;
        case SW_SHOW:
            if (WasVisible)
                return TRUE;
            Flags |= SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            break;
        case SW_SHOWNOACTIVATE:
            Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            Flags |= SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            break;
        case SW_RESTORE:
        case SW_SHOWNORMAL:
        case SW_SHOWDEFAULT:
            /* TODO: restoring a minimized or maximized window to its normal placement */
            Flags |= SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            break;
        default:
            return WasVisible;
    }

    if ((Show != WasVisible || Command == SW_SHOWNA) && Command != SW_SHOWMAXIMIZED)
    {
        W32kSendMessage(Window, WM_SHOWWINDOW, Show, 0, FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
    }

    if (Window->Style & WS_CHILD)
        Flags |= SWP_NOACTIVATE | SWP_NOZORDER;

    if ((Window->Style & WS_CHILD) && Window->Parent != NULL && !(Window->Parent->Style & WS_VISIBLE) &&
        (Flags & SWP_NOSIZE) && (Flags & SWP_NOMOVE))
    {
        if (Show)
            Window->Style |= WS_VISIBLE;
        else
            Window->Style &= ~WS_VISIBLE;
        W32kUpdateWindowView(Window);
        W32kInvalidateDces();
        if (!Show)
            W32kValidateWindowTree(Window);
    }
    else
    {
        W32kSetWindowPos(Window, HWND_TOP, 0, 0, 0, 0, Flags);
    }
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return WasVisible;
    if (Command == SW_HIDE)
        W32kRevertFocus(Window);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return WasVisible;

    if (Window->Flags & W32K_WINDOW_NEED_SIZE)
    {
        Window->Flags &= ~W32K_WINDOW_NEED_SIZE;
        W32kParentOrigin(Window, &OriginX, &OriginY);
        Client = Window->ClientRect;
        W32kOffsetRect(&Client, -OriginX, -OriginY);
        SizeType = (Window->Style & WS_MAXIMIZE) ? SIZE_MAXIMIZED : SIZE_RESTORED;
        if (Window->Style & WS_MINIMIZE)
            W32kSendMessage(Window, WM_SIZE, SIZE_MINIMIZED, 0, FALSE);
        else
            W32kSendMessage(Window, WM_SIZE, SizeType, MAKELONG(Client.right - Client.left, Client.bottom - Client.top),
                            FALSE);
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            W32kSendMessage(Window, WM_MOVE, 0, MAKELONG(Client.left, Client.top), FALSE);
    }
    return WasVisible;
}

BOOL
NTAPI
NtUserSetWindowPos(
    _In_ HWND Handle,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags)
{
    PW32K_WINDOW Window;
    BOOLEAN Done;

    PAGED_CODE();

    if (Flags & ~W32K_SWP_VALID_FLAGS)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    Done = W32kSetWindowPos(Window, InsertAfter, X, Y, Width, Height,
                            Flags & ~(W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE | W32K_SWP_STATECHANGED));
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserMoveWindow(
    _In_ HWND Handle,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ BOOL Repaint)
{
    return NtUserSetWindowPos(Handle, NULL, X, Y, Width, Height,
                              SWP_NOZORDER | SWP_NOACTIVATE | (Repaint ? 0 : SWP_NOREDRAW));
}

BOOL
NTAPI
NtUserShowWindow(
    _In_ HWND Handle,
    _In_ INT Command)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    BOOLEAN WasVisible;

    PAGED_CODE();

    if (Command < 0 || Command > SW_MAX)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
    {
        W32kLeaveUser();
        return (Window->Style & WS_VISIBLE) != 0;
    }
    W32kThreadLock(Window, &WindowLock);
    WasVisible = W32kShowWindow(Window, Command);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return WasVisible;
}

static
VOID
NTAPI
W32kDeferPosCleanup(
    _Inout_ PW32K_USER_OBJECT Object)
{
    PW32K_DEFER_POS Defer = CONTAINING_RECORD(Object, W32K_DEFER_POS, Header);

    PAGED_CODE();
    ASSERT(Defer->Count <= Defer->Capacity);

    if (Defer->Positions != NULL)
        ExFreePoolWithTag(Defer->Positions, W32K_TAG_DEFERPOS);
    Defer->Positions = NULL;
    Defer->Count = 0;
    Defer->Capacity = 0;
}

VOID
W32kInitializeWindowPositions(VOID)
{
    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kRegisterUserCleanup(W32kUserWindowPos, W32kDeferPosCleanup);
}

static
PW32K_DEFER_POS
W32kValidateDeferPos(
    _In_opt_ HDWP Handle)
{
    PW32K_DEFER_POS Defer;
    PW32K_THREAD Owner;

    ASSERT(W32kIsUserLockedExclusive());

    Defer = W32kValidateUserHandle(Handle, W32kUserWindowPos);
    if (Defer == NULL)
    {
        W32kSetLastError(ERROR_INVALID_DWP_HANDLE);
        return NULL;
    }
    Owner = Defer->Header.Owner;
    ASSERT(Owner != NULL);
    if (PsGetThreadProcess(Owner->Thread) != PsGetCurrentProcess())
    {
        /* TODO: the error Windows gives for a deferred position handle of another process */
        W32kSetLastError(ERROR_INVALID_DWP_HANDLE);
        return NULL;
    }
    ASSERT(Defer->Count <= Defer->Capacity);
    ASSERT(Defer->Positions != NULL);
    return Defer;
}

HDWP
NTAPI
NtUserBeginDeferWindowPos(
    _In_ INT Count)
{
    PW32K_THREAD W32Thread;
    PW32K_DEFER_POS Defer;
    PWINDOWPOS Positions;
    HANDLE Handle;

    PAGED_CODE();

    if (Count < 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (Count == 0)
        Count = W32K_DEFER_DEFAULT_COUNT;
    if ((ULONG)Count > MAXULONG / sizeof(WINDOWPOS))
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    Positions = ExAllocatePoolZero(PagedPool, (SIZE_T)Count * sizeof(WINDOWPOS), W32K_TAG_DEFERPOS);
    if (Positions == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }

    W32kEnterUserExclusive();
    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Positions, W32K_TAG_DEFERPOS);
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return NULL;
    }
    Defer = W32kCreateUserObject(W32kUserWindowPos, sizeof(*Defer), W32Thread, &Handle);
    if (Defer == NULL)
    {
        W32kLeaveUser();
        ExFreePoolWithTag(Positions, W32K_TAG_DEFERPOS);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    Defer->Count = 0;
    Defer->Capacity = (ULONG)Count;
    Defer->Positions = Positions;
    W32kLeaveUser();
    return (HDWP)Handle;
}

static
VOID
W32kMergeDeferredPosition(
    _Inout_ PWINDOWPOS Target,
    _In_ const WINDOWPOS *Source)
{
    UINT Flags = Source->flags;

    if (!(Flags & SWP_NOZORDER))
        Target->hwndInsertAfter = Source->hwndInsertAfter;
    if (!(Flags & SWP_NOMOVE))
    {
        Target->x = Source->x;
        Target->y = Source->y;
    }
    if (!(Flags & SWP_NOSIZE))
    {
        Target->cx = Source->cx;
        Target->cy = Source->cy;
    }
    Target->flags &= Flags | ~(SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOREDRAW | SWP_NOACTIVATE |
                               SWP_NOCOPYBITS | SWP_NOOWNERZORDER);
    Target->flags |= Flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW | SWP_FRAMECHANGED);
}

static
BOOLEAN
W32kGrowDeferPos(
    _Inout_ PW32K_DEFER_POS Defer)
{
    PWINDOWPOS Positions;
    ULONG Capacity;

    PAGED_CODE();
    ASSERT(Defer->Count == Defer->Capacity);
    ASSERT(Defer->Capacity != 0);

    if (Defer->Capacity > MAXULONG / 2 / sizeof(WINDOWPOS))
        return FALSE;
    Capacity = Defer->Capacity * 2;
    Positions = ExAllocatePoolZero(PagedPool, (SIZE_T)Capacity * sizeof(WINDOWPOS), W32K_TAG_DEFERPOS);
    if (Positions == NULL)
        return FALSE;
    RtlCopyMemory(Positions, Defer->Positions, (SIZE_T)Defer->Count * sizeof(WINDOWPOS));
    ExFreePoolWithTag(Defer->Positions, W32K_TAG_DEFERPOS);
    Defer->Positions = Positions;
    Defer->Capacity = Capacity;
    return TRUE;
}

HDWP
NTAPI
NtUserDeferWindowPosAndBand(
    _In_ HDWP DeferHandle,
    _In_ HWND Handle,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags,
    _In_ UINT Band,
    _In_ UINT Reserved)
{
    PW32K_DEFER_POS Defer;
    PW32K_WINDOW Window;
    WINDOWPOS Pos;
    ULONG Index;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Band);
    UNREFERENCED_PARAMETER(Reserved);

    W32kEnterUserExclusive();
    Defer = W32kValidateDeferPos(DeferHandle);
    if (Defer == NULL)
    {
        W32kLeaveUser();
        return NULL;
    }
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || (Window->Flags & W32K_WINDOW_DESKTOP))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return NULL;
    }
    if ((Flags & ~W32K_SWP_VALID_FLAGS) || (Flags & W32K_SWP_NOT_DEFERRABLE))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    Pos.hwnd = (HWND)Window->Header.Handle;
    Pos.hwndInsertAfter = InsertAfter;
    Pos.x = X;
    Pos.y = Y;
    Pos.cx = Width;
    Pos.cy = Height;
    Pos.flags = Flags;

    for (Index = 0; Index < Defer->Count; Index++)
    {
        if (Defer->Positions[Index].hwnd == Pos.hwnd)
        {
            W32kMergeDeferredPosition(&Defer->Positions[Index], &Pos);
            W32kLeaveUser();
            return DeferHandle;
        }
    }
    if (Defer->Count == Defer->Capacity && !W32kGrowDeferPos(Defer))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return NULL;
    }
    ASSERT(Defer->Count < Defer->Capacity);
    Defer->Positions[Defer->Count++] = Pos;
    W32kLeaveUser();
    return DeferHandle;
}

BOOL
NTAPI
NtUserEndDeferWindowPosEx(
    _In_ HDWP DeferHandle,
    _In_ BOOL Async)
{
    PW32K_DEFER_POS Defer;
    PW32K_WINDOW Window;
    PWINDOWPOS Positions;
    ULONG Count, Index;

    PAGED_CODE();

    /* TODO: the asynchronous end that posts each position to its window's thread */
    UNREFERENCED_PARAMETER(Async);

    W32kEnterUserExclusive();
    Defer = W32kValidateDeferPos(DeferHandle);
    if (Defer == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Positions = Defer->Positions;
    Count = Defer->Count;
    Defer->Positions = NULL;
    Defer->Count = 0;
    Defer->Capacity = 0;
    W32kDestroyUserObject(Defer);

    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Positions[Index].hwnd);
        if (Window == NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
            continue;
        W32kSetWindowPos(Window, Positions[Index].hwndInsertAfter, Positions[Index].x, Positions[Index].y,
                         Positions[Index].cx, Positions[Index].cy,
                         Positions[Index].flags & ~(W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE | W32K_SWP_STATECHANGED));
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Positions, W32K_TAG_DEFERPOS);
    return TRUE;
}
