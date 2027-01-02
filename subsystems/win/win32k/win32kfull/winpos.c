/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window positions: SetWindowPos, ShowWindow and the frame geometry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"
#include "arrange.h"
#include "placement.h"
#include <w32kdefproc.h>

#define W32K_SWP_AGG_NOGEOMETRYCHANGE (SWP_NOSIZE | SWP_NOMOVE | W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE)
#define W32K_SWP_AGG_NOPOSCHANGE (W32K_SWP_AGG_NOGEOMETRYCHANGE | SWP_NOZORDER)
#define W32K_SWP_AGG_STATUSFLAGS (W32K_SWP_AGG_NOPOSCHANGE | SWP_FRAMECHANGED | SWP_HIDEWINDOW | SWP_SHOWWINDOW)
#define W32K_SWP_AGG_NOCLIENTCHANGE (W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE)
#define W32K_SWP_VALID_FLAGS \
    (SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOREDRAW | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW | \
     SWP_HIDEWINDOW | SWP_NOCOPYBITS | SWP_NOOWNERZORDER | SWP_NOSENDCHANGING | SWP_DEFERERASE | SWP_ASYNCWINDOWPOS)
#define W32K_SWP_NOT_DEFERRABLE (SWP_ASYNCWINDOWPOS | SWP_DEFERERASE | SWP_NOSENDCHANGING)
#define W32K_DEFER_DEFAULT_COUNT 8
#define W32K_TAG_PLACEMENT 'lpKW'

typedef struct _W32K_DEFER_POS
{
    W32K_USER_OBJECT Header;
    ULONG Count;
    ULONG Capacity;
    PWINDOWPOS Positions;
} W32K_DEFER_POS, *PW32K_DEFER_POS;

/* The border around the caption and the client area, without WS_EX_CLIENTEDGE */
LONG
W32kWindowBorderWidth(
    _In_ PW32K_WINDOW Window,
    _In_ ULONG Style,
    _In_ ULONG ExStyle)
{
    ULONG Dpi = W32kWindowVirtualDpi(Window);
    LONG Width;

    ASSERT(W32kIsUserLocked());
    if (Dpi == 0)
    {
        return W32kFrameBorderWidth(Style, ExStyle, W32kGetSystemMetric(SM_CXDLGFRAME), W32kGetSystemMetric(SM_CXFRAME),
                                    W32kGetSystemMetric(SM_CXPADDEDBORDER));
    }
    Width = W32kFrameBorderWidth(Style, ExStyle, W32kGetLogicalSystemMetric(SM_CXDLGFRAME),
                                 W32kGetLogicalSystemMetric(SM_CXFRAME), W32kGetLogicalSystemMetric(SM_CXPADDEDBORDER));
    return W32kDpiToPhysical(Width, Dpi);
}

static
LONG
W32kMaximizedOverhang(
    _In_ PW32K_WINDOW Window)
{
    return W32kWindowBorderWidth(Window, Window->Style, Window->ExStyle) +
           ((Window->ExStyle & WS_EX_CLIENTEDGE) ? W32kWindowMetric(Window, SM_CXEDGE) : 0);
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

/* The client coordinates of the desktop are those of the screen, also with a monitor left of or above the main one */
static
POINT
W32kWindowOrigin(
    _In_ PW32K_WINDOW Window)
{
    POINT Origin = { 0, 0 };

    if (!(Window->Flags & W32K_WINDOW_DESKTOP))
    {
        Origin.x = Window->ClientRect.left;
        Origin.y = Window->ClientRect.top;
    }
    return Origin;
}

VOID
W32kClientToScreenPoint(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PPOINT Point)
{
    POINT Origin;

    /* FIXME: a point maps to right - x, as rectangle edges do; whether Windows maps it to right - 1 - x is not measured */
    if (Window == NULL)
        return;
    Origin = W32kWindowOrigin(Window);
    if (W32kIsMirroredWindow(Window))
        Point->x = Window->ClientRect.right - Point->x;
    else
        Point->x += Origin.x;
    Point->y += Origin.y;
}

VOID
W32kScreenToClientPoint(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PPOINT Point)
{
    POINT Origin;

    if (Window == NULL)
        return;
    Origin = W32kWindowOrigin(Window);
    if (W32kIsMirroredWindow(Window))
        Point->x = Window->ClientRect.right - Point->x;
    else
        Point->x -= Origin.x;
    Point->y -= Origin.y;
}

VOID
W32kClientToScreenRect(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    POINT Origin;

    if (Window == NULL)
        return;
    Origin = W32kWindowOrigin(Window);
    if (W32kIsMirroredWindow(Window))
        W32kMirrorRect(Window->ClientRect.right, Rect);
    else
        W32kOffsetRect(Rect, Origin.x, 0);
    W32kOffsetRect(Rect, 0, Origin.y);
}

VOID
W32kScreenToClientRect(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    POINT Origin;

    if (Window == NULL)
        return;
    Origin = W32kWindowOrigin(Window);
    if (W32kIsMirroredWindow(Window))
        W32kMirrorRect(Window->ClientRect.right, Rect);
    else
        W32kOffsetRect(Rect, -Origin.x, 0);
    W32kOffsetRect(Rect, 0, -Origin.y);
}

VOID
W32kClientToScreenRgn(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    POINT Origin;

    if (Window == NULL)
        return;
    Origin = W32kWindowOrigin(Window);
    if (W32kIsMirroredWindow(Window))
        W32kRgnMirror(Region, Window->ClientRect.right);
    else
        W32kRgnOffset(Region, Origin.x, 0);
    W32kRgnOffset(Region, 0, Origin.y);
}

VOID
W32kScreenToClientRgn(
    _In_opt_ PW32K_WINDOW Window,
    _Inout_ PW32K_RGN Region)
{
    POINT Origin;

    if (Window == NULL)
        return;
    Origin = W32kWindowOrigin(Window);
    if (W32kIsMirroredWindow(Window))
        W32kRgnMirror(Region, Window->ClientRect.right);
    else
        W32kRgnOffset(Region, -Origin.x, 0);
    W32kRgnOffset(Region, 0, -Origin.y);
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

/* WM_MOVE and WM_NCCALCSIZE count from the left of the parent, also when the parent is mirrored */
VOID
W32kOffsetFromParent(
    _In_ PW32K_WINDOW Window,
    _Inout_ PRECT Rect)
{
    POINT Origin;

    if (Window->Parent == NULL)
        return;
    Origin = W32kWindowOrigin(Window->Parent);
    W32kOffsetRect(Rect, -Origin.x, -Origin.y);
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
        /* The IME windows of a window stay above it */
        if (W32kImeOwner(Sibling) == Window)
            continue;
        if (!(Sibling->ExStyle & WS_EX_TOPMOST) || Sibling == Window->Owner)
            return FALSE;
    }
    return TRUE;
}

/* The windows of the topmost band count too, whatever part of the screen they cover */
static
BOOLEAN
W32kHasVisibleWindowAbove(
    _In_ PW32K_WINDOW Window)
{
    PLIST_ENTRY Entry;

    ASSERT(W32kIsUserLocked());

    if (Window->Parent == NULL)
        return FALSE;
    for (Entry = Window->SiblingLink.Blink; Entry != &Window->Parent->Children; Entry = Entry->Blink)
    {
        if (CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink)->Style & WS_VISIBLE)
            return TRUE;
    }
    return FALSE;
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
W32kIsMaximizedTopLevel(
    _In_ PW32K_WINDOW Window)
{
    return (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) == WS_MAXIMIZE && W32kIsDesktopChild(Window);
}

static
BOOLEAN
W32kIsAsLargeAs(
    _In_ LPCRECT Rect,
    _In_ LPCRECT Area)
{
    ASSERT(Area->left < Area->right);
    ASSERT(Area->top < Area->bottom);
    return Rect->right - Rect->left >= Area->right - Area->left && Rect->bottom - Rect->top >= Area->bottom - Area->top;
}

/* A maximized window with a caption that covers the work area of its monitor keeps only its frame outside of it */
static
VOID
W32kFitMaximized(
    _In_ PW32K_WINDOW Window,
    _Inout_ PWINDOWPOS Pos,
    _Inout_ PRECT WindowRect,
    _Inout_ PRECT ClientRect)
{
    RECT Monitor;
    RECT Fitted;

    if ((Pos->flags & (SWP_NOSIZE | SWP_FRAMECHANGED)) == SWP_NOSIZE || !W32kIsMaximizedTopLevel(Window) ||
        !(Window->Style & WS_MAXIMIZEBOX) || (Window->Style & WS_CAPTION) != WS_CAPTION ||
        !W32kGetMonitorRectsLocked(WindowRect, MONITOR_DEFAULTTONULL, &Monitor, &Fitted) ||
        !W32kIsAsLargeAs(WindowRect, &Fitted) || WindowRect->left > Fitted.left || WindowRect->top > Fitted.top)
    {
        return;
    }

    W32kInflate(&Fitted, W32kMaximizedOverhang(Window), W32kMaximizedOverhang(Window));
    W32kOffsetRect(ClientRect, Fitted.left - WindowRect->left, Fitted.top - WindowRect->top);
    if (!(Pos->flags & SWP_NOSIZE) && (Fitted.left != WindowRect->left || Fitted.top != WindowRect->top))
        Pos->flags &= ~SWP_NOMOVE;
    *WindowRect = Fitted;
    Pos->x = Fitted.left;
    Pos->y = Fitted.top;
    Pos->cx = Fitted.right - Fitted.left;
    Pos->cy = Fitted.bottom - Fitted.top;
}

/* The frame a maximized window has outside of its monitor does not show on the monitor beside it */
static
VOID
W32kUpdateMonitorRegion(
    _Inout_ PW32K_WINDOW Window,
    _In_ LPCRECT OldWindow,
    _In_ BOOLEAN StateChanged)
{
    const RECT *Rect = &Window->WindowRect;
    BOOLEAN Resized = Rect->right - Rect->left != OldWindow->right - OldWindow->left ||
                      Rect->bottom - Rect->top != OldWindow->bottom - OldWindow->top;
    BOOLEAN Moved = Rect->left != OldWindow->left || Rect->top != OldWindow->top;
    BOOLEAN Maximized = W32kIsMaximizedTopLevel(Window);
    PW32K_RGN Region = NULL;
    RECT Monitor;
    RECT Work;
    RECT Visible;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->MonitorRegion ? (!StateChanged && !Resized && !Moved && !Maximized)
                              : (!StateChanged || Window->WindowRegion != NULL))
    {
        return;
    }
    if (Maximized)
        Maximized = W32kGetMonitorRectsLocked(Rect, MONITOR_DEFAULTTONULL, &Monitor, &Work);
    if (Maximized && (StateChanged || Resized) && !W32kIsAsLargeAs(Rect, &Work))
        Maximized = FALSE;
    if (!Maximized && !Window->MonitorRegion)
        return;

    if (Maximized)
    {
        Visible.left = max(Rect->left, Monitor.left);
        Visible.top = max(Rect->top, Monitor.top);
        Visible.right = min(Rect->right, Monitor.right);
        Visible.bottom = min(Rect->bottom, Monitor.bottom);
        ASSERT(Visible.left < Visible.right && Visible.top < Visible.bottom);
        if (Visible.left != Rect->left || Visible.top != Rect->top || Visible.right != Rect->right ||
            Visible.bottom != Rect->bottom)
        {
            Region = ExAllocatePoolZero(PagedPool, sizeof(*Region), W32K_TAG_WINDOW_REGION);
            if (Region != NULL)
            {
                W32kRgnInitialize(Region);
                W32kRgnSetRect(Region, Visible.left - Rect->left, Visible.top - Rect->top,
                               Visible.right - Rect->left, Visible.bottom - Rect->top);
            }
        }
    }
    W32kReplaceWindowRegion(Window, Region);
    Window->MonitorRegion = Maximized;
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
    if (Window->NcDestroySent)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    if (Pos->hwndInsertAfter == (HWND)(ULONG_PTR)0xFFFF)
        Pos->hwndInsertAfter = HWND_TOPMOST;
    else if (Pos->hwndInsertAfter == (HWND)(ULONG_PTR)0xFFFE)
        Pos->hwndInsertAfter = HWND_NOTOPMOST;

    /* Only a top-level window can become topmost: for another one the whole call does nothing */
    if (Pos->hwndInsertAfter == HWND_TOPMOST || Pos->hwndInsertAfter == HWND_NOTOPMOST)
        *Ignore = Window->Parent != NULL && !(Window->Parent->Flags & W32K_WINDOW_DESKTOP);
    if (Pos->hwndInsertAfter == HWND_TOP || Pos->hwndInsertAfter == HWND_BOTTOM ||
        Pos->hwndInsertAfter == HWND_TOPMOST || Pos->hwndInsertAfter == HWND_NOTOPMOST)
        return TRUE;

    After = W32kValidateWindow(Pos->hwndInsertAfter);
    if (After == NULL || After->Parent == NULL)
        return FALSE;
    if (After->Parent != Window->Parent || After == Window)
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

}

