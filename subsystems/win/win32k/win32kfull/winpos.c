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

/* The client coordinates of a WS_EX_LAYOUTRTL window run leftwards from the right edge of its client area */
static
BOOLEAN
W32kIsMirroredWindow(
    _In_opt_ PW32K_WINDOW Window)
{
    return Window != NULL && (Window->ExStyle & WS_EX_LAYOUTRTL) != 0;
}

static
VOID
W32kMirrorRect(
    _In_ LONG Axis,
    _Inout_ PRECT Rect)
{
    LONG Left = Rect->left;

    Rect->left = Axis - Rect->right;
    Rect->right = Axis - Left;
}

VOID
W32kClientToScreenPoint(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PPOINT Point)
{
    /* FIXME: a point maps to right - x, as rectangle edges do; whether Windows maps it to right - 1 - x is not measured */
    if (Window == NULL)
        return;
    if (W32kIsMirroredWindow(Window))
        Point->x = Window->ClientRect.right - Point->x;
    else
        Point->x += Window->ClientRect.left;
    Point->y += Window->ClientRect.top;
}

VOID
W32kScreenToClientPoint(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PPOINT Point)
{
    if (Window == NULL)
        return;
    if (W32kIsMirroredWindow(Window))
        Point->x = Window->ClientRect.right - Point->x;
    else
        Point->x -= Window->ClientRect.left;
    Point->y -= Window->ClientRect.top;
}

VOID
W32kClientToScreenRect(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    if (Window == NULL)
        return;
    if (W32kIsMirroredWindow(Window))
        W32kMirrorRect(Window->ClientRect.right, Rect);
    else
        W32kOffsetRect(Rect, Window->ClientRect.left, 0);
    W32kOffsetRect(Rect, 0, Window->ClientRect.top);
}

VOID
W32kScreenToClientRect(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    if (Window == NULL)
        return;
    if (W32kIsMirroredWindow(Window))
        W32kMirrorRect(Window->ClientRect.right, Rect);
    else
        W32kOffsetRect(Rect, -Window->ClientRect.left, 0);
    W32kOffsetRect(Rect, 0, -Window->ClientRect.top);
}

VOID
W32kClientToScreenRgn(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    if (Window == NULL)
        return;
    if (W32kIsMirroredWindow(Window))
        W32kRgnMirror(Region, Window->ClientRect.right);
    else
        W32kRgnOffset(Region, Window->ClientRect.left, 0);
    W32kRgnOffset(Region, 0, Window->ClientRect.top);
}

VOID
W32kScreenToClientRgn(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    if (Window == NULL)
        return;
    if (W32kIsMirroredWindow(Window))
        W32kRgnMirror(Region, Window->ClientRect.right);
    else
        W32kRgnOffset(Region, -Window->ClientRect.left, 0);
    W32kRgnOffset(Region, 0, -Window->ClientRect.top);
}

/* Between the client coordinates of an application and the unmirrored client offsets the update regions keep */
VOID
W32kMirrorClientRect(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    if (W32kIsMirroredWindow(Window))
        W32kMirrorRect(Window->ClientRect.right - Window->ClientRect.left, Rect);
}

VOID
W32kMirrorClientRgn(
    _In_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    if (W32kIsMirroredWindow(Window))
        W32kRgnMirror(Region, Window->ClientRect.right - Window->ClientRect.left);
}

VOID
W32kParentToScreenRect(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    W32kClientToScreenRect(Window->Parent, Rect);
}

VOID
W32kScreenToParentRect(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    W32kScreenToClientRect(Window->Parent, Rect);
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

/* Whether HWND_TOP leaves the window where it is: at the top of its band, and not below its own topmost owner */
static
BOOLEAN
W32kIsTopOfBand(
    _In_ PW32K_WINDOW Window)
{
    PW32K_WINDOW Sibling;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    if (Window->Parent == NULL)
        return FALSE;
    if (W32kIsFirstSibling(Window))
        return TRUE;
    if (Window->ExStyle & WS_EX_TOPMOST)
        return FALSE;
    for (Entry = Window->Parent->Children.Flink; Entry != &Window->SiblingLink; Entry = Entry->Flink)
    {
        Sibling = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (!(Sibling->ExStyle & WS_EX_TOPMOST) || Sibling == Window->Owner)
            return FALSE;
    }
    return TRUE;
}

static
BOOLEAN
W32kIsDesktopChild(
    _In_ PW32K_WINDOW Window)
{
    return !(Window->Style & WS_CHILD) && Window->Parent != NULL && (Window->Parent->Flags & W32K_WINDOW_DESKTOP);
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

    if (W32kIsShellWindow(Window))
        Pos->hwndInsertAfter = HWND_BOTTOM;

    if (Pos->hwndInsertAfter == HWND_TOPMOST)
    {
        if ((Window->ExStyle & WS_EX_TOPMOST) && W32kIsFirstSibling(Window))
            Pos->flags |= SWP_NOZORDER;
    }
    else if (Pos->hwndInsertAfter == HWND_NOTOPMOST)
    {
        if (!(Window->ExStyle & WS_EX_TOPMOST))
            Pos->flags |= SWP_NOZORDER;
    }
    else if (Pos->hwndInsertAfter == HWND_TOP)
    {
        if (W32kIsTopOfBand(Window))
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

/* Each sibling moves at most once for the owned windows of one move, which bounds the walks below */
static
ULONG
W32kCountSiblings(
    _In_ PW32K_WINDOW Parent)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
        Count++;
    return Count;
}

/* An owned window stays above its owner: the window moves no lower than just above its owner */
static
HWND
W32kAboveOwner(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HWND After)
{
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW Sibling;
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Owner == NULL || After == HWND_TOPMOST || After == HWND_BOTTOM ||
        (After == HWND_TOP && (Window->ExStyle & WS_EX_TOPMOST)))
    {
        return After;
    }
    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
    {
        Sibling = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Sibling == Window->Owner)
        {
            if (Entry->Blink == &Parent->Children)
                return (Sibling->ExStyle & WS_EX_TOPMOST) ? HWND_TOPMOST : HWND_TOP;
            return W32kWindowHandle(CONTAINING_RECORD(Entry->Blink, W32K_WINDOW, SiblingLink));
        }
        if (After == HWND_TOP || After == HWND_NOTOPMOST)
        {
            if (!(Sibling->ExStyle & WS_EX_TOPMOST))
                break;
        }
        else if (W32kWindowHandle(Sibling) == After)
        {
            break;
        }
    }
    return After;
}