/* A window that gets activated goes to the top of its band. With SWP_NOZORDER the activation raises it, and the
 * active window goes where the caller says. */
static
BOOLEAN
W32kGoesToTop(
    _In_ PW32K_WINDOW Window,
    _In_ UINT Flags,
    _In_opt_ HWND AskedAfter)
{
    PW32K_INPUT_QUEUE Input = (Window->Thread != NULL) ? W32kThreadInput(Window->Thread) : NULL;

    if ((Flags & SWP_NOZORDER) || AskedAfter == HWND_TOPMOST || AskedAfter == HWND_NOTOPMOST)
        return FALSE;
    return (Window->Style & (WS_POPUP | WS_CHILD)) != WS_CHILD && W32kPlacementActivates(Window, Flags) &&
           (Input == NULL || (PW32K_WINDOW)Input->Active != Window);
}

static
BOOLEAN
W32kIsAboveShellWindow(
    _In_ PW32K_WINDOW Window)
{
    return Window->Parent != NULL && !W32kIsLastSibling(Window) &&
           W32kIsShellWindow(CONTAINING_RECORD(Window->SiblingLink.Flink, W32K_WINDOW, SiblingLink));
}

/* The IME windows of a window stay between it and the window it is placed below */
static
BOOLEAN
W32kIsPlacedBelow(
    _In_ PW32K_WINDOW Window,
    _In_ PW32K_WINDOW After)
{
    PLIST_ENTRY Entry;

    ASSERT(Window->Parent != NULL);
    ASSERT(Window->Parent == After->Parent);

    for (Entry = Window->SiblingLink.Blink; Entry != &Window->Parent->Children; Entry = Entry->Blink)
    {
        if (Entry == &After->SiblingLink)
            return TRUE;
        if (W32kImeOwner(CONTAINING_RECORD(Entry, W32K_WINDOW, SiblingLink)) != Window)
            return FALSE;
    }
    return FALSE;
}

/* Sets SWP_NOZORDER for a window that is in its place already */
static
VOID
W32kFixupPositionOrder(
    _In_ PW32K_WINDOW Window,
    _Inout_ PWINDOWPOS Pos)
{
    PW32K_WINDOW After;

    ASSERT(!(Pos->flags & SWP_NOZORDER));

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
        if (!(Window->ExStyle & WS_EX_TOPMOST) && (W32kIsLastSibling(Window) || W32kIsAboveShellWindow(Window)))
            Pos->flags |= SWP_NOZORDER;
    }
    else
    {
        After = W32kValidateWindow(Pos->hwndInsertAfter);
        if (After == Window ||
            (After != NULL && Window->Parent != NULL && After->Parent == Window->Parent && W32kIsPlacedBelow(Window, After)) ||
            (After != NULL && W32kIsShellWindow(After) && !(Window->ExStyle & WS_EX_TOPMOST) &&
             Window->SiblingLink.Flink == &After->SiblingLink))
            Pos->flags |= SWP_NOZORDER;
    }
}

static
BOOLEAN
W32kIsTopmostWindow(
    _In_opt_ PW32K_WINDOW Window)
{
    return Window != NULL && (Window->ExStyle & WS_EX_TOPMOST) != 0;
}

static
BOOLEAN
W32kClipRect(
    _Inout_ PRECT Rect,
    _In_ const RECT *Area)
{
    Rect->left = max(Rect->left, Area->left);
    Rect->top = max(Rect->top, Area->top);
    Rect->right = min(Rect->right, Area->right);
    Rect->bottom = min(Rect->bottom, Area->bottom);
    return Rect->left < Rect->right && Rect->top < Rect->bottom;
}

/* Which part of the window keeps its pixels. Result is what WM_NCCALCSIZE returned; the last two rectangles of Calc
 * are its valid ones with WVR_VALIDRECTS */
static
BOOLEAN
W32kComputeValidRects(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *NewClient,
    _In_ const RECT *OldClient,
    _In_ const NCCALCSIZE_PARAMS *Calc,
    _In_ LRESULT Result,
    _Out_writes_(2) PRECT Valid)
{
    ULONG ClassStyle = (Window->Class != NULL) ? Window->Class->Style : 0;
    LONG Width;
    LONG Height;

    if (((Result & WVR_HREDRAW) || (ClassStyle & CS_HREDRAW)) &&
        NewClient->right - NewClient->left != OldClient->right - OldClient->left)
        return FALSE;
    if (((Result & WVR_VREDRAW) || (ClassStyle & CS_VREDRAW)) &&
        NewClient->bottom - NewClient->top != OldClient->bottom - OldClient->top)
        return FALSE;

    Valid[0] = *NewClient;
    Valid[1] = *OldClient;
    if (Result & WVR_VALIDRECTS)
    {
        if (!W32kClipRect(&Valid[0], &Calc->rgrc[1]) || !W32kClipRect(&Valid[1], &Calc->rgrc[2]))
            return FALSE;
        Result &= ~(WVR_ALIGNRIGHT | WVR_ALIGNBOTTOM);
    }
    Width = min(Valid[0].right - Valid[0].left, Valid[1].right - Valid[1].left);
    Height = min(Valid[0].bottom - Valid[0].top, Valid[1].bottom - Valid[1].top);
    if (Width <= 0 || Height <= 0)
        return FALSE;
    if (Result & WVR_ALIGNRIGHT)
    {
        Valid[0].left = Valid[0].right - Width;
        Valid[1].left = Valid[1].right - Width;
    }
    if (Result & WVR_ALIGNBOTTOM)
    {
        Valid[0].top = Valid[0].bottom - Height;
        Valid[1].top = Valid[1].bottom - Height;
    }
    Valid[0].right = Valid[0].left + Width;
    Valid[1].right = Valid[1].left + Width;
    Valid[0].bottom = Valid[0].top + Height;
    Valid[1].bottom = Valid[1].top + Height;
    return TRUE;
}

/* WM_NCCALCSIZE reaches another thread as one block with the position right behind the rectangles */
typedef struct _W32K_CALC_SIZE
{
    NCCALCSIZE_PARAMS Params;
    WINDOWPOS Pos;
} W32K_CALC_SIZE;
C_ASSERT(FIELD_OFFSET(W32K_CALC_SIZE, Pos) == sizeof(NCCALCSIZE_PARAMS));

/* Asks the window: WM_WINDOWPOSCHANGING, then WM_NCCALCSIZE. The new rectangles stay relative to the parent */
static
VOID
W32kAskPlacement(
    _Inout_ PW32K_PLACEMENT Item)
{
    PW32K_WINDOW Window = Item->Window;
    PWINDOWPOS Pos = &Item->Pos;
    HWND AskedAfter = Pos->hwndInsertAfter;
    W32K_CALC_SIZE Calc;
    RECT OldWindow;
    RECT OldClient;
    LRESULT Result;
    ULONG i;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Item->Active);

    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return;

    Item->ToldAfter = Item->TellTop ? HWND_TOP : W32kToldInsertAfter(Window, Item->PlaceAfter, Pos->flags);
    Pos->hwndInsertAfter = Item->ToldAfter;
    if (!(Pos->flags & SWP_NOMOVE))
    {
        Pos->x = max(min(Pos->x, 32767), -32768);
        Pos->y = max(min(Pos->y, 32767), -32768);
    }
    if (!(Pos->flags & SWP_NOSIZE))
    {
        Pos->cx = max(min(Pos->cx, 32767), 0);
        Pos->cy = max(min(Pos->cy, 32767), 0);
    }

    if (!(Pos->flags & SWP_NOSENDCHANGING) &&
        !((Pos->flags & W32K_SWP_AGG_NOCLIENTCHANGE) && (Pos->flags & SWP_SHOWWINDOW)))
    {
        W32kSendMessage(Window, WM_WINDOWPOSCHANGING, 0, (LPARAM)Pos, TRUE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return;
        if (Pos->hwndInsertAfter != Item->ToldAfter)
        {
            AskedAfter = Pos->hwndInsertAfter;
            Item->PlaceAfter = Pos->hwndInsertAfter;
            Item->ToldAfter = Pos->hwndInsertAfter;
            Item->Band = NULL;
        }
    }

    OldWindow = Window->WindowRect;
    OldClient = Window->ClientRect;
    W32kScreenToParentRect(Window, &OldWindow);
    W32kScreenToParentRect(Window, &OldClient);
    Item->NewWindow = OldWindow;
    Item->NewClient = OldClient;
    Item->OldClient = OldClient;
    Item->OldPosition.x = OldWindow.left;
    Item->OldPosition.y = OldWindow.top;

    if (!(Pos->flags & SWP_NOSIZE))
    {
        if (Window->Style & WS_MINIMIZE)
        {
            Item->NewWindow.right = Item->NewWindow.left + W32kGetSystemMetric(SM_CXMINIMIZED);
            Item->NewWindow.bottom = Item->NewWindow.top + W32kGetSystemMetric(SM_CYMINIMIZED);
        }
        else
        {
            Item->NewWindow.right = Item->NewWindow.left + Pos->cx;
            Item->NewWindow.bottom = Item->NewWindow.top + Pos->cy;
        }
    }
    if (!(Pos->flags & SWP_NOMOVE))
    {
        /* A minimized top-level window parked off screen stays there */
        if ((Window->Style & WS_MINIMIZE) && OldWindow.left <= -32000 && OldWindow.top <= -32000 &&
            (Window->Parent == NULL || (Window->Parent->Flags & W32K_WINDOW_DESKTOP)))
        {
            Pos->x = -32000;
            Pos->y = -32000;
        }
        Item->NewWindow.left = Pos->x;
        Item->NewWindow.top = Pos->y;
        Item->NewWindow.right += Pos->x - OldWindow.left;
        Item->NewWindow.bottom += Pos->y - OldWindow.top;
        W32kOffsetRect(&Item->NewClient, Pos->x - OldWindow.left, Pos->y - OldWindow.top);
    }
    Pos->flags |= W32K_SWP_NOCLIENTMOVE | W32K_SWP_NOCLIENTSIZE;

    if (Pos->flags & SWP_NOMOVE)
    {
        Pos->x = OldWindow.left;
        Pos->y = OldWindow.top;
    }
    if (Pos->flags & SWP_NOSIZE)
    {
        Pos->cx = OldWindow.right - OldWindow.left;
        Pos->cy = OldWindow.bottom - OldWindow.top;
    }
    W32kFitMaximized(Window, Pos, &Item->NewWindow, &Item->NewClient);
    W32kFixupPositionFlags(Window, Pos, &OldWindow);
    if (!Item->Chained && !Item->Passive && W32kGoesToTop(Window, Pos->flags, AskedAfter))
    {
        Item->PlaceAfter = HWND_TOP;
        Item->ToldAfter = W32kToldInsertAfter(Window, HWND_TOP, Pos->flags);
    }

    if (!Window->DpiChanging)
        Item->NewDpi = W32kPlacementDpi(Window, &Item->NewWindow);
    if (Item->NewDpi != 0)
    {
        Item->DpiSize = W32kAskDpiScaledSize(Window, Item->NewDpi, Item->NewWindow.right - Item->NewWindow.left,
                                             Item->NewWindow.bottom - Item->NewWindow.top);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return;
        /* A window that was hidden when the scale changed appears at its new size */
        if ((Pos->flags & (SWP_SHOWWINDOW | SWP_NOSIZE)) == (SWP_SHOWWINDOW | SWP_NOSIZE) &&
            !(Window->Style & (WS_VISIBLE | WS_MAXIMIZE)))
        {
            Pos->flags &= ~SWP_NOSIZE;
            Pos->cx = Item->DpiSize.cx;
            Pos->cy = Item->DpiSize.cy;
            Item->NewWindow.right = Item->NewWindow.left + Pos->cx;
            Item->NewWindow.bottom = Item->NewWindow.top + Pos->cy;
        }
    }

    if ((Pos->flags & (SWP_FRAMECHANGED | SWP_NOSIZE)) != SWP_NOSIZE)
    {
        Calc.Params.rgrc[0] = Item->NewWindow;
        Calc.Params.rgrc[1] = OldWindow;
        Calc.Params.rgrc[2] = OldClient;
        /* The message has offsets from the left of the parent, also when the parent is mirrored */
        for (i = 0; i < RTL_NUMBER_OF(Calc.Params.rgrc) && Window->Parent != NULL; i++)
            W32kMirrorClientRect(Window->Parent, &Calc.Params.rgrc[i]);
        Calc.Pos = *Pos;
        if (Pos->flags & SWP_NOMOVE)
            Calc.Pos.x = Calc.Params.rgrc[0].left;
        Calc.Params.lppos = &Calc.Pos;
        Result = W32kSendMessage(Window, WM_NCCALCSIZE, TRUE, (LPARAM)&Calc, TRUE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return;
        for (i = 0; i < RTL_NUMBER_OF(Calc.Params.rgrc) && Window->Parent != NULL; i++)
            W32kMirrorClientRect(Window->Parent, &Calc.Params.rgrc[i]);
        Item->NewClient = Calc.Params.rgrc[0];
        if (Item->NewClient.left != OldClient.left || Item->NewClient.top != OldClient.top)
            Pos->flags &= ~W32K_SWP_NOCLIENTMOVE;
        if (Item->NewClient.right - Item->NewClient.left != OldClient.right - OldClient.left ||
            Item->NewClient.bottom - Item->NewClient.top != OldClient.bottom - OldClient.top)
            Pos->flags &= ~W32K_SWP_NOCLIENTSIZE;
        Item->KeepsBits = W32kComputeValidRects(Window, &Item->NewClient, &OldClient, &Calc.Params, Result, Item->Valid);
    }
    else if (!(Pos->flags & SWP_NOMOVE) &&
             (Item->NewClient.left != OldClient.left || Item->NewClient.top != OldClient.top))
    {
        Pos->flags &= ~W32K_SWP_NOCLIENTMOVE;
        Item->Valid[0] = Item->NewWindow;
        Item->Valid[1] = OldWindow;
        Item->KeepsBits = TRUE;
    }
    if (Pos->flags & (SWP_NOCOPYBITS | SWP_NOREDRAW | SWP_SHOWWINDOW | SWP_HIDEWINDOW))
        Item->KeepsBits = FALSE;
    Item->Active = TRUE;
}

static
VOID
W32kApplyOrder(
    _Inout_ PW32K_PLACEMENT Item)
{
    PW32K_WINDOW Window = Item->Window;
    PWINDOWPOS Pos = &Item->Pos;
    BOOLEAN WasTopmost = W32kIsTopmostWindow(Window);
    PLIST_ENTRY Previous;
    PW32K_WINDOW Next;

    ASSERT(W32kIsUserLockedExclusive());

    Pos->hwndInsertAfter = Item->PlaceAfter;
    if (Pos->flags & SWP_NOZORDER)
        return;
    if (Item->Chained && Item->Band == NULL && !WasTopmost && Pos->hwndInsertAfter != HWND_TOP &&
        Pos->hwndInsertAfter != HWND_BOTTOM && Pos->hwndInsertAfter != HWND_TOPMOST &&
        Pos->hwndInsertAfter != HWND_NOTOPMOST && W32kIsTopmostWindow(W32kValidateWindow(Pos->hwndInsertAfter)))
    {
        Pos->hwndInsertAfter = HWND_TOP;
        Item->ToldAfter = W32kToldInsertAfter(Window, HWND_TOP, Pos->flags);
    }
    W32kFixupPositionOrder(Window, Pos);
    if ((Pos->flags & SWP_NOZORDER) && Item->Band != NULL && (Item->Band == HWND_TOPMOST) != WasTopmost)
        Pos->flags &= ~SWP_NOZORDER;
    if ((Pos->flags & SWP_NOZORDER) || Window->Parent == NULL)
        return;

    Previous = Window->SiblingLink.Blink;
    W32kLinkWindow(Window, Window->Parent, Pos->hwndInsertAfter);
    if (Item->Band == HWND_TOPMOST)
    {
        if (W32kIsFirstSibling(Window) ||
            W32kIsTopmostWindow(CONTAINING_RECORD(Window->SiblingLink.Blink, W32K_WINDOW, SiblingLink)))
        {
            Window->ExStyle |= WS_EX_TOPMOST;
        }
    }
    else if (Item->Band == HWND_NOTOPMOST)
    {
        Next = W32kIsLastSibling(Window) ? NULL
                                         : CONTAINING_RECORD(Window->SiblingLink.Flink, W32K_WINDOW, SiblingLink);
        if (!W32kIsTopmostWindow(Next))
            Window->ExStyle &= ~WS_EX_TOPMOST;
    }
    Item->Reordered = Window->SiblingLink.Blink != Previous || W32kIsTopmostWindow(Window) != WasTopmost;
    if (Item->Reordered)
        W32kBringImeWindows(Window);
}

static
VOID
W32kApplyPlacement(
    _Inout_ PW32K_PLACEMENT Item)
{
    PW32K_WINDOW Window = Item->Window;
    PWINDOWPOS Pos = &Item->Pos;
    W32K_RGN OldVisible;
    RECT OldScreenWindow;
    RECT OldScreenClient;
    BOOLEAN WasShown = (Window->Style & WS_VISIBLE) != 0;
    BOOLEAN DrawsAgain;
    LONG Dx;
    LONG Dy;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Item->Active);

    OldScreenWindow = Window->WindowRect;
    OldScreenClient = Window->ClientRect;
    if (!W32kGetWindowVisibleRegion(Window, DCX_WINDOW, &OldVisible))
        W32kRgnInitialize(&OldVisible);

    if (Item->KeepsBits)
    {
        RECT OldClient = Window->ClientRect;

        W32kScreenToParentRect(Window, &OldClient);
        Item->KeepsBits = RtlEqualMemory(&OldClient, &Item->OldClient, sizeof(OldClient));
        W32kParentToScreenRect(Window, &Item->Valid[0]);
        W32kParentToScreenRect(Window, &Item->Valid[1]);
    }

    /* Another window of the list may have moved this one while it was asked */
    if ((Pos->flags & (SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED)) != (SWP_NOMOVE | SWP_NOSIZE))
    {
        if (Item->AskedFlags & SWP_NOMOVE)
        {
            RECT Current = Window->WindowRect;

            W32kScreenToParentRect(Window, &Current);
            Dx = Current.left - Item->OldPosition.x;
            Dy = Current.top - Item->OldPosition.y;
            W32kOffsetRect(&Item->NewWindow, Dx, Dy);
            W32kOffsetRect(&Item->NewClient, Dx, Dy);
        }
        W32kParentToScreenRect(Window, &Item->NewWindow);
        W32kParentToScreenRect(Window, &Item->NewClient);
        if (W32kIsMirroredWindow(Window))
            Dx = Item->NewClient.right - Window->ClientRect.right;
        else
            Dx = Item->NewClient.left - Window->ClientRect.left;
        Dy = Item->NewClient.top - Window->ClientRect.top;
        Window->WindowRect = Item->NewWindow;
        Window->ClientRect = Item->NewClient;
        if (Dx != 0 || Dy != 0)
            W32kOffsetWindowTree(Window, Dx, Dy);
    }
    W32kUpdateMonitorRegion(Window, &OldScreenWindow, (Item->AskedFlags & W32K_SWP_STATECHANGED) != 0);

    W32kApplyOrder(Item);
    if (Pos->flags & SWP_SHOWWINDOW)
    {
        Window->Style |= WS_VISIBLE;
    }
    else if (Pos->flags & SWP_HIDEWINDOW)
    {
        if (Window->Thread != NULL && Window == W32kGetForegroundWindow())
            W32kGrantForegroundRight(Window);
        W32kCompositionWindowHiding(Window);
        Window->Style &= ~WS_VISIBLE;
    }
    W32kUpdateWindowView(Window);
    (VOID)W32kUpdateLayer(Window);
    if ((Pos->flags & W32K_SWP_AGG_STATUSFLAGS) != W32K_SWP_AGG_NOPOSCHANGE)
        W32kCompositionPlacementChanged(Window, &OldScreenWindow, &OldScreenClient, WasShown);
    W32kInvalidateDces();
    DrawsAgain = (Item->Reordered || !RtlEqualMemory(&OldScreenWindow, &Window->WindowRect, sizeof(OldScreenWindow))) &&
                 W32kIsInCompositedWindow(Window);
    W32kExposeWindowPos(Window, &OldScreenWindow, &OldScreenClient, &OldVisible,
                        Pos->flags | (DrawsAgain ? SWP_FRAMECHANGED : 0),
                        (Item->KeepsBits && !DrawsAgain) ? Item->Valid : NULL);
    W32kRgnFree(&OldVisible);
    if (Pos->flags & SWP_SHOWWINDOW)
        W32kReleaseBootDisplayToWindow(Window);
    if (Pos->flags & SWP_HIDEWINDOW)
    {
        W32kNotifyWinEvent(EVENT_OBJECT_HIDE, Window, OBJID_WINDOW, 0);
        if (W32kWindowAlive(Window))
            W32kHideWindowCaret(Window);
        if (W32kWindowAlive(Window) && !(Window->Flags & W32K_WINDOW_DESTROYING) && W32kIsTaskWindow(Window))
            W32kShellNotifyWindow(Window, HSHELL_WINDOWDESTROYED, 0, FALSE);
    }
    else if (Pos->flags & SWP_SHOWWINDOW)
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
}