/* The owned windows between the new place of a window and its old place move above it first */
static
HWND
W32kPlaceOwnedWindows(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HWND After)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW Sibling, Owned;
    PLIST_ENTRY Entry;
    ULONG Moves = 0;
    ULONG Limit;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsDesktopChild(Window));

    Limit = W32kCountSiblings(Parent);

    After = W32kAboveOwner(Window, After);
    if (After == HWND_BOTTOM)
        return After;

    Entry = Parent->Children.Flink;
    if ((After == HWND_TOP && !(Window->ExStyle & WS_EX_TOPMOST)) || After == HWND_NOTOPMOST)
    {
        while (Entry != &Parent->Children &&
               (CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink)->ExStyle & WS_EX_TOPMOST))
        {
            Entry = Entry->Flink;
        }
    }
    else if (After != HWND_TOP && After != HWND_TOPMOST)
    {
        for (; Entry != &Parent->Children; Entry = Entry->Flink)
        {
            Sibling = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
            if (W32kWindowHandle(Sibling) == After)
                break;
            /* A window that moves down leaves its owned windows above it */
            if (Sibling == Window)
                return After;
        }
    }

    while (Entry != &Parent->Children && Entry != &Window->SiblingLink && Moves < Limit)
    {
        Owned = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Owned->Owner != Window || (Owned->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        {
            Entry = Entry->Flink;
            continue;
        }
        W32kThreadLock(Owned, &Lock);
        W32kSetWindowPos(Owned, After, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Moves++;
        if ((Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || (Owned->Flags & W32K_WINDOW_KERNEL_DESTROYED) ||
            Owned->Parent != Parent)
        {
            W32kThreadUnlock(&Lock);
            break;
        }
        After = W32kWindowHandle(Owned);
        Entry = Owned->SiblingLink.Flink;
        W32kThreadUnlock(&Lock);
    }
    return After;
}

/* A window made topmost makes its owned windows topmost; made non-topmost, its owners and owned windows too */
static
VOID
W32kPropagateTopmost(
    _In_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Parent = Window->Parent;
    PW32K_WINDOW Related;
    PLIST_ENTRY Entry;
    BOOLEAN Topmost = (Window->ExStyle & WS_EX_TOPMOST) != 0;
    ULONG Pass, Limit;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kIsDesktopChild(Window));

    Limit = W32kCountSiblings(Parent);

    if (!Topmost && Window->Owner != NULL && (Window->Owner->ExStyle & WS_EX_TOPMOST) &&
        !(Window->Owner->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        Related = Window->Owner;
        W32kThreadLock(Related, &Lock);
        W32kSetWindowPos(Related, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        W32kThreadUnlock(&Lock);
    }
    for (Pass = 0; Pass < Limit; Pass++)
    {
        if ((Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || Window->Parent != Parent)
            return;
        Related = NULL;
        for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
        {
            Related = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
            if (Related->Owner == Window && !(Related->Flags & W32K_WINDOW_KERNEL_DESTROYED) &&
                ((Related->ExStyle & WS_EX_TOPMOST) != 0) != Topmost)
            {
                break;
            }
            Related = NULL;
        }
        if (Related == NULL)
            return;
        W32kThreadLock(Related, &Lock);
        W32kSetWindowPos(Related, Topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        W32kThreadUnlock(&Lock);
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
    LONG Dx;
    LONG Dy;
    UINT OriginalFlags = Flags;
    BOOLEAN Ignore;
    BOOLEAN WasTopmost = (Window->ExStyle & WS_EX_TOPMOST) != 0;
    BOOLEAN MakeTopmost = FALSE;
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

    if (!(Pos.flags & SWP_NOZORDER) && W32kIsDesktopChild(Window))
    {
        MakeTopmost = Pos.hwndInsertAfter == HWND_TOPMOST;
        Pos.hwndInsertAfter = W32kPlaceOwnedWindows(Window, Pos.hwndInsertAfter);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        {
            W32kThreadUnlock(&WindowLock);
            return FALSE;
        }
        WasTopmost = (Window->ExStyle & WS_EX_TOPMOST) != 0;
    }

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

    OldWindow = Window->WindowRect;
    OldClient = Window->ClientRect;
    W32kScreenToParentRect(Window, &OldWindow);
    W32kScreenToParentRect(Window, &OldClient);
    NewWindow = OldWindow;
    NewClient = OldClient;

    if (!(Pos.flags & SWP_NOSIZE))
    {
        if (Window->Style & WS_MINIMIZE)
        {
            NewWindow.right = NewWindow.left + W32kGetSystemMetric(SM_CXMINIMIZED);
            NewWindow.bottom = NewWindow.top + W32kGetSystemMetric(SM_CYMINIMIZED);
        }
        else
        {
            NewWindow.right = NewWindow.left + Pos.cx;
            NewWindow.bottom = NewWindow.top + Pos.cy;
        }
    }
    if (!(Pos.flags & SWP_NOMOVE))
    {
        /* A minimized top-level window parked off screen stays there */
        if ((Window->Style & WS_MINIMIZE) && OldWindow.left <= -32000 && OldWindow.top <= -32000 &&
            (Window->Parent == NULL || (Window->Parent->Flags & W32K_WINDOW_DESKTOP)))
        {
            Pos.x = -32000;
            Pos.y = -32000;
        }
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

    W32kParentToScreenRect(Window, &NewWindow);
    W32kParentToScreenRect(Window, &NewClient);
    if (W32kIsMirroredWindow(Window))
        Dx = NewClient.right - Window->ClientRect.right;
    else
        Dx = NewClient.left - Window->ClientRect.left;
    Dy = NewClient.top - Window->ClientRect.top;
    Window->WindowRect = NewWindow;
    Window->ClientRect = NewClient;
    if (Dx != 0 || Dy != 0)
        W32kOffsetWindowTree(Window, Dx, Dy);

    if (!(Pos.flags & SWP_NOZORDER) && Window->Parent != NULL)
    {
        W32kLinkWindow(Window, Window->Parent, Pos.hwndInsertAfter);
        /* Placed right after its owned windows, which went topmost first */
        if (MakeTopmost && (W32kIsFirstSibling(Window) ||
                            (CONTAINING_RECORD(Window->SiblingLink.Blink, W32K_WINDOW, SiblingLink)->ExStyle &
                             WS_EX_TOPMOST)))
        {
            Window->ExStyle |= WS_EX_TOPMOST;
        }
    }
    if (Pos.flags & SWP_SHOWWINDOW)
    {
        Window->Style |= WS_VISIBLE;
    }
    else if (Pos.flags & SWP_HIDEWINDOW)
    {
        W32kCompositionWindowHiding(Window);
        Window->Style &= ~WS_VISIBLE;
    }
    W32kUpdateWindowView(Window);
    W32kInvalidateDces();
    W32kExposeWindowPos(Window, &OldScreenWindow, &OldScreenClient, &OldVisible, Pos.flags);
    W32kRgnFree(&OldVisible);
    if (Pos.flags & SWP_HIDEWINDOW)
    {
        W32kNotifyWinEvent(EVENT_OBJECT_HIDE, Window, OBJID_WINDOW, 0);
        if (W32kWindowAlive(Window))
            W32kHideWindowCaret(Window);
        if (W32kWindowAlive(Window) && !(Window->Flags & W32K_WINDOW_DESTROYING) && W32kIsTaskWindow(Window))
            W32kShellNotifyWindow(Window, HSHELL_WINDOWDESTROYED, 0, FALSE);
    }
    else if (Pos.flags & SWP_SHOWWINDOW)
    {
        W32kNotifyWinEvent(EVENT_OBJECT_SHOW, Window, OBJID_WINDOW, 0);
        if (W32kWindowAlive(Window))
            W32kShowWindowCaret(Window);
        if (W32kWindowAlive(Window) && W32kIsTaskWindow(Window))
        {
            W32kShellNotifyWindow(Window, HSHELL_WINDOWCREATED, 0, FALSE);
            if (W32kWindowAlive(Window) && W32kThreadInput(Window->Thread) != NULL &&
                (PW32K_WINDOW)W32kThreadInput(Window->Thread)->Active == Window)
            {
                W32kShellNotifyActivated(Window);
            }
        }
    }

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
        W32kScreenToParentRect(Window, &NewWindow);
        Pos.x = NewWindow.left;
        Pos.y = NewWindow.top;
        Pos.cx = NewWindow.right - NewWindow.left;
        Pos.cy = NewWindow.bottom - NewWindow.top;
        W32kSendMessage(Window, WM_WINDOWPOSCHANGED, 0, (LPARAM)&Pos, TRUE);
    }
    if (W32kWindowAlive(Window) && (Pos.flags & (SWP_NOSIZE | SWP_NOMOVE | SWP_FRAMECHANGED)) != (SWP_NOSIZE | SWP_NOMOVE))
        W32kNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, Window, OBJID_WINDOW, 0);
    if (W32kWindowAlive(Window) && W32kIsDesktopChild(Window) &&
        WasTopmost != ((Window->ExStyle & WS_EX_TOPMOST) != 0))
    {
        W32kPropagateTopmost(Window);
    }

    W32kThreadUnlock(&WindowLock);
    return TRUE;
}

#define W32K_PLACE_MIN 0x0001
#define W32K_PLACE_MAX 0x0002
#define W32K_PLACE_RECT 0x0004
#define W32K_MINIMIZED_PARK (-32000)

static
BOOLEAN
W32kIsTopLevelPlacement(
    _In_ PW32K_WINDOW Window)
{
    return Window->Parent == NULL || (Window->Parent->Flags & W32K_WINDOW_DESKTOP);
}

static
BOOLEAN
W32kIsEmptyPoint(
    _In_ POINT Point)
{
    return Point.x == -1 && Point.y == -1;
}

static
BOOLEAN
W32kRectsOverlap(
    _In_ const RECT *First,
    _In_ const RECT *Second)
{
    return First->left < Second->right && Second->left < First->right && First->top < Second->bottom &&
           Second->top < First->bottom;
}

BOOLEAN
W32kIsWindowShown(
    _In_ PW32K_WINDOW Window)
{
    for (; Window != NULL; Window = Window->Parent)
    {
        if (!(Window->Style & WS_VISIBLE))
            return FALSE;
        if (Window->Flags & W32K_WINDOW_DESKTOP)
            return TRUE;
    }
    return TRUE;
}

VOID
W32kGetWindowParentRect(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    *Rect = Window->WindowRect;
    W32kScreenToParentRect(Window, Rect);
}

static
VOID
W32kGetWindowMonitorRects(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Monitor,
    _Out_ PRECT Work)
{
    RECT Rect = Window->WindowRect;

    /* A minimized window belongs to the monitor of its restored rectangle */
    if (Window->Style & WS_MINIMIZE)
    {
        Rect = Window->NormalRect;
        W32kParentToScreenRect(Window, &Rect);
    }
    W32kGetMonitorRectsLocked(&Rect, MONITOR_DEFAULTTOPRIMARY, Monitor, Work);
}

static
VOID
W32kGetPrimaryMonitorRect(
    _Out_ PRECT Monitor)
{
    static const RECT Origin = {0, 0, 1, 1};
    RECT Work;

    /* The primary monitor is the one at the origin of the virtual screen */
    W32kGetMonitorRectsLocked(&Origin, MONITOR_DEFAULTTOPRIMARY, Monitor, &Work);
}

static
VOID
W32kGetMaximizedRect(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    RECT Work;

    W32kGetWindowMonitorRects(Window, Rect, &Work);
    if ((Window->Style & WS_MAXIMIZEBOX) && (Window->Style & WS_CAPTION) == WS_CAPTION &&
        !(Window->Style & WS_CHILD))
        *Rect = Work;
}

static
VOID
W32kUpdateMaximizedPosition(
    _Inout_ PW32K_WINDOW Window)
{
    RECT Monitor;
    RECT Work = {0, 0, 0, 0};

    if (!W32kIsTopLevelPlacement(Window))
        return;
    if (!(Window->Style & WS_MAXIMIZE))
    {
        Window->MaxPosition.x = Window->MaxPosition.y = -1;
        return;
    }
    if (!(Window->Style & WS_MINIMIZE))
        W32kGetWindowMonitorRects(Window, &Monitor, &Work);
    /* A maximized top-level window that covers the work area of its monitor forgets its maximized position */
    if (Window->WindowRect.left <= Work.left && Window->WindowRect.top <= Work.top &&
        Window->WindowRect.right >= Work.right && Window->WindowRect.bottom >= Work.bottom)
        Window->MaxPosition.x = Window->MaxPosition.y = -1;
}

MINMAXINFO
W32kGetMinMaxInfo(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    MINMAXINFO MinMax;
    RECT Rect;
    RECT Maximized;
    RECT Primary;
    ULONG Style = Window->Style;
    ULONG AdjustedStyle;
    LONG XInc;
    LONG YInc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&MinMax, sizeof(MinMax));
    MinMax.ptReserved.x = Window->WindowRect.left;
    MinMax.ptReserved.y = Window->WindowRect.top;

    AdjustedStyle = ((Style & WS_CAPTION) == WS_CAPTION) ? (Style & ~WS_BORDER) : Style;
    Rect.left = Rect.top = 0;
    Rect.right = (Window->Parent != NULL) ? Window->Parent->ClientRect.right - Window->Parent->ClientRect.left : 0;
    Rect.bottom = (Window->Parent != NULL) ? Window->Parent->ClientRect.bottom - Window->Parent->ClientRect.top : 0;
    W32kAdjustWindowRect(&Rect, AdjustedStyle, (Style & WS_POPUP) && W32kWindowMenuHandle(Window) != NULL,
                         Window->ExStyle);
    XInc = -Rect.left;
    YInc = -Rect.top;

    MinMax.ptMaxSize.x = Rect.right - Rect.left;
    MinMax.ptMaxSize.y = Rect.bottom - Rect.top;
    if ((Style & (WS_DLGFRAME | WS_BORDER)) && !(Window->ExStyle & WS_EX_TOOLWINDOW))
    {
        MinMax.ptMinTrackSize.x = W32kGetSystemMetric(SM_CXMINTRACK);
        MinMax.ptMinTrackSize.y = W32kGetSystemMetric(SM_CYMINTRACK);
    }
    else
    {
        MinMax.ptMinTrackSize.x = 2 * XInc;
        MinMax.ptMinTrackSize.y = 2 * YInc;
    }
    MinMax.ptMaxTrackSize.x = W32kGetSystemMetric(SM_CXMAXTRACK);
    MinMax.ptMaxTrackSize.y = W32kGetSystemMetric(SM_CYMAXTRACK);
    MinMax.ptMaxPosition.x = -XInc;
    MinMax.ptMaxPosition.y = -YInc;
    if (!W32kIsEmptyPoint(Window->MaxPosition))
        MinMax.ptMaxPosition = Window->MaxPosition;

    W32kThreadLock(Window, &Lock);
    W32kSendMessage(Window, WM_GETMINMAXINFO, 0, (LPARAM)&MinMax, TRUE);
    W32kThreadUnlock(&Lock);
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return MinMax;

    /* Values the application left alone follow the monitor of the window */
    W32kGetMaximizedRect(Window, &Maximized);
    W32kGetPrimaryMonitorRect(&Primary);
    if (MinMax.ptMaxSize.x == (Primary.right - Primary.left) + 2 * XInc &&
        MinMax.ptMaxSize.y == (Primary.bottom - Primary.top) + 2 * YInc)
    {
        MinMax.ptMaxSize.x = (Maximized.right - Maximized.left) + 2 * XInc;
        MinMax.ptMaxSize.y = (Maximized.bottom - Maximized.top) + 2 * YInc;
    }
    if (MinMax.ptMaxPosition.x == -XInc && MinMax.ptMaxPosition.y == -YInc)
    {
        MinMax.ptMaxPosition.x = Maximized.left - XInc;
        MinMax.ptMaxPosition.y = Maximized.top - YInc;
    }
    MinMax.ptMaxTrackSize.x = max(MinMax.ptMaxTrackSize.x, MinMax.ptMinTrackSize.x);
    MinMax.ptMaxTrackSize.y = max(MinMax.ptMaxTrackSize.y, MinMax.ptMinTrackSize.y);
    ASSERT(MinMax.ptMaxTrackSize.x >= MinMax.ptMinTrackSize.x);
    ASSERT(MinMax.ptMaxTrackSize.y >= MinMax.ptMinTrackSize.y);
    return MinMax;
}

typedef struct _W32K_ICON_ARRANGE
{
    RECT Parent;
    LONG Width;
    LONG Height;
    LONG HorzGap;
    LONG VertGap;
    ULONG Arrange;
} W32K_ICON_ARRANGE, *PW32K_ICON_ARRANGE;

static
VOID
W32kInitIconArrange(
    _In_ PW32K_WINDOW Parent,
    _In_opt_ PW32K_WINDOW Window,
    _Out_ PW32K_ICON_ARRANGE Arrange)
{
    RECT Monitor;
    RECT Origin = {0, 0, 1, 1};

    Arrange->Width = W32kGetSystemMetric(SM_CXMINIMIZED);
    Arrange->Height = W32kGetSystemMetric(SM_CYMINIMIZED);
    Arrange->HorzGap = W32kGetSystemMetric(SM_CXMINSPACING) - Arrange->Width;
    Arrange->VertGap = W32kGetSystemMetric(SM_CYMINSPACING) - Arrange->Height;
    Arrange->Arrange = (ULONG)W32kGetSystemMetric(SM_ARRANGE);
    if (Parent->Flags & W32K_WINDOW_DESKTOP)
    {
        if (Window != NULL)
            W32kGetWindowMonitorRects(Window, &Monitor, &Arrange->Parent);
        else
            W32kGetMonitorRectsLocked(&Origin, MONITOR_DEFAULTTOPRIMARY, &Monitor, &Arrange->Parent);
    }
    else
    {
        Arrange->Parent.left = Arrange->Parent.top = 0;
        Arrange->Parent.right = Parent->ClientRect.right - Parent->ClientRect.left;
        Arrange->Parent.bottom = Parent->ClientRect.bottom - Parent->ClientRect.top;
    }
}

static
POINT
W32kFirstIconPosition(
    _In_ PW32K_ICON_ARRANGE Arrange)
{
    POINT Point;

    if (Arrange->Arrange & ARW_STARTRIGHT)
        Point.x = Arrange->Parent.right - Arrange->HorzGap - Arrange->Width;
    else
        Point.x = Arrange->Parent.left + Arrange->HorzGap;
    if (Arrange->Arrange & ARW_STARTTOP)
        Point.y = Arrange->Parent.top + Arrange->VertGap;
    else
        Point.y = Arrange->Parent.bottom - Arrange->VertGap - Arrange->Height;
    return Point;
}

static
VOID
W32kNextIconPosition(
    _In_ PW32K_ICON_ARRANGE Arrange,
    _Inout_ PPOINT Point)
{
    const RECT *Parent = &Arrange->Parent;
    BOOLEAN Next;

    if (Arrange->Arrange & ARW_UP)
    {
        if (Arrange->Arrange & ARW_STARTTOP)
        {
            Point->y += Arrange->Height + Arrange->VertGap;
            Next = Point->y + Arrange->Height > Parent->bottom;
            if (Next)
                Point->y = Parent->top + Arrange->VertGap;
        }
        else
        {
            Point->y -= Arrange->Height + Arrange->VertGap;
            Next = Point->y < Parent->top;
            if (Next)
                Point->y = Parent->bottom - Arrange->VertGap - Arrange->Height;
        }
        if (Next)
        {
            if (Arrange->Arrange & ARW_STARTRIGHT)
                Point->x -= Arrange->Width + Arrange->HorzGap;
            else
                Point->x += Arrange->Width + Arrange->HorzGap;
        }
        return;
    }

    if (Arrange->Arrange & ARW_STARTRIGHT)
    {
        Point->x -= Arrange->Width + Arrange->HorzGap;
        Next = Point->x < Parent->left;
        if (Next)
            Point->x = Parent->right - Arrange->HorzGap - Arrange->Width;
    }
    else
    {
        Point->x += Arrange->Width + Arrange->HorzGap;
        Next = Point->x + Arrange->Width > Parent->right;
        if (Next)
            Point->x = Parent->left + Arrange->HorzGap;
    }
    if (Next)
    {
        if (Arrange->Arrange & ARW_STARTTOP)
            Point->y += Arrange->Height + Arrange->VertGap;
        else
            Point->y -= Arrange->Height + Arrange->VertGap;
    }
}

static
BOOLEAN
W32kIconSlotTaken(
    _In_ PW32K_WINDOW Parent,
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Slot)
{
    PW32K_WINDOW Child;
    PLIST_ENTRY Entry;
    RECT Rect;

    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
    {
        Child = CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink);
        if (Child == Window || (Child->Style & (WS_VISIBLE | WS_MINIMIZE)) != (WS_VISIBLE | WS_MINIMIZE))
            continue;
        W32kGetWindowParentRect(Child, &Rect);
        if (W32kRectsOverlap(&Rect, Slot))
            return TRUE;
    }
    return FALSE;
}

static
POINT
W32kGetMinimizedPosition(
    _In_ PW32K_WINDOW Window,
    _In_ POINT Point)
{
    W32K_ICON_ARRANGE Arrange;
    PW32K_WINDOW Parent = Window->Parent;
    PLIST_ENTRY Entry;
    ULONG Icons = 0;
    ULONG Attempt;
    RECT Slot;

    if (Parent == NULL)
        return Point;
    W32kInitIconArrange(Parent, Window, &Arrange);
    if (Point.x >= Arrange.Parent.left && Point.x + Arrange.Width < Arrange.Parent.right &&
        Point.y >= Arrange.Parent.top && Point.y + Arrange.Height < Arrange.Parent.bottom)
        return Point;

    for (Entry = Parent->Children.Flink; Entry != &Parent->Children; Entry = Entry->Flink)
        Icons++;
    Point = W32kFirstIconPosition(&Arrange);
    /* An icon covers at most four slots, so a free slot turns up within four tries per icon */
    for (Attempt = 0; Attempt <= 4 * Icons; Attempt++)
    {
        Slot.left = Point.x;
        Slot.top = Point.y;
        Slot.right = Point.x + Arrange.Width;
        Slot.bottom = Point.y + Arrange.Height;
        if (!W32kIconSlotTaken(Parent, Window, &Slot))
            break;
        W32kNextIconPosition(&Arrange, &Point);
    }
    return Point;
}

static
VOID
W32kSetWindowStateStyle(
    _Inout_ PW32K_WINDOW Window,
    _In_ ULONG Set,
    _In_ ULONG Clear)
{
    ASSERT((Set & Clear) == 0);
    ASSERT(((Set | Clear) & ~(WS_MINIMIZE | WS_MAXIMIZE)) == 0);

    Window->Style = (Window->Style & ~Clear) | Set;
    W32kUpdateWindowView(Window);
}

static
VOID
W32kMaximizedRect(
    _In_ const MINMAXINFO *MinMax,
    _Out_ PRECT Rect)
{
    Rect->left = MinMax->ptMaxPosition.x;
    Rect->top = MinMax->ptMaxPosition.y;
    Rect->right = MinMax->ptMaxPosition.x + MinMax->ptMaxSize.x;
    Rect->bottom = MinMax->ptMaxPosition.y + MinMax->ptMaxSize.y;
}

/* After a display or work area change the maximized top-level windows of a desktop take the maximized rectangle of their monitor */
VOID
NTAPI
W32kRefitMaximizedWindows(
    _In_ PW32K_DESKTOP Desktop)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    MINMAXINFO MinMax;
    W32K_POOL_LOCK HandlesLock;
    HWND *Handles;
    ULONG Count;
    ULONG Index;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Desktop->FullState == NULL)
        return;
    /* FIXME: the windows are refitted at once, not by a recalc that waits for the display to settle; a window of a monitor that went away is not minimized */
    Count = W32kSnapshotTopLevel(Desktop, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (Window == NULL || Window->Thread == NULL || (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) != WS_MAXIMIZE ||
            !W32kIsTopLevelPlacement(Window))
            continue;
        W32kThreadLock(Window, &Lock);
        MinMax = W32kGetMinMaxInfo(Window);
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) == WS_MAXIMIZE)
        {
            W32kMaximizedRect(&MinMax, &Rect);
            if (Rect.left != Window->WindowRect.left || Rect.top != Window->WindowRect.top ||
                Rect.right != Window->WindowRect.right || Rect.bottom != Window->WindowRect.bottom)
            {
                W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top,
                                 SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_NOACTIVATE);
            }
        }
        W32kThreadUnlock(&Lock);
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
}

static
VOID
W32kIconRect(
    _In_ POINT Position,
    _Out_ PRECT Rect)
{
    Rect->left = Position.x;
    Rect->top = Position.y;
    Rect->right = Position.x + W32kGetSystemMetric(SM_CXMINIMIZED);
    Rect->bottom = Position.y + W32kGetSystemMetric(SM_CYMINIMIZED);
}

UINT
W32kMinMaximize(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Command,
    _Out_ PRECT Rect)
{
    W32K_THREAD_LOCK Lock;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Parent;
    WINDOWPLACEMENT Placement;
    MINMAXINFO MinMax;
    ULONG OldStyle;
    UINT Flags = 0;
    BOOLEAN Minimize;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(Rect, sizeof(*Rect));
    W32kGetWindowPlacementLocked(Window, &Placement);

    if (W32kIsHooked(WH_CBT) &&
        (W32kCallHooks(WH_CBT, HCBT_MINMAX, (WPARAM)W32kWindowHandle(Window), Command, NULL, 0, NULL, 0) != 0 ||
         (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)))
        return SWP_NOSIZE | SWP_NOMOVE;

    Minimize = Command == SW_SHOWMINNOACTIVE || Command == SW_SHOWMINIMIZED || Command == SW_FORCEMINIMIZE ||
               Command == SW_MINIMIZE;
    if (Window->Style & WS_MINIMIZE)
    {
        if (Minimize)
        {
            W32kIconRect(W32kGetMinimizedPosition(Window, Placement.ptMinPosition), Rect);
            return SWP_NOSIZE | SWP_NOMOVE;
        }
        W32kThreadLock(Window, &Lock);
        if (!W32kSendMessage(Window, WM_QUERYOPEN, 0, 0, FALSE) || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        {
            W32kThreadUnlock(&Lock);
            return SWP_NOSIZE | SWP_NOMOVE;
        }
        W32kThreadUnlock(&Lock);
        Flags |= SWP_NOCOPYBITS;
    }

    if (Minimize)
    {
        if (Window->Style & WS_MAXIMIZE)
            Window->Flags |= W32K_WINDOW_RESTORE_MAX;
        else
            Window->Flags &= ~W32K_WINDOW_RESTORE_MAX;
        Input = W32kWindowInput(Window);
        if (Input != NULL && Input == W32kThreadInput(W32kGetCurrentThread()) && (PW32K_WINDOW)Input->Focus == Window)
        {
            Parent = Window->Parent;
            if (!(Window->Style & WS_CHILD) || Parent == NULL || (Parent->Flags & W32K_WINDOW_DESKTOP))
                Parent = NULL;
            W32kSetFocus(Parent);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return SWP_NOSIZE | SWP_NOMOVE;
        }
        OldStyle = Window->Style;
        W32kSetWindowStateStyle(Window, WS_MINIMIZE, WS_MAXIMIZE);
        if (!(OldStyle & WS_MINIMIZE))
            Flags |= W32K_SWP_STATECHANGED;
        W32kIconRect(W32kGetMinimizedPosition(Window, Placement.ptMinPosition), Rect);
        return Flags | SWP_NOCOPYBITS;
    }

    switch (Command)
    {
        case SW_MAXIMIZE:
            if ((Window->Style & WS_MAXIMIZE) && (Window->Style & WS_VISIBLE))
                return SWP_NOSIZE | SWP_NOMOVE;
            MinMax = W32kGetMinMaxInfo(Window);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return SWP_NOSIZE | SWP_NOMOVE;
            OldStyle = Window->Style;
            W32kSetWindowStateStyle(Window, WS_MAXIMIZE, WS_MINIMIZE);
            if (OldStyle & WS_MINIMIZE)
                Window->Flags |= W32K_WINDOW_RESTORE_MAX;
            if (!(OldStyle & WS_MAXIMIZE))
                Flags |= W32K_SWP_STATECHANGED;
            W32kMaximizedRect(&MinMax, Rect);
            return Flags;

        case SW_SHOWNOACTIVATE:
        case SW_SHOWNORMAL:
        case SW_RESTORE:
        case SW_SHOWDEFAULT:
            if (Command == SW_SHOWNOACTIVATE)
                Window->Flags &= ~W32K_WINDOW_RESTORE_MAX;
            OldStyle = Window->Style;
            W32kSetWindowStateStyle(Window, 0, WS_MINIMIZE | WS_MAXIMIZE);
            if ((OldStyle & WS_MINIMIZE) && (Window->Flags & W32K_WINDOW_RESTORE_MAX))
            {
                MinMax = W32kGetMinMaxInfo(Window);
                if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                    return SWP_NOSIZE | SWP_NOMOVE;
                W32kSetWindowStateStyle(Window, WS_MAXIMIZE, 0);
                W32kMaximizedRect(&MinMax, Rect);
                return Flags | W32K_SWP_STATECHANGED;
            }
            if (!(OldStyle & (WS_MINIMIZE | WS_MAXIMIZE)))
                return Flags;
            *Rect = Placement.rcNormalPosition;
            return Flags | W32K_SWP_STATECHANGED;

        default:
            return Flags;
    }
}

VOID
W32kGetWindowPlacementLocked(
    _Inout_ PW32K_WINDOW Window,
    _Out_ PWINDOWPLACEMENT Placement)
{
    RECT Rect;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(Placement, sizeof(*Placement));
    Placement->length = sizeof(*Placement);
    if (Window->Flags & W32K_WINDOW_DESKTOP)
    {
        Placement->showCmd = SW_SHOWNORMAL;
        Placement->ptMinPosition.x = Placement->ptMinPosition.y = -1;
        Placement->ptMaxPosition.x = Placement->ptMaxPosition.y = -1;
        Placement->rcNormalPosition = Window->WindowRect;
        return;
    }

    W32kGetWindowParentRect(Window, &Rect);
    if (Window->Style & WS_MINIMIZE)
    {
        Window->MinPosition.x = Rect.left;
        Window->MinPosition.y = Rect.top;
    }
    else if (Window->Style & WS_MAXIMIZE)
    {
        Window->MaxPosition.x = Rect.left;
        Window->MaxPosition.y = Rect.top;
    }
    else
    {
        Window->NormalRect = Rect;
    }
    W32kUpdateMaximizedPosition(Window);

    if (Window->Style & WS_MINIMIZE)
        Placement->showCmd = SW_SHOWMINIMIZED;
    else
        Placement->showCmd = (Window->Style & WS_MAXIMIZE) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    if (Window->Flags & W32K_WINDOW_RESTORE_MAX)
        Placement->flags = WPF_RESTORETOMAXIMIZED;
    /* TODO: map the placement between the window DPI and the thread DPI */
    Placement->ptMinPosition = Window->MinPosition;
    Placement->ptMaxPosition = Window->MaxPosition;
    Placement->rcNormalPosition = Window->NormalRect;
}

/* The placement of a top-level window that is no tool window is in the work area coordinates of the monitor of its normal position */
static
BOOLEAN
W32kPlacementWorkOrigin(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Normal,
    _Out_ PPOINT Origin)
{
    RECT Monitor;
    RECT Work;

    ASSERT(W32kIsUserLockedExclusive());

    Origin->x = 0;
    Origin->y = 0;
    if ((Window->Flags & W32K_WINDOW_DESKTOP) || (Window->Style & WS_CHILD) || (Window->ExStyle & WS_EX_TOOLWINDOW))
        return FALSE;
    W32kGetMonitorRectsLocked(Normal, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);
    Origin->x = Work.left;
    Origin->y = Work.top;
    return TRUE;
}

static
VOID
W32kPlacementPointMove(
    _Inout_ PPOINT Point,
    _In_ LONG Dx,
    _In_ LONG Dy)
{
    if (Point->x == -1 && Point->y == -1)
        return;
    Point->x += Dx;
    Point->y += Dy;
}

static
VOID
W32kMakeRectOnScreen(
    _Inout_ PRECT Rect)
{
    RECT Monitor;
    RECT Work;

    W32kGetMonitorRectsLocked(Rect, MONITOR_DEFAULTTONEAREST, &Monitor, &Work);
    if (Rect->right <= Work.left)
    {
        Rect->right += Work.left - Rect->left;
        Rect->left = Work.left;
    }
    else if (Rect->left >= Work.right)
    {
        Rect->left += Work.right - Rect->right;
        Rect->right = Work.right;
    }
    if (Rect->bottom <= Work.top)
    {
        Rect->bottom += Work.top - Rect->top;
        Rect->top = Work.top;
    }
    else if (Rect->top >= Work.bottom)
    {
        Rect->top += Work.bottom - Rect->bottom;
        Rect->bottom = Work.bottom;
    }
}

static
VOID
W32kMakePointOnScreen(
    _Inout_ PPOINT Point)
{
    RECT Rect;

    Rect.left = Point->x;
    Rect.top = Point->y;
    Rect.right = Point->x + 1;
    Rect.bottom = Point->y + 1;
    W32kMakeRectOnScreen(&Rect);
    Point->x = Rect.left;
    Point->y = Rect.top;
}

static
BOOLEAN
W32kSetWindowPlacementLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ const WINDOWPLACEMENT *Requested,
    _In_ UINT Place)
{
    WINDOWPLACEMENT Placement = *Requested;
    W32K_THREAD_LOCK Lock;
    ULONG Style;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
        return FALSE;
    if (Place & W32K_PLACE_MIN)
        W32kMakePointOnScreen(&Placement.ptMinPosition);
    if (Place & W32K_PLACE_MAX)
        W32kMakePointOnScreen(&Placement.ptMaxPosition);
    if (Place & W32K_PLACE_RECT)
        W32kMakeRectOnScreen(&Placement.rcNormalPosition);

    if (Place & W32K_PLACE_MIN)
        Window->MinPosition = Placement.ptMinPosition;
    if (Place & W32K_PLACE_MAX)
    {
        Window->MaxPosition = Placement.ptMaxPosition;
        W32kUpdateMaximizedPosition(Window);
    }
    if (Place & W32K_PLACE_RECT)
    {
        Window->NormalRect = Placement.rcNormalPosition;
        W32kUpdateWindowView(Window);
    }

    W32kThreadLock(Window, &Lock);
    Style = Window->Style;
    if (Style & WS_MINIMIZE)
    {
        if (Place & W32K_PLACE_MIN)
            W32kSetWindowPos(Window, NULL, Placement.ptMinPosition.x, Placement.ptMinPosition.y, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    else if (Style & WS_MAXIMIZE)
    {
        if (Place & W32K_PLACE_MAX)
            W32kSetWindowPos(Window, NULL, Placement.ptMaxPosition.x, Placement.ptMaxPosition.y, 0, 0,
                             SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    else if (Place & W32K_PLACE_RECT)
    {
        W32kSetWindowPos(Window, NULL, Placement.rcNormalPosition.left, Placement.rcNormalPosition.top,
                         Placement.rcNormalPosition.right - Placement.rcNormalPosition.left,
                         Placement.rcNormalPosition.bottom - Placement.rcNormalPosition.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (W32kWindowAlive(Window))
        W32kShowWindow(Window, Requested->showCmd);
    if (W32kWindowAlive(Window) && (Window->Style & WS_MINIMIZE) && (Requested->flags & WPF_RESTORETOMAXIMIZED))
        Window->Flags |= W32K_WINDOW_RESTORE_MAX;
    W32kThreadUnlock(&Lock);
    return TRUE;
}

BOOLEAN
W32kShowWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Command)
{
    ULONG Style = Window->Style;
    BOOLEAN WasVisible = (Style & WS_VISIBLE) != 0;
    BOOLEAN Show = TRUE;
    RECT NewPos = {0, 0, 0, 0};
    UINT Flags = 0;
    RECT Client;
    WPARAM SizeType;
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess = (W32Thread != NULL) ? W32kFullProcess(W32Thread->Process) : NULL;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (FullProcess != NULL &&
        (!(Style & (WS_POPUP | WS_CHILD)) || (Style & (WS_POPUP | WS_CHILD | WS_CAPTION)) == (WS_POPUP | WS_CAPTION)) &&
        Window->Owner == NULL &&
        (W32kModifyStartupFlags(FullProcess, STARTF_USESHOWWINDOW, 0) & STARTF_USESHOWWINDOW))
    {
        if (Command == SW_SHOW || Command == SW_SHOWNORMAL || Command == SW_SHOWDEFAULT)
            Command = FullProcess->StartupShow;
    }

    switch (Command)
    {
        case SW_HIDE:
            if (!WasVisible)
                return FALSE;
            Show = FALSE;
            Flags |= SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            if (Style & WS_CHILD)
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            break;

        case SW_SHOWMINNOACTIVE:
        case SW_MINIMIZE:
        case SW_FORCEMINIMIZE:
        case SW_SHOWMINIMIZED:
            /* TODO: SW_FORCEMINIMIZE of a window whose thread does not respond */
            if (Command != SW_SHOWMINIMIZED)
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            Flags |= SWP_SHOWWINDOW | SWP_FRAMECHANGED;
            Flags |= W32kMinMaximize(Window, Command, &NewPos);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return WasVisible;
            if ((Style & WS_MINIMIZE) && WasVisible)
                return WasVisible;
            break;

        case SW_SHOWMAXIMIZED:
            if (!WasVisible)
                Flags |= SWP_SHOWWINDOW;
            Flags |= SWP_FRAMECHANGED;
            Flags |= W32kMinMaximize(Window, SW_MAXIMIZE, &NewPos);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return WasVisible;
            if ((Style & WS_MAXIMIZE) && WasVisible)
                return WasVisible;
            break;

        case SW_SHOWNA:
            Flags |= SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            if (Style & WS_CHILD)
                Flags |= SWP_NOZORDER;
            break;

        case SW_SHOW:
            if (WasVisible)
                return TRUE;
            Flags |= SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            if (Style & WS_CHILD)
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            break;

        case SW_SHOWNOACTIVATE:
        case SW_RESTORE:
        case SW_SHOWNORMAL:
        case SW_SHOWDEFAULT:
            if (Command == SW_SHOWNOACTIVATE)
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            if (!WasVisible)
                Flags |= SWP_SHOWWINDOW;
            if (Style & (WS_MINIMIZE | WS_MAXIMIZE))
            {
                Flags |= SWP_FRAMECHANGED;
                Flags |= W32kMinMaximize(Window, Command, &NewPos);
                if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                    return WasVisible;
            }
            else
            {
                if (WasVisible)
                    return TRUE;
                Flags |= SWP_NOSIZE | SWP_NOMOVE;
            }
            if ((Style & WS_CHILD) && !(Flags & W32K_SWP_STATECHANGED))
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            break;

        default:
            return WasVisible;
    }

    if ((Show != WasVisible || Command == SW_SHOWNA) && Command != SW_SHOWMAXIMIZED &&
        !(Flags & W32K_SWP_STATECHANGED))
    {
        W32kSendMessage(Window, WM_SHOWWINDOW, Show, 0, FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
    }

    /* With ARW_HIDE, a minimized top-level window is parked off screen */
    if (!(NewPos.left == 0 && NewPos.top == 0 && NewPos.right == 0 && NewPos.bottom == 0) &&
        !(Window->Style & WS_CHILD) && (Window->Style & WS_MINIMIZE) &&
        (W32kGetSystemMetric(SM_ARRANGE) & ARW_HIDE) &&
        (NewPos.left != W32K_MINIMIZED_PARK || NewPos.top != W32K_MINIMIZED_PARK))
    {
        W32kOffsetRect(&NewPos, W32K_MINIMIZED_PARK - NewPos.left, W32K_MINIMIZED_PARK - NewPos.top);
        Flags &= ~(SWP_NOMOVE | W32K_SWP_NOCLIENTMOVE);
    }

    if (Window->Parent != NULL && !W32kIsWindowShown(Window->Parent) && !(Flags & W32K_SWP_STATECHANGED))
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
        W32kSetWindowPos(Window, HWND_TOP, NewPos.left, NewPos.top, NewPos.right - NewPos.left,
                         NewPos.bottom - NewPos.top, Flags);
    }
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return WasVisible;
    if ((Style ^ Window->Style) & WS_MINIMIZE)
    {
        W32kNotifyWinEvent((Window->Style & WS_MINIMIZE) ? EVENT_SYSTEM_MINIMIZESTART : EVENT_SYSTEM_MINIMIZEEND, Window,
                           OBJID_WINDOW, 0);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
    }

    if (Command == SW_HIDE)
    {
        W32kRevertFocus(Window);
        return WasVisible;
    }

    if (Window->Flags & W32K_WINDOW_NEED_SIZE)
    {
        Window->Flags &= ~W32K_WINDOW_NEED_SIZE;
        Client = Window->ClientRect;
        W32kScreenToParentRect(Window, &Client);
        SizeType = (Window->Style & WS_MAXIMIZE) ? SIZE_MAXIMIZED : SIZE_RESTORED;
        if (Window->Style & WS_MINIMIZE)
            W32kSendMessage(Window, WM_SIZE, SIZE_MINIMIZED, 0, FALSE);
        else
            W32kSendMessage(Window, WM_SIZE, SizeType, MAKELONG(Client.right - Client.left, Client.bottom - Client.top),
                            FALSE);
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            W32kSendMessage(Window, WM_MOVE, 0, MAKELONG(Client.left, Client.top), FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
    }

    /* A window restored from minimized takes the focus */
    if ((Style & WS_MINIMIZE) && W32kWindowInput(Window) == W32kThreadInput(W32kGetCurrentThread()))
    {
        W32kSetFocus(Window);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
        if (W32kIsTopLevelPlacement(Window) && !(Flags & SWP_NOACTIVATE))
            W32kSendMessage(Window, WM_ACTIVATE, WA_ACTIVE, 0, FALSE);
    }
    return WasVisible;
}

/* SWP_ASYNCWINDOWPOS: the position of a window of another input queue is posted to the thread that owns it */
static
BOOLEAN
W32kIsOtherQueueWindow(
    _In_ PW32K_WINDOW Window)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();

    ASSERT(W32kIsUserLocked());

    return Window->Thread != NULL &&
           (W32Thread == NULL || W32kThreadInput(Window->Thread) != W32kThreadInput(W32Thread));
}

static
BOOLEAN
W32kPostWindowPos(
    _In_ PW32K_WINDOW Window,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags)
{
    WINDOWPOS Position;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Position, sizeof(Position));
    Position.hwnd = W32kWindowHandle(Window);
    Position.hwndInsertAfter = InsertAfter;
    Position.x = X;
    Position.y = Y;
    Position.cx = Width;
    Position.cy = Height;
    Position.flags = Flags;
    if (!W32kPostWindowPosEvent(Window, &Position))
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    return TRUE;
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
    Flags &= ~(W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE | W32K_SWP_STATECHANGED);
    if ((Flags & SWP_ASYNCWINDOWPOS) && W32kIsOtherQueueWindow(Window))
    {
        Done = W32kPostWindowPos(Window, InsertAfter, X, Y, Width, Height, Flags);
        W32kLeaveUser();
        return Done;
    }
    Done = W32kSetWindowPos(Window, InsertAfter, X, Y, Width, Height, Flags & ~SWP_ASYNCWINDOWPOS);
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

/* FIXME: the last argument and the caller rights are not measured; the rectangle becomes the normal position first */
BOOL
APIENTRY
NtUserSetWindowShowState(
    _In_ HWND Handle,
    _In_ UINT ShowState,
    _In_opt_ const RECT *UserRect,
    _In_ DWORD Flags)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;
    RECT Rect;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);
    if (ShowState > SW_MAX)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (UserRect != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead((PVOID)UserRect, sizeof(*UserRect), sizeof(ULONG));
            Rect = *UserRect;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastError(ERROR_NOACCESS);
            return FALSE;
        }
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
    if (UserRect != NULL)
        Window->NormalRect = Rect;
    W32kThreadLock(Window, &WindowLock);
    (VOID)W32kShowWindow(Window, (INT)ShowState);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return TRUE;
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

    /* TODO: the band the deferred position moves the window to */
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
        if (Async && W32kIsOtherQueueWindow(Window))
        {
            W32kPostWindowPos(Window, Positions[Index].hwndInsertAfter, Positions[Index].x, Positions[Index].y,
                              Positions[Index].cx, Positions[Index].cy,
                              Positions[Index].flags &
                                  ~(W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE | W32K_SWP_STATECHANGED));
            continue;
        }
        W32kSetWindowPos(Window, Positions[Index].hwndInsertAfter, Positions[Index].x, Positions[Index].y,
                         Positions[Index].cx, Positions[Index].cy,
                         Positions[Index].flags & ~(W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE | W32K_SWP_STATECHANGED));
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Positions, W32K_TAG_DEFERPOS);
    return TRUE;
}

BOOL
NTAPI
NtUserShowWindowAsync(
    _In_ HWND Handle,
    _In_ INT Command)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    BOOL Result;

    PAGED_CODE();

    if (Handle == (HWND)(ULONG_PTR)0xFFFF || Command < 0 || Command > SW_MAX)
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
        Result = (Window->Style & WS_VISIBLE) != 0;
    }
    else if (Window->Thread == W32kGetCurrentThread())
    {
        W32kThreadLock(Window, &WindowLock);
        Result = W32kShowWindow(Window, Command);
        W32kThreadUnlock(&WindowLock);
    }
    else
    {
        Result = W32kPostShowWindowEvent(Window, Command);
    }
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserGetWindowPlacement(
    _In_ HWND Handle,
    _Out_ WINDOWPLACEMENT *UserPlacement)
{
    WINDOWPLACEMENT Placement;
    PW32K_WINDOW Window;
    POINT Origin;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    W32kGetWindowPlacementLocked(Window, &Placement);
    if (W32kPlacementWorkOrigin(Window, &Placement.rcNormalPosition, &Origin))
    {
        W32kPlacementPointMove(&Placement.ptMinPosition, -Origin.x, -Origin.y);
        /* The maximized position of a maximized window stays in screen coordinates */
        if (!(Window->Style & WS_MAXIMIZE))
            W32kPlacementPointMove(&Placement.ptMaxPosition, -Origin.x, -Origin.y);
        W32kOffsetRect(&Placement.rcNormalPosition, -Origin.x, -Origin.y);
    }
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserPlacement, sizeof(*UserPlacement), sizeof(ULONG));
        *UserPlacement = Placement;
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

static
BOOL
W32kSetWindowPlacementService(
    _In_ HWND Handle,
    _Inout_ WINDOWPLACEMENT *Placement,
    _In_ UINT Place,
    _In_ BOOLEAN WorkArea)
{
    W32K_THREAD_LOCK WindowLock;
    PW32K_WINDOW Window;
    BOOLEAN Done;
    POINT Origin;

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (WorkArea && W32kPlacementWorkOrigin(Window, &Placement->rcNormalPosition, &Origin))
    {
        W32kPlacementPointMove(&Placement->ptMinPosition, Origin.x, Origin.y);
        W32kPlacementPointMove(&Placement->ptMaxPosition, Origin.x, Origin.y);
        W32kOffsetRect(&Placement->rcNormalPosition, Origin.x, Origin.y);
    }
    W32kThreadLock(Window, &WindowLock);
    Done = W32kSetWindowPlacementLocked(Window, Placement, Place);
    W32kThreadUnlock(&WindowLock);
    W32kLeaveUser();
    return Done;
}

BOOL
NTAPI
NtUserSetWindowPlacement(
    _In_ HWND Handle,
    _In_ const WINDOWPLACEMENT *UserPlacement)
{
    WINDOWPLACEMENT Placement;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Place = W32K_PLACE_MAX | W32K_PLACE_RECT;

    PAGED_CODE();

    if (UserPlacement == NULL)
        return FALSE;
    _SEH2_TRY
    {
        ProbeForRead(UserPlacement, sizeof(*UserPlacement), sizeof(ULONG));
        Placement = *UserPlacement;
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
    if (Placement.length != sizeof(Placement))
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Placement.flags & WPF_SETMINPOSITION)
        Place |= W32K_PLACE_MIN;
    return W32kSetWindowPlacementService(Handle, &Placement, Place, TRUE);
}

BOOL
NTAPI
NtUserSetInternalWindowPos(
    _In_ HWND Handle,
    _In_ UINT Command,
    _In_opt_ PRECT UserRect,
    _In_opt_ PPOINT UserPoint)
{
    WINDOWPLACEMENT Placement;
    NTSTATUS Status = STATUS_SUCCESS;
    UINT Place = 0;

    PAGED_CODE();

    RtlZeroMemory(&Placement, sizeof(Placement));
    Placement.length = sizeof(Placement);
    Placement.showCmd = Command;
    _SEH2_TRY
    {
        if (UserPoint != NULL)
        {
            ProbeForRead(UserPoint, sizeof(*UserPoint), sizeof(ULONG));
            Placement.ptMinPosition = *UserPoint;
            Placement.flags |= WPF_SETMINPOSITION;
            Place |= W32K_PLACE_MIN;
        }
        if (UserRect != NULL)
        {
            ProbeForRead(UserRect, sizeof(*UserRect), sizeof(ULONG));
            Placement.rcNormalPosition = *UserRect;
            Place |= W32K_PLACE_RECT;
        }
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
    return W32kSetWindowPlacementService(Handle, &Placement, Place, FALSE);
}

VOID
W32kShowOwnedPopupsLocked(
    _In_ PW32K_DESKTOP Desktop,
    _In_opt_ PW32K_WINDOW Owner,
    _In_ BOOLEAN Show)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    W32K_POOL_LOCK ListLock;
    HWND *List;
    ULONG Count;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Count = W32kSnapshotChildren(W32kGetDesktopWindow(Desktop), &List, &ListLock);
    /* From the bottom of the z-order up */
    while (Count-- > 0)
    {
        Window = W32kValidateWindow(List[Count]);
        if (!W32kWindowAlive(Window) || Window->Owner != Owner)
            continue;
        W32kThreadLock(Window, &Lock);
        if (Show)
        {
            /* ShowOwnedPopups(TRUE) sends SW_PARENTOPENING whatever the state of the owner */
            if (Window->Flags & W32K_WINDOW_HIDDEN_OWNED_POPUP)
                W32kSendMessage(Window, WM_SHOWWINDOW, SW_SHOWNORMAL, SW_PARENTOPENING, FALSE);
        }
        else if (Window->Style & WS_VISIBLE)
        {
            W32kSendMessage(Window, WM_SHOWWINDOW, SW_HIDE, SW_PARENTCLOSING, FALSE);
        }
        W32kThreadUnlock(&Lock);
    }
    if (List != NULL)
        W32kFreeSnapshot(List, &ListLock);
}

BOOL
NTAPI
NtUserShowOwnedPopups(
    _In_opt_ HWND OwnerHandle,
    _In_ BOOL Show)
{
    PW32K_THREAD W32Thread;
    PW32K_WINDOW Owner = NULL;

    PAGED_CODE();

    W32Thread = W32kGetCurrentThread();
    if (W32Thread == NULL)
        return TRUE;
    W32kEnterUserExclusive();
    if (W32Thread->Desktop == NULL || W32kFullDesktop(W32Thread->Desktop) == NULL)
    {
        W32kLeaveUser();
        return TRUE;
    }
    if (OwnerHandle != NULL)
    {
        Owner = W32kValidateWindow(OwnerHandle);
        if (Owner == NULL)
        {
            W32kLeaveUser();
            W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
            return FALSE;
        }
    }
    W32kShowOwnedPopupsLocked(W32Thread->Desktop, Owner, Show != FALSE);
    W32kLeaveUser();
    return TRUE;
}

UINT
NTAPI
NtUserArrangeIconicWindows(
    _In_ HWND ParentHandle)
{
    W32K_ICON_ARRANGE Arrange;
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Parent;
    PW32K_WINDOW Window;
    W32K_POOL_LOCK ListLock;
    HWND *List;
    ULONG Count;
    ULONG Index;
    UINT Arranged = 0;
    POINT Point;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Parent = W32kValidateWindow(ParentHandle);
    if (Parent == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return 0;
    }
    W32kInitIconArrange(Parent, NULL, &Arrange);
    Point = W32kFirstIconPosition(&Arrange);
    Count = W32kSnapshotChildren(Parent, &List, &ListLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(List[Index]);
        if (!W32kWindowAlive(Window) || !(Window->Style & WS_MINIMIZE) || Window->Parent != Parent)
            continue;
        W32kThreadLock(Window, &Lock);
        W32kSetWindowPos(Window, NULL, Point.x, Point.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        W32kThreadUnlock(&Lock);
        W32kNextIconPosition(&Arrange, &Point);
        Arranged++;
    }
    if (List != NULL)
        W32kFreeSnapshot(List, &ListLock);
    W32kLeaveUser();
    return Arranged;
}

BOOL
NTAPI
NtUserModifyUserStartupInfoFlags(
    _In_ DWORD Mask,
    _In_ DWORD Flags)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    NTSTATUS Status;

    PAGED_CODE();

    if (W32Thread == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    Status = W32kEnsureThreadState(W32Thread);
    if (NT_SUCCESS(Status))
        W32kModifyStartupFlags(W32kFullProcess(W32Thread->Process), Mask, Flags);
    W32kLeaveUser();
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

/* FIXME: the argument shape and the result stand in until measured */
BOOL
APIENTRY
NtUserMinMaximize(
    _In_ HWND Handle,
    _In_ UINT Command,
    _In_ BOOL KeepHidden)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    RECT NewPos;
    UINT Flags;

    PAGED_CODE();

    if (Command != SW_MINIMIZE && Command != SW_SHOWMINIMIZED && Command != SW_SHOWMINNOACTIVE &&
        Command != SW_MAXIMIZE && Command != SW_RESTORE && Command != SW_SHOWNORMAL)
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
    W32kThreadLock(Window, &Lock);
    Flags = SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOZORDER;
    if (!KeepHidden)
        Flags |= SWP_SHOWWINDOW;
    Flags |= W32kMinMaximize(Window, Command, &NewPos);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
    {
        W32kSetWindowPos(Window, HWND_TOP, NewPos.left, NewPos.top, NewPos.right - NewPos.left,
                         NewPos.bottom - NewPos.top, Flags);
    }
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return TRUE;
}

/* FIXME: the argument shape and the result stand in until measured */
BOOL
APIENTRY
NtUserSetVisible(
    _In_ HWND Handle,
    _In_ BOOL Visible)
{
    PW32K_WINDOW Window;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return FALSE;
    }
    if (Visible)
        Window->Style |= WS_VISIBLE;
    else
        Window->Style &= ~WS_VISIBLE;
    W32kUpdateWindowView(Window);
    W32kInvalidateDces();
    if (!Visible)
        W32kValidateWindowTree(Window);
    W32kLeaveUser();
    return TRUE;
}