/* Gives a window a new place on the screen without asking or telling it; the client area changes by as much as the window */
static
VOID
W32kPlaceSilently(
    _Inout_ PW32K_WINDOW Window,
    _In_ const RECT *NewWindow)
{
    RECT OldWindow = Window->WindowRect;
    RECT OldClient = Window->ClientRect;
    W32K_RGN OldVisible;
    LONG Dx;
    LONG Dy;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Parent != NULL);
    ASSERT(NewWindow->left <= NewWindow->right);
    ASSERT(NewWindow->top <= NewWindow->bottom);

    if (RtlEqualMemory(NewWindow, &OldWindow, sizeof(OldWindow)))
        return;

    W32kRgnInitialize(&OldVisible);
    Window->WindowRect = *NewWindow;
    Window->ClientRect.left += NewWindow->left - OldWindow.left;
    Window->ClientRect.top += NewWindow->top - OldWindow.top;
    Window->ClientRect.right = max(Window->ClientRect.left, OldClient.right + NewWindow->right - OldWindow.right);
    Window->ClientRect.bottom = max(Window->ClientRect.top, OldClient.bottom + NewWindow->bottom - OldWindow.bottom);
    Dx = W32kIsMirroredWindow(Window) ? Window->ClientRect.right - OldClient.right
                                      : Window->ClientRect.left - OldClient.left;
    Dy = Window->ClientRect.top - OldClient.top;
    if (Dx != 0 || Dy != 0)
        W32kOffsetWindowTree(Window, Dx, Dy);
    W32kUpdateMonitorRegion(Window, &OldWindow, FALSE);
    W32kUpdateWindowView(Window);
    (VOID)W32kUpdateLayer(Window);
    W32kCompositionPlacementChanged(Window, &OldWindow, &OldClient, (Window->Style & WS_VISIBLE) != 0);
    W32kInvalidateDces();
    W32kExposeWindowPos(Window, &OldWindow, &OldClient, &OldVisible,
                        SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW, NULL);
}

VOID
W32kMoveChildSilently(
    _Inout_ PW32K_WINDOW Window,
    _In_ LONG X,
    _In_ LONG Y)
{
    RECT Rect = Window->WindowRect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kScreenToParentRect(Window, &Rect);
    W32kOffsetRect(&Rect, X - Rect.left, Y - Rect.top);
    W32kParentToScreenRect(Window, &Rect);
    W32kPlaceSilently(Window, &Rect);
}

/* A layered window that gets its picture and its place at once hears nothing of the move, except a change of the DPI */
VOID
W32kPlaceLayeredWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ const RECT *Place)
{
    RECT Rect = *Place;
    ULONG Dpi;
    SIZE Size;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32kParentToScreenRect(Window, &Rect);
    if (RtlEqualMemory(&Rect, &Window->WindowRect, sizeof(Rect)))
        return;
    W32kPlaceSilently(Window, &Rect);
    W32kNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, Window, OBJID_WINDOW, 0);
    if (!W32kWindowAlive(Window))
        return;
    Dpi = W32kPlacementDpi(Window, &Window->WindowRect);
    if (Dpi == 0)
        return;
    Size = W32kAskDpiScaledSize(Window, Dpi, Window->WindowRect.right - Window->WindowRect.left,
                                Window->WindowRect.bottom - Window->WindowRect.top);
    if (W32kWindowAlive(Window) && W32kPlacementDpi(Window, &Window->WindowRect) == Dpi)
        W32kChangeWindowDpi(Window, Dpi, &Size, W32K_DPI_KEEP_SIZE);
}

static
VOID
W32kRefreshFrame(
    _In_ PW32K_WINDOW Window)
{
    NCCALCSIZE_PARAMS Calc;
    WINDOWPOS Pos;
    LONG Dx;
    LONG Dy;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Window->Parent != NULL);
    ASSERT(Window->Parent->Flags & W32K_WINDOW_DESKTOP);

    RtlZeroMemory(&Pos, sizeof(Pos));
    Pos.hwnd = W32kWindowHandle(Window);
    Pos.x = Window->WindowRect.left;
    Pos.y = Window->WindowRect.top;
    Pos.cx = Window->WindowRect.right - Window->WindowRect.left;
    Pos.cy = Window->WindowRect.bottom - Window->WindowRect.top;
    Pos.flags = SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE;
    RtlZeroMemory(&Calc, sizeof(Calc));
    Calc.rgrc[0] = Window->WindowRect;
    Calc.rgrc[1] = Window->WindowRect;
    Calc.rgrc[2] = Window->ClientRect;
    Calc.lppos = &Pos;
    W32kSendMessage(Window, WM_NCCALCSIZE, TRUE, (LPARAM)&Calc, TRUE);
    if (!W32kWindowAlive(Window))
        return;
    Dx = Calc.rgrc[0].left - Window->ClientRect.left;
    Dy = Calc.rgrc[0].top - Window->ClientRect.top;
    Window->ClientRect = Calc.rgrc[0];
    if (Dx != 0 || Dy != 0)
        W32kOffsetWindowTree(Window, Dx, Dy);
    W32kUpdateWindowView(Window);
    W32kInvalidateDces();
    W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ERASENOW);
    if (W32kWindowAlive(Window))
        W32kNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, Window, OBJID_WINDOW, 0);
}

static
VOID
W32kFinishPlacement(
    _Inout_ PW32K_PLACEMENT Item)
{
    PW32K_WINDOW Window = Item->Window;
    PWINDOWPOS Pos = &Item->Pos;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Item->Active);

    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) &&
        (Pos->flags & W32K_SWP_AGG_STATUSFLAGS) != W32K_SWP_AGG_NOPOSCHANGE &&
        !((Item->AskedFlags & W32K_SWP_AGG_NOCLIENTCHANGE) && (Item->AskedFlags & SWP_SHOWWINDOW)))
    {
        Rect = ((Pos->flags & (SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED)) == (SWP_NOMOVE | SWP_NOSIZE))
                   ? Window->WindowRect
                   : Item->NewWindow;
        W32kScreenToParentRect(Window, &Rect);
        Pos->x = Rect.left;
        Pos->y = Rect.top;
        Pos->cx = Rect.right - Rect.left;
        Pos->cy = Rect.bottom - Rect.top;
        Pos->hwndInsertAfter = Item->TellTop ? HWND_TOP : Item->ToldAfter;
        W32kSendMessage(Window, WM_WINDOWPOSCHANGED, 0, (LPARAM)Pos, TRUE);
    }
    if (Item->RefreshFrame && W32kWindowAlive(Window))
        W32kRefreshFrame(Window);
    if (W32kWindowAlive(Window) && (Pos->flags & (SWP_NOSIZE | SWP_NOMOVE | SWP_FRAMECHANGED)) != (SWP_NOSIZE | SWP_NOMOVE))
        W32kNotifyWinEvent(EVENT_OBJECT_LOCATIONCHANGE, Window, OBJID_WINDOW, 0);
    if (W32kWindowAlive(Window) && (Pos->flags & (SWP_NOSIZE | SWP_NOMOVE)) != (SWP_NOSIZE | SWP_NOMOVE))
        W32kImeFollowsPlacement(Window);
    if (W32kWindowAlive(Window) && (Pos->flags & W32K_SWP_AGG_STATUSFLAGS) != W32K_SWP_AGG_NOPOSCHANGE)
        W32kNotifyStillMouse(Window->Desktop);
}

/* The change is painted before the first window is told, except for what SWP_DEFERERASE and SWP_NOREDRAW leave for later */
static
VOID
W32kErasePlacement(
    _In_ PW32K_PLACEMENT Item)
{
    PW32K_WINDOW Window = Item->Window;
    PW32K_WINDOW Target = Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Item->Active);

    if ((Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || (Item->Pos.flags & (SWP_DEFERERASE | SWP_NOREDRAW)) ||
        (Item->Pos.flags & W32K_SWP_AGG_STATUSFLAGS) == W32K_SWP_AGG_NOPOSCHANGE)
    {
        return;
    }
    if (Window->Parent != NULL && !(Window->Parent->Flags & W32K_WINDOW_DESKTOP))
        Target = Window->Parent;
    W32kEraseNow(Target, RDW_ERASENOW);
}

static
VOID
W32kReportReorder(
    _In_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Parent = Window->Parent;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Parent != NULL);

    W32kThreadLock(Parent, &Lock);
    W32kNotifyWinEvent(EVENT_OBJECT_REORDER, Parent, OBJID_CLIENT, 0);
    W32kThreadUnlock(&Lock);
}

/* Every window is asked before the first one moves, and every one is in its place before the first is told */
static
BOOLEAN
W32kRunPlacement(
    _Inout_updates_(Count) PW32K_PLACEMENT List,
    _In_ ULONG Count)
{
    PW32K_PLACEMENT Item;
    PW32K_WINDOW Window;
    BOOLEAN Result = FALSE;
    ULONG Index;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Count != 0);

    for (Index = 0; Index < Count; Index++)
        W32kThreadLock(List[Index].Window, &List[Index].Lock);
    for (Index = 0; Index < Count; Index++)
    {
        W32kAskPlacement(&List[Index]);
        if (List[Index].Requested)
            Result = List[Index].Active;
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (List[Index].Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            List[Index].Active = FALSE;
        if (List[Index].Active)
            W32kApplyPlacement(&List[Index]);
    }

    for (Index = 0; Index < Count; Index++)
    {
        Window = List[Index].Window;
        if (!List[Index].Reordered || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) || Window->Parent == NULL)
            continue;
        W32kReportReorder(Window);
        break;
    }
    for (Index = 0; Index < Count; Index++)
    {
        Item = &List[Index];
        Window = Item->Window;
        if (!Item->Active || Item->Passive || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) ||
            !W32kPlacementActivates(Window, Item->Pos.flags))
        {
            continue;
        }
        if ((Window->Style & (WS_CHILD | WS_POPUP)) != WS_CHILD)
            W32kActivateShownWindow(Window);
        else
            W32kSendMessage(Window, WM_CHILDACTIVATE, 0, 0, FALSE);
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (List[Index].Active)
            W32kErasePlacement(&List[Index]);
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (!List[Index].Active)
            continue;
        W32kFinishPlacement(&List[Index]);
        if (List[Index].NewDpi != 0 && W32kPlacementDpi(List[Index].Window, &List[Index].Window->WindowRect) == List[Index].NewDpi)
            W32kChangeWindowDpi(List[Index].Window, List[Index].NewDpi, &List[Index].DpiSize, W32K_DPI_KEEP_SIZE);
    }
    for (Index = Count; Index > 0; Index--)
        W32kThreadUnlock(&List[Index - 1].Lock);
    return Result;
}

#define W32K_PLACEMENT_PASSIVE 0x0001
#define W32K_PLACEMENT_REFRESH_FRAME 0x0002

static
BOOLEAN
W32kPlaceWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags,
    _In_ ULONG Mode)
{
    W32K_PLACEMENT Single;
    PW32K_PLACEMENT List = &Single;
    W32K_POOL_LOCK PoolLock;
    WINDOWPOS Pos;
    BOOLEAN Passive;
    BOOLEAN Ignore;
    BOOLEAN Result;
    ULONG Limit;
    ULONG Count;
    ULONG Index;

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

    Limit = W32kPlacementLimit(Window, Flags);
    if (Limit > 1)
    {
        List = ExAllocatePoolZero(PagedPool, (SIZE_T)Limit * sizeof(*List), W32K_TAG_PLACEMENT);
        if (List == NULL)
        {
            W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return FALSE;
        }
        W32kPushPoolLock(List, W32K_TAG_PLACEMENT, &PoolLock);
    }
    /* A move of its own does not activate a WS_EX_NOACTIVATE window, one of a batch does */
    Passive = (Mode & W32K_PLACEMENT_PASSIVE) || (Window->ExStyle & WS_EX_NOACTIVATE);
    Count = W32kPlanPlacement(List, Limit, Window, &Pos, Passive);
    ASSERT(Count <= Limit);
    for (Index = 0; Index < Count; Index++)
    {
        List[Index].Passive = Passive;
        List[Index].RefreshFrame = (Mode & W32K_PLACEMENT_REFRESH_FRAME) && List[Index].Window == Window;
    }
    Result = Count != 0 && W32kRunPlacement(List, Count);
    if (List != &Single)
        W32kPopAndFreePoolLock(&PoolLock);
    return Result;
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
    return W32kPlaceWindow(Window, InsertAfter, X, Y, Width, Height, Flags, 0);
}

/* The active window goes to the top; its messages say so, yet the move does not activate it again. A visible window
 * with no other visible window above it is not asked. */
BOOLEAN
W32kRaiseActiveWindow(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if ((Window->Style & WS_VISIBLE) && !W32kHasVisibleWindowAbove(Window))
        return TRUE;
    return W32kPlaceWindow(Window, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE, W32K_PLACEMENT_PASSIVE);
}

BOOLEAN
W32kReframeWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Flags,
    _In_ BOOLEAN Refresh)
{
    ASSERT(Flags & SWP_FRAMECHANGED);
    ASSERT(Flags & SWP_NOACTIVATE);

    return W32kPlaceWindow(Window, NULL, 0, 0, 0, 0, Flags, Refresh ? W32K_PLACEMENT_REFRESH_FRAME : 0);
}

#define W32K_PLACE_MIN 0x0001
#define W32K_PLACE_MAX 0x0002
#define W32K_PLACE_RECT 0x0004
#define W32K_MINIMIZED_PARK (-32000)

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
    LONG Overhang;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&MinMax, sizeof(MinMax));
    MinMax.ptReserved.x = Window->WindowRect.left;
    MinMax.ptReserved.y = Window->WindowRect.top;

    Rect.left = Rect.top = 0;
    Rect.right = (Window->Parent != NULL) ? Window->Parent->ClientRect.right - Window->Parent->ClientRect.left : 0;
    Rect.bottom = (Window->Parent != NULL) ? Window->Parent->ClientRect.bottom - Window->Parent->ClientRect.top : 0;
    if (Window->Parent != NULL && (Window->Parent->Flags & W32K_WINDOW_DESKTOP))
        W32kGetPrimaryMonitorRect(&Rect);
    Overhang = W32kMaximizedOverhang(Window);
    W32kInflate(&Rect, Overhang, Overhang);

    MinMax.ptMaxSize.x = Rect.right - Rect.left;
    MinMax.ptMaxSize.y = Rect.bottom - Rect.top;
    if ((Style & (WS_DLGFRAME | WS_BORDER)) && !(Window->ExStyle & WS_EX_TOOLWINDOW))
    {
        MinMax.ptMinTrackSize.x = W32kWindowMetric(Window, SM_CXMINTRACK);
        MinMax.ptMinTrackSize.y = W32kWindowMetric(Window, SM_CYMINTRACK);
    }
    else
    {
        MinMax.ptMinTrackSize.x = 2 * Overhang;
        MinMax.ptMinTrackSize.y = 2 * Overhang;
    }
    MinMax.ptMaxTrackSize.x = W32kWindowMetric(Window, SM_CXMAXTRACK);
    MinMax.ptMaxTrackSize.y = W32kWindowMetric(Window, SM_CYMAXTRACK);
    MinMax.ptMaxPosition.x = -Overhang;
    MinMax.ptMaxPosition.y = -Overhang;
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
    if (MinMax.ptMaxSize.x == (Primary.right - Primary.left) + 2 * Overhang &&
        MinMax.ptMaxSize.y == (Primary.bottom - Primary.top) + 2 * Overhang)
    {
        MinMax.ptMaxSize.x = (Maximized.right - Maximized.left) + 2 * Overhang;
        MinMax.ptMaxSize.y = (Maximized.bottom - Maximized.top) + 2 * Overhang;
    }
    if (MinMax.ptMaxPosition.x == -Overhang && MinMax.ptMaxPosition.y == -Overhang)
    {
        MinMax.ptMaxPosition.x = Maximized.left - Overhang;
        MinMax.ptMaxPosition.y = Maximized.top - Overhang;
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
    /* With ARW_HIDE an unowned top-level window leaves the screen; an owned one has no taskbar button and stays visible */
    if ((Parent->Flags & W32K_WINDOW_DESKTOP) && Window->Owner == NULL && (W32kGetSystemMetric(SM_ARRANGE) & ARW_HIDE))
    {
        Point.x = Point.y = W32K_MINIMIZED_PARK;
        return Point;
    }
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

/* A window keeps its client area when its caption, menu bar or sizing border changes: the outer rectangle takes the difference */
VOID
W32kUpdateWindowFrame(
    _Inout_ PW32K_WINDOW Window,
    _In_ const W32K_FRAME_CHANGE *Change)
{
    UINT Flags = SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOCOPYBITS | SWP_NOZORDER;
    RECT Rect = Window->WindowRect;
    MINMAXINFO MinMax;
    INT Border = Change->Border;
    INT Height = 0;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!(Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)));

    if ((Window->Style & WS_CAPTION) == WS_CAPTION)
        Height = Change->Caption;
    else if (!(Window->Style & WS_THICKFRAME))
        Border = 0;

    if (Window->Style & WS_MINIMIZE)
    {
        if (Border != 0 && Window->NormalRect.right > Window->NormalRect.left &&
            Window->NormalRect.bottom > Window->NormalRect.top)
        {
            W32kInflate(&Window->NormalRect, Border, Border);
        }
        Border = 0;
    }
    else if (Window->Style & WS_MAXIMIZE)
    {
        Height = 0;
        if (Border != 0 && !(Window->Style & WS_CHILD))
        {
            MinMax = W32kGetMinMaxInfo(Window);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return;
            W32kMaximizedRect(&MinMax, &Rect);
            W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top, Flags);
            return;
        }
        Border = 0;
    }
    else if (W32kWindowHasMenu(Window))
    {
        Height += Change->Menu;
    }

    if (Height == 0 && Border == 0)
    {
        W32kSetWindowPos(Window, NULL, 0, 0, 0, 0, Flags | SWP_NOMOVE | SWP_NOSIZE | SWP_NOREDRAW);
        return;
    }
    W32kInflate(&Rect, Border, Border);
    Rect.bottom += Height;
    if (Window->Style & WS_CHILD)
        W32kScreenToClientRect(Window->Parent, &Rect);
    if (Border == 0)
        Flags |= SWP_NOMOVE;
    W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, max(0, Rect.right - Rect.left), max(0, Rect.bottom - Rect.top),
                     Flags);
}

static
VOID
W32kUpdateFramesOf(
    _In_ PW32K_WINDOW Parent,
    _In_ const W32K_FRAME_CHANGE *Change)
{
    W32K_THREAD_LOCK Lock;
    W32K_POOL_LOCK HandlesLock;
    PW32K_WINDOW Window;
    HWND *Handles;
    ULONG Count;
    ULONG Index;

    ASSERT(W32kIsUserLockedExclusive());

    Count = W32kSnapshotChildren(Parent, &Handles, &HandlesLock);
    for (Index = 0; Index < Count; Index++)
    {
        Window = W32kValidateWindow(Handles[Index]);
        if (Window == NULL || !W32kWindowAlive(Window) || Window->Thread == NULL)
            continue;
        W32kThreadLock(Window, &Lock);
        if (Window->Thread == W32kGetCurrentThread())
            W32kUpdateWindowFrame(Window, Change);
        else
            W32kPostFrameChange(Window, Change);
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            W32kUpdateFramesOf(Window, Change);
        W32kThreadUnlock(&Lock);
    }
    if (Handles != NULL)
        W32kFreeSnapshot(Handles, &HandlesLock);
}

VOID
NTAPI
W32kFrameMetricsChanged(
    _In_ PW32K_DESKTOP Desktop,
    _In_ INT Caption,
    _In_ INT Menu,
    _In_ INT Border)
{
    W32K_FRAME_CHANGE Change = { Caption, Menu, Border };
    PW32K_WINDOW Window;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Window = Desktop->FullState != NULL ? W32kGetDesktopWindow(Desktop) : NULL;
    if (Window != NULL && W32kGetCurrentThread() != NULL)
        W32kUpdateFramesOf(Window, &Change);
}

/* After a display or work area change the maximized top-level windows of a desktop take the maximized rectangle of their monitor */
VOID
W32kRefitMaximizedWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK Lock;
    MINMAXINFO MinMax;
    RECT Rect;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) == WS_MAXIMIZE);
    ASSERT(W32kIsTopLevelPlacement(Window));

    W32kThreadLock(Window, &Lock);
    MinMax = W32kGetMinMaxInfo(Window);
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && (Window->Style & (WS_MAXIMIZE | WS_MINIMIZE)) == WS_MAXIMIZE)
    {
        W32kMaximizedRect(&MinMax, &Rect);
        if ((Flags & SWP_FRAMECHANGED) || !RtlEqualMemory(&Rect, &Window->WindowRect, sizeof(Rect)))
        {
            W32kSetWindowPos(Window, NULL, Rect.left, Rect.top, Rect.right - Rect.left, Rect.bottom - Rect.top,
                             Flags | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    W32kThreadUnlock(&Lock);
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
    RECT Departed;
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
        if (W32kGetDepartedRect(Window, &Departed))
        {
            W32kForgetDepartedWindow(Window);
            Window->NormalRect = Departed;
        }
        W32kFollowRestoredDpi(Window);
        /* The active window hears of its activation before it moves back */
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && Window->Thread == W32kGetCurrentThread() &&
            W32kIsActiveWindow(Window))
        {
            if (W32kGetForegroundWindow() == NULL)
                W32kGrantForegroundRight(Window);
            if (Window != W32kGetForegroundWindow())
                W32kSetForegroundWindowLocked(Window, FALSE);
        }
        W32kThreadUnlock(&Lock);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return SWP_NOSIZE | SWP_NOMOVE;
        Placement.rcNormalPosition = Window->NormalRect;
        Flags |= SWP_NOCOPYBITS;
    }

    if (Minimize || (Window->Style & WS_MINIMIZE))
    {
        W32kQueryMinimizeRect(Window);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return SWP_NOSIZE | SWP_NOMOVE;
    }
    if (Minimize)
    {
        if (Window->Style & WS_MAXIMIZE)
            Window->Flags |= W32K_WINDOW_RESTORE_MAX;
        else
            Window->Flags &= ~W32K_WINDOW_RESTORE_MAX;
        if (W32kIsWindowArranged(Window))
            Window->ArrangedRect = Window->WindowRect;
        Input = W32kWindowInput(Window);
        if (Input != NULL && Input == W32kThreadInput(W32kGetCurrentThread()) && Input->Focus != NULL &&
            ((PW32K_WINDOW)Input->Focus == Window || W32kIsChildOf((PW32K_WINDOW)Input->Focus, Window)))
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
            /* The place of a window that got WS_MAXIMIZE while hidden is not where it goes when maximized */
            if ((Window->Style & WS_MAXIMIZE) && W32kIsTopLevelPlacement(Window))
                Window->MaxPosition.x = Window->MaxPosition.y = -1;
            MinMax = W32kGetMinMaxInfo(Window);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return SWP_NOSIZE | SWP_NOMOVE;
            OldStyle = Window->Style;
            Window->Arrangement = 0;
            W32kSetWindowStateStyle(Window, WS_MAXIMIZE, WS_MINIMIZE);
            if (OldStyle & WS_MINIMIZE)
                Window->Flags |= W32K_WINDOW_RESTORE_MAX;
            if (!(OldStyle & WS_MAXIMIZE))
                Flags |= W32K_SWP_STATECHANGED;
            W32kMaximizedRect(&MinMax, Rect);
            return Flags;

        case SW_NORMALNA:
        case SW_SHOWNOACTIVATE:
        case SW_SHOWNORMAL:
        case SW_RESTORE:
        case SW_SHOWDEFAULT:
            if (Command == SW_SHOWNOACTIVATE || Command == SW_NORMALNA)
                Window->Flags &= ~W32K_WINDOW_RESTORE_MAX;
            OldStyle = Window->Style;
            W32kSetWindowStateStyle(Window, 0, WS_MINIMIZE | WS_MAXIMIZE);
            if (OldStyle & WS_MINIMIZE)
            {
                W32kShowOwnedPopupsLocked(Window->Desktop, Window, TRUE);
                if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                    return SWP_NOSIZE | SWP_NOMOVE;
            }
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
            {
                if (Window->Arrangement == 0)
                    return Flags;
                W32kForgetArrangement(Window);
                *Rect = Placement.rcNormalPosition;
                return Flags;
            }
            *Rect = (Window->Arrangement != 0) ? Window->ArrangedRect : Placement.rcNormalPosition;
            return Flags | W32K_SWP_STATECHANGED;

        default:
            return Flags;
    }
}

/* A maximized or arranged window dragged by its caption gets its normal size back, with the pointer at the same part of the caption */
BOOLEAN
W32kRestoreDraggedWindow(
    _Inout_ PW32K_WINDOW Window,
    _In_ POINT Grip,
    _In_ POINT Point)
{
    WINDOWPLACEMENT Placement;
    UINT Flags = SWP_NOZORDER | SWP_FRAMECHANGED;
    RECT Rect = Window->WindowRect;
    LONG Width;
    LONG Height;
    LONG Left;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT((Window->Style & WS_MAXIMIZE) || W32kIsWindowArranged(Window));
    ASSERT(W32kIsTopLevelPlacement(Window));

    W32kGetWindowPlacementLocked(Window, &Placement);
    Width = Placement.rcNormalPosition.right - Placement.rcNormalPosition.left;
    Height = Placement.rcNormalPosition.bottom - Placement.rcNormalPosition.top;
    Left = Grip.x - Rect.left;
    if (Rect.right > Rect.left)
        Left = (LONG)((LONGLONG)Left * Width / (Rect.right - Rect.left));
    if (Window->Style & WS_MAXIMIZE)
        Flags |= W32K_SWP_STATECHANGED;
    Window->Arrangement = 0;
    W32kSetWindowStateStyle(Window, 0, WS_MINIMIZE | WS_MAXIMIZE);
    return W32kSetWindowPos(Window, HWND_TOP, Point.x - Left, Point.y - (Grip.y - Rect.top), Width, Height, Flags);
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
    else if (Window->Arrangement == 0)
    {
        Window->NormalRect = Rect;
    }
    W32kUpdateMaximizedPosition(Window);

    if (Window->Style & WS_MINIMIZE)
        Placement->showCmd = SW_SHOWMINIMIZED;
    else
        Placement->showCmd = (Window->Style & WS_MAXIMIZE) ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    if ((Window->Flags & W32K_WINDOW_RESTORE_MAX) || (Window->Style & WS_MAXIMIZE))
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
    {
        W32kPlaceDepartedWindow(Window, &Placement.rcNormalPosition);
        W32kMakeRectOnScreen(&Placement.rcNormalPosition);
    }

    if (Place & W32K_PLACE_MIN)
        Window->MinPosition = Placement.ptMinPosition;
    if (Place & W32K_PLACE_MAX)
    {
        Window->MaxPosition = Placement.ptMaxPosition;
        W32kUpdateMaximizedPosition(Window);
    }
    if (Place & W32K_PLACE_RECT)
    {
        Window->Arrangement = 0;
        if (Window->Style & WS_MINIMIZE)
            W32kForgetDepartedWindow(Window);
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
        if ((Place & W32K_PLACE_MAX) && !W32kIsEmptyPoint(Window->MaxPosition))
            W32kSetWindowPos(Window, NULL, Window->MaxPosition.x, Window->MaxPosition.y, 0, 0,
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
    BOOLEAN Child = (Style & (WS_CHILD | WS_POPUP)) == WS_CHILD;
    RECT NewPos = {0, 0, 0, 0};
    UINT Flags = 0;
    RECT Client;
    WPARAM SizeType;
    HWND InsertAfter = HWND_TOP;
    PW32K_WINDOW Next = NULL;
    W32K_THREAD_LOCK NextLock;
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_FULL_PROCESS FullProcess = (W32Thread != NULL) ? W32kFullProcess(W32Thread->Process) : NULL;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (WasVisible)
        Window->Flags &= ~W32K_WINDOW_NEED_SIZE;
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
            /* Only the active window is told of a place in the Z order */
            if ((Style & WS_CHILD) || !W32kIsActiveWindow(Window))
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            break;

        case SW_FORCEMINIMIZE:
            /* TODO: SW_FORCEMINIMIZE of a window whose thread does not respond */
            if ((Style & (WS_VISIBLE | WS_MINIMIZE)) != WS_VISIBLE)
                return WasVisible;
        case SW_SHOWMINNOACTIVE:
        case SW_MINIMIZE:
        case SW_SHOWMINIMIZED:
            if (Command != SW_SHOWMINIMIZED)
            {
                Flags |= SWP_NOACTIVATE;
                if (!Child && ((Style & WS_MINIMIZE) || (Window->ExStyle & WS_EX_TOPMOST)))
                    Flags |= SWP_NOZORDER;
            }
            Flags |= SWP_SHOWWINDOW;
            if (!(Style & WS_MINIMIZE))
            {
                Flags |= SWP_FRAMECHANGED;
                W32kShowOwnedPopupsLocked(Window->Desktop, Window, FALSE);
                if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                    return WasVisible;
            }
            Flags |= W32kMinMaximize(Window, Command, &NewPos);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return WasVisible;
            if ((Style & WS_MINIMIZE) && WasVisible)
                return WasVisible;
            if (Command != SW_SHOWMINIMIZED && (Flags & W32K_SWP_STATECHANGED) && !(Window->ExStyle & WS_EX_TOPMOST))
                InsertAfter = HWND_BOTTOM;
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
            if (Child || W32kIsImeLikeWindow(Window))
                Flags |= SWP_NOZORDER;
            break;

        case SW_SHOW:
            if (WasVisible)
                return TRUE;
            Flags |= SWP_SHOWWINDOW | SWP_NOSIZE | SWP_NOMOVE;
            if (Child)
                Flags |= SWP_NOACTIVATE | SWP_NOZORDER;
            break;

        case SW_SHOWNOACTIVATE:
        case SW_RESTORE:
        case SW_SHOWNORMAL:
        case SW_SHOWDEFAULT:
            if (Command == SW_SHOWNOACTIVATE)
                Flags |= SWP_NOACTIVATE;
            if (!WasVisible)
                Flags |= SWP_SHOWWINDOW;
            if ((Style & (WS_MINIMIZE | WS_MAXIMIZE)) || Window->Arrangement != 0)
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
                if (Command == SW_SHOWNOACTIVATE)
                    Flags |= SWP_NOZORDER;
            }
            if (Child && !(Flags & W32K_SWP_STATECHANGED))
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

    /* A window whose class saves the bits below it is active before it shows */
    if (Command == SW_SHOWNORMAL && !WasVisible && !(Style & (WS_MINIMIZE | WS_MAXIMIZE | WS_CHILD | WS_DISABLED)) &&
        (Window->Class->Style & CS_SAVEBITS) && !(Window->ExStyle & WS_EX_NOACTIVATE) && !(Flags & SWP_NOACTIVATE) &&
        Window->Thread == W32Thread)
    {
        if (W32kActivateTopLevel(W32Thread, Window, FALSE, FALSE))
            Flags |= SWP_NOZORDER;
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
        Flags |= SWP_NOACTIVATE;
    }

    if ((Command == SW_MINIMIZE || Command == SW_FORCEMINIMIZE) && (Flags & W32K_SWP_STATECHANGED))
        Next = W32kFindActiveAfterMinimize(Window);
    if (Next != NULL)
        W32kThreadLock(Next, &NextLock);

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
        if ((Style & WS_MINIMIZE) && !(Window->Style & WS_MINIMIZE) && !(Flags & SWP_NOACTIVATE) &&
            Window->Thread == W32kGetCurrentThread() && Window != (PW32K_WINDOW)W32kThreadInput(Window->Thread)->Active)
        {
            W32kGrantForegroundRight(Window);
        }
        W32kSetWindowPos(Window, InsertAfter, NewPos.left, NewPos.top, NewPos.right - NewPos.left,
                         NewPos.bottom - NewPos.top, Flags);
    }
    if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && ((Style ^ Window->Style) & WS_MINIMIZE))
    {
        W32kNotifyWinEvent((Window->Style & WS_MINIMIZE) ? EVENT_SYSTEM_MINIMIZESTART : EVENT_SYSTEM_MINIMIZEEND, Window,
                           OBJID_WINDOW, 0);
    }
    if (Command == SW_SHOWMAXIMIZED && (Style & WS_MINIMIZE) && !(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        W32kShowOwnedPopupsLocked(Window->Desktop, Window, TRUE);
    if (Next != NULL)
    {
        if (W32kCanActivate(Next))
            W32kSetForegroundWindowLocked(Next, FALSE);
        W32kThreadUnlock(&NextLock);
    }
    if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
        return WasVisible;

    if (Command == SW_HIDE || Command == SW_MINIMIZE || Command == SW_FORCEMINIMIZE)
    {
        W32kRevertFocus(Window);
        if (Command == SW_HIDE || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            return WasVisible;
    }

    if (Window->Flags & W32K_WINDOW_NEED_SIZE)
    {
        Window->Flags &= ~W32K_WINDOW_NEED_SIZE;
        Client = Window->ClientRect;
        W32kOffsetFromParent(Window, &Client);
        SizeType = (Window->Style & WS_MINIMIZE) ? SIZE_MINIMIZED :
                   (Window->Style & WS_MAXIMIZE) ? SIZE_MAXIMIZED : SIZE_RESTORED;
        W32kSendMessage(Window, WM_SIZE, SizeType, MAKELONG(Client.right - Client.left, Client.bottom - Client.top), FALSE);
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
            W32kSendMessage(Window, WM_MOVE, 0, MAKELONG(Client.left, Client.top), FALSE);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
    }

    /* A window restored from minimized takes the focus */
    if ((Style & WS_MINIMIZE) && !(Window->Style & WS_MINIMIZE) && !(Flags & SWP_NOACTIVATE) &&
        W32kWindowInput(Window) == W32kThreadInput(W32kGetCurrentThread()))
    {
        if (W32kIsTopLevelPlacement(Window) && W32kGetForegroundWindow() == NULL)
        {
            W32kSetForegroundWindowLocked(Window, FALSE);
            if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
                return WasVisible;
        }
        W32kSetFocus(Window);
        if (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED)
            return WasVisible;
        if (W32kIsTopLevelPlacement(Window))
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

/* Behind all other windows, by the thread that owns the window */
VOID
W32kSendToBottom(
    _In_ PW32K_WINDOW Window)
{
    const UINT Flags = SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(W32kWindowAlive(Window));

    if (W32kIsOtherQueueWindow(Window))
        W32kPostWindowPos(Window, HWND_BOTTOM, 0, 0, 0, 0, Flags | SWP_ASYNCWINDOWPOS);
    else
        W32kSetWindowPos(Window, HWND_BOTTOM, 0, 0, 0, 0, Flags);
}

static
BOOL
W32kSetWindowPosService(
    _In_ HWND Handle,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags,
    _In_ BOOLEAN Move)
{
    PW32K_WINDOW Window;
    BOOLEAN Done;
    ULONG Dpi;

    PAGED_CODE();

    if (Flags & ~W32K_SWP_VALID_FLAGS)
    {
        W32kSetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_ACCESS_DENIED);
        return FALSE;
    }
    if (Window->GoneParent != NULL && !Move)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiWindowPosToPhysical(Window, (PLONG)&X, (PLONG)&Y, (PLONG)&Width, (PLONG)&Height, Flags, Dpi);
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
NtUserSetWindowPos(
    _In_ HWND Handle,
    _In_opt_ HWND InsertAfter,
    _In_ INT X,
    _In_ INT Y,
    _In_ INT Width,
    _In_ INT Height,
    _In_ UINT Flags)
{
    return W32kSetWindowPosService(Handle, InsertAfter, X, Y, Width, Height, Flags, FALSE);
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
    return W32kSetWindowPosService(Handle, NULL, X, Y, Width, Height,
                                   SWP_NOZORDER | SWP_NOACTIVATE | (Repaint ? 0 : SWP_NOREDRAW), TRUE);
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
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE))
    {
        W32kLeaveUser();
        return (Window->Style & WS_VISIBLE) != 0;
    }
    if (Window->GoneParent != NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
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
    ULONG Dpi;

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
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiWindowPosToPhysical(Window, (PLONG)&X, (PLONG)&Y, (PLONG)&Width, (PLONG)&Height, Flags, Dpi);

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

/* Adds one deferred position to the list; a window an earlier position brought along takes its own position in place */
static
ULONG
W32kPlanDeferred(
    _Inout_updates_(Capacity) PW32K_PLACEMENT List,
    _In_ ULONG Count,
    _In_ ULONG Capacity,
    _In_ PW32K_WINDOW Window,
    _In_ const WINDOWPOS *Pos,
    _In_ BOOLEAN Passive)
{
    WINDOWPOS Alone = *Pos;
    PW32K_PLACEMENT New = &List[Count];
    ULONG Added, Index, Other, Kept;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(Count < Capacity);

    for (Index = 0; Index < Count; Index++)
    {
        if (List[Index].Window != Window)
            continue;
        Alone.flags |= SWP_NOOWNERZORDER;
        RtlZeroMemory(&List[Index], sizeof(List[Index]));
        W32kPlanPlacement(&List[Index], 1, Window, &Alone, Passive);
        List[Index].Pos.flags = Pos->flags;
        List[Index].AskedFlags = Pos->flags;
        List[Index].Passive = Passive;
        return Count;
    }

    Added = W32kPlanPlacement(New, Capacity - Count, Window, Pos, Passive);
    ASSERT(Added <= Capacity - Count);
    Kept = 0;
    for (Index = 0; Index < Added; Index++)
    {
        for (Other = 0; Other < Count && List[Other].Window != New[Index].Window; Other++)
            NOTHING;
        if (Other != Count)
            continue;
        if (Kept != Index)
            New[Kept] = New[Index];
        New[Kept].Passive = Passive;
        Kept++;
    }
    if (Kept != Added)
        RtlZeroMemory(&New[Kept], (SIZE_T)(Added - Kept) * sizeof(*New));
    return Count + Kept;
}

/* The deferred positions run as one: every window is asked, then every one moves, then every one is told */
BOOL
NTAPI
NtUserEndDeferWindowPosEx(
    _In_ HDWP DeferHandle,
    _In_ BOOL Async)
{
    PW32K_DEFER_POS Defer;
    PW32K_WINDOW Window;
    PWINDOWPOS Positions;
    PW32K_PLACEMENT List = NULL;
    W32K_POOL_LOCK PoolLock;
    WINDOWPOS Pos;
    ULONG Count, Index;
    ULONG Limit = 0;
    ULONG Planned = 0;
    BOOLEAN Activates = TRUE;
    BOOLEAN Ignore;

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
        Pos = Positions[Index];
        Window = W32kValidateWindow(Pos.hwnd);
        if (Window == NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
        {
            Positions[Index].hwnd = NULL;
            continue;
        }
        Positions[Index].flags &= ~(W32K_SWP_NOCLIENTSIZE | W32K_SWP_NOCLIENTMOVE | W32K_SWP_STATECHANGED);
        if (Async && W32kIsOtherQueueWindow(Window))
        {
            W32kPostWindowPos(Window, Pos.hwndInsertAfter, Pos.x, Pos.y, Pos.cx, Pos.cy, Positions[Index].flags);
            Positions[Index].hwnd = NULL;
            continue;
        }
        if (!W32kCheckInsertAfter(Window, &Positions[Index], &Ignore) || Ignore)
        {
            Positions[Index].hwnd = NULL;
            continue;
        }
        Limit += W32kPlacementLimit(Window, Positions[Index].flags);
    }
    if (Limit != 0)
        List = ExAllocatePoolZero(PagedPool, (SIZE_T)Limit * sizeof(*List), W32K_TAG_PLACEMENT);
    if (List != NULL)
    {
        W32kPushPoolLock(List, W32K_TAG_PLACEMENT, &PoolLock);
        for (Index = 0; Index < Count; Index++)
        {
            Window = Positions[Index].hwnd != NULL ? W32kValidateWindow(Positions[Index].hwnd) : NULL;
            if (Window == NULL)
                continue;
            /* The first window that asks for it is activated, a WS_EX_NOACTIVATE one too, and no other */
            Planned = W32kPlanDeferred(List, Planned, Limit, Window, &Positions[Index], !Activates);
            if (!(Positions[Index].flags & SWP_NOACTIVATE))
                Activates = FALSE;
        }
        if (Planned != 0)
            W32kRunPlacement(List, Planned);
        W32kPopAndFreePoolLock(&PoolLock);
    }
    W32kLeaveUser();
    ExFreePoolWithTag(Positions, W32K_TAG_DEFERPOS);
    if (Limit != 0 && List == NULL)
    {
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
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
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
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
    ULONG Dpi;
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
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiConvertPlacement(Window, &Placement, Dpi, TRUE);
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserPlacement, sizeof(*UserPlacement), 1);
        RtlCopyMemory(UserPlacement, &Placement, sizeof(Placement));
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
    ULONG Dpi;

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
        W32kDpiConvertPlacement(Window, Placement, Dpi, FALSE);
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
        Owner = W32kValidateWindowToChange(OwnerHandle);
        if (Owner == NULL)
        {
            W32kLeaveUser();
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

/* SW_NORMALNA with no option and SW_SHOWNORMAL with option 1 bring a maximized or minimized MDI child back without the
 * messages of ShowWindow; every other command is a ShowWindow */
/* FIXME: the result stands in until measured */
BOOL
APIENTRY
NtUserMinMaximize(
    _In_ HWND Handle,
    _In_ UINT Command,
    _In_ BOOL Option)
{
    BOOLEAN Restore = (Command == SW_NORMALNA && Option == 0) || (Command == SW_SHOWNORMAL && Option == 1);
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    RECT NewPos;
    UINT Flags;

    PAGED_CODE();

    if (Command > SW_MAX && !Restore)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL || (Window->Flags & (W32K_WINDOW_DESKTOP | W32K_WINDOW_MESSAGE)))
    {
        W32kLeaveUser();
        W32kSetLastError(Window == NULL ? ERROR_INVALID_WINDOW_HANDLE : ERROR_ACCESS_DENIED);
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    if (Restore)
    {
        Flags = W32kMinMaximize(Window, Command, &NewPos);
        if (!(Window->Flags & W32K_WINDOW_KERNEL_DESTROYED) && (Flags & W32K_SWP_STATECHANGED))
        {
            Flags |= SWP_FRAMECHANGED;
            if (Command == SW_NORMALNA)
                Flags |= SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOZORDER;
            W32kSetWindowPos(Window, HWND_TOP, NewPos.left, NewPos.top, NewPos.right - NewPos.left,
                             NewPos.bottom - NewPos.top, Flags);
        }
    }
    else
    {
        W32kShowWindow(Window, Command);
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
