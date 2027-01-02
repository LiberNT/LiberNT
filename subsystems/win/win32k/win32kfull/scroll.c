/*
 * Scrollbar control
 *
 * Copyright 1993 Martin Ayotte
 * Copyright 1994, 1996 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "userp.h"
#include "dpivirt.h"
#include "gdi/gdip.h"

#define W32K_SCROLL_MIN_RECT 4
#define W32K_SCROLL_MIN_THUMB 17
#define W32K_SCROLL_ARROW_THUMB_OVERLAP 0
#define W32K_SCROLL_FIRST_DELAY 200
#define W32K_SCROLL_REPEAT_DELAY 50
#define W32K_SCROLL_TIMER 0

#define W32K_SA_SSI_HIDE 0x0001
#define W32K_SA_SSI_SHOW 0x0002
#define W32K_SA_SSI_REFRESH 0x0004
#define W32K_SA_SSI_REPAINT_ARROWS 0x0008

#define W32K_SCROLL_GRAY_CARET ((HBITMAP)(ULONG_PTR)1)

static
INT
W32kScrollMulDiv(
    _In_ INT A,
    _In_ INT B,
    _In_ INT C)
{
    LONGLONG Result;

    if (C == 0)
        return -1;
    if (C < 0)
    {
        A = -A;
        C = -C;
    }
    if ((A < 0 && B < 0) || (A >= 0 && B >= 0))
        Result = ((LONGLONG)A * B + C / 2) / C;
    else
        Result = ((LONGLONG)A * B - C / 2) / C;
    if (Result > MAXLONG || Result < -MAXLONG)
        return -1;
    return (INT)Result;
}

static
BOOLEAN
W32kScrollPtInRect(
    _In_ const RECT *Rect,
    _In_ POINT Point)
{
    return Point.x >= Rect->left && Point.x < Rect->right && Point.y >= Rect->top && Point.y < Rect->bottom;
}

static
UINT
W32kScrollDpi(
    _In_ PW32K_WINDOW Window)
{
    ULONG VirtualDpi = W32kWindowVirtualDpi(Window);

    if (VirtualDpi != 0)
        return VirtualDpi;
    if (Window->View != NULL && Window->View->Dpi != 0)
        return Window->View->Dpi;
    return USER_DEFAULT_SCREEN_DPI;
}

static
PW32K_SCROLL_TRACK
W32kScrollTrack(VOID)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_QUEUE Queue = (W32Thread != NULL) ? W32kThreadQueue(W32Thread) : NULL;

    return (Queue != NULL) ? &Queue->ScrollTrack : NULL;
}

static
PW32K_WINDOW
W32kScrollParent(
    _In_ PW32K_WINDOW Window)
{
    if (Window->Style & WS_POPUP)
        return Window->Owner;
    if (Window->Style & WS_CHILD)
        return Window->Parent;
    return NULL;
}

static
PW32K_SCROLL_VIEW
W32kWindowScrollView(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Allocate)
{
    PW32K_SCROLL_VIEW Scroll;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Scroll != NULL || !Allocate)
        return Window->Scroll;
    if (Window->Desktop == NULL || Window->View == NULL || (Window->Flags & W32K_WINDOW_KERNEL_DESTROYED))
        return NULL;
    Scroll = W32kAllocateDesktopHeap(Window->Desktop, sizeof(*Scroll));
    if (Scroll == NULL)
        return NULL;
    RtlZeroMemory(Scroll, sizeof(*Scroll));
    Scroll->Horizontal.Maximum = 100;
    Scroll->Horizontal.Flags = ESB_ENABLE_BOTH;
    Scroll->Vertical = Scroll->Horizontal;
    Window->Scroll = Scroll;
    WriteULongRelease(&Window->View->ScrollOffset, W32kDesktopHeapOffset(Window->Desktop, Scroll));
    return Scroll;
}

VOID
W32kFreeWindowScroll(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Scroll == NULL)
        return;
    if (Window->View != NULL)
        WriteULongRelease(&Window->View->ScrollOffset, 0);
    W32kFreeDesktopHeap(Window->Desktop, Window->Scroll);
    Window->Scroll = NULL;
}

static
PW32K_SCROLL_INFO
W32kScrollInfo(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ BOOLEAN Allocate)
{
    PW32K_SCROLL_BAR_DATA Data;
    PW32K_SCROLL_VIEW Scroll;

    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return NULL;

    switch (Bar)
    {
        case SB_HORZ:
        case SB_VERT:
            Scroll = W32kWindowScrollView(Window, Allocate);
            if (Scroll == NULL)
                return NULL;
            return (Bar == SB_HORZ) ? &Scroll->Horizontal : &Scroll->Vertical;

        case SB_CTL:
            if (Window->View == NULL ||
                Window->WindowExtra < (LONG)sizeof(W32K_SCROLL_BAR_DATA))
                return NULL;
            Data = (PW32K_SCROLL_BAR_DATA)(Window->View + 1);
            return (Data->Magic == W32K_SCROLL_BAR_MAGIC) ? &Data->Info : NULL;

        default:
            return NULL;
    }
}

static
VOID
W32kScrollPublishTrack(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Tracking,
    _In_ INT Value)
{
    PW32K_SCROLL_VIEW Scroll = W32kWindowScrollView(Window, Tracking);

    if (Scroll == NULL)
        return;
    Scroll->TrackValue = Value;
    WriteRelease((volatile LONG *)&Scroll->Tracking, Tracking ? TRUE : FALSE);
}

static
BOOLEAN
W32kShowScrollBarLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ BOOLEAN ShowHorizontal,
    _In_ BOOLEAN ShowVertical)
{
    ULONG Set = 0;
    ULONG Clear = 0;
    ULONG Previous;

    ASSERT(W32kIsUserLockedExclusive());

    switch (Bar)
    {
        case SB_CTL:
            W32kShowWindow(Window, ShowHorizontal ? SW_SHOW : SW_HIDE);
            return TRUE;

        case SB_HORZ:
            if (ShowHorizontal)
                Set = WS_HSCROLL;
            else
                Clear = WS_HSCROLL;
            break;

        case SB_VERT:
            if (ShowVertical)
                Set = WS_VSCROLL;
            else
                Clear = WS_VSCROLL;
            break;

        case SB_BOTH:
            Set = (ShowHorizontal ? WS_HSCROLL : 0) | (ShowVertical ? WS_VSCROLL : 0);
            Clear = (ShowHorizontal ? 0 : WS_HSCROLL) | (ShowVertical ? 0 : WS_VSCROLL);
            break;

        default:
            return FALSE;
    }

    Previous = Window->Style;
    Window->Style = (Previous | Set) & ~Clear;
    if ((Previous & Clear) == 0 && (Previous & Set) == Set)
        return FALSE;

    W32kUpdateWindowView(Window);
    W32kInvalidateDces();
    W32kSetWindowPos(Window, NULL, 0, 0, 0, 0,
                     SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED);
    return TRUE;
}

/* A theme without scroll arrows gives the whole bar to the track */
static
INT
W32kScrollArrowSize(
    _In_ PW32K_WINDOW Window)
{
    return W32kLntScrollMetrics()->bNoArrows ? 0 : W32kWindowMetric(Window, SM_CXVSCROLL);
}

/* The extent of a range wraps at 32 bits and counts the distance of its ends in either direction */
static
UINT
W32kScrollMaxPage(
    _In_ INT Minimum,
    _In_ INT Maximum)
{
    UINT Extent = (UINT)Maximum - (UINT)Minimum;

    return (Extent > MAXLONG ? 0 - Extent : Extent) + 1;
}

static
INT
W32kScrollMaxPosition(
    _In_ PW32K_SCROLL_INFO Info)
{
    UINT Page = (UINT)Info->Page;

    return (INT)((UINT)Info->Maximum - (Page != 0 ? Page - 1 : 0));
}

static
INT
W32kScrollThumbSize(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_SCROLL_INFO Info,
    _In_ INT Pixels)
{
    INT Dpi = (INT)W32kScrollDpi(Window);
    INT MinThumb = W32kScrollMulDiv(W32kLntScrollMetrics()->iMinThumb, Dpi, USER_DEFAULT_SCREEN_DPI);
    INT Size;

    ASSERT(W32kLntScrollMetrics()->iMinThumb >= 0);

    if (Info->Page != 0)
    {
        Size = W32kScrollMulDiv(Pixels, Info->Page, Info->Maximum - Info->Minimum + 1);
        MinThumb = max(MinThumb, W32kScrollMulDiv(W32K_SCROLL_MIN_THUMB, Dpi, USER_DEFAULT_SCREEN_DPI));
    }
    else
    {
        Size = W32kWindowMetric(Window, SM_CXVSCROLL);
    }
    return max(Size, MinThumb);
}

/* The rectangle of the bar in window coordinates for SB_HORZ and SB_VERT, client coordinates for SB_CTL */
/* The client area in the coordinates of the window DC, which run leftwards in a WS_EX_LAYOUTRTL window */
static
VOID
W32kClientInWindow(
    _In_ PW32K_WINDOW Window,
    _Out_ PRECT Rect)
{
    *Rect = Window->ClientRect;
    if (Window->ExStyle & WS_EX_LAYOUTRTL)
    {
        Rect->left = Window->WindowRect.right - Window->ClientRect.right;
        Rect->right = Window->WindowRect.right - Window->ClientRect.left;
        W32kOffsetRect(Rect, 0, -Window->WindowRect.top);
        return;
    }
    W32kOffsetRect(Rect, -Window->WindowRect.left, -Window->WindowRect.top);
}

static
BOOLEAN
W32kGetScrollBarRect(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _Out_ PRECT Rect,
    _Out_ PINT ArrowSize,
    _Out_ PINT ThumbSize,
    _Out_ PINT ThumbPosition)
{
    PW32K_SCROLL_INFO Info;
    BOOLEAN Vertical;
    INT Arrow = W32kScrollArrowSize(Window);
    INT MinRect = W32kScrollMulDiv(W32K_SCROLL_MIN_RECT, (INT)W32kScrollDpi(Window), USER_DEFAULT_SCREEN_DPI);
    INT Pixels;
    INT Max;

    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(MinRect > 0);

    RtlZeroMemory(Rect, sizeof(*Rect));
    *ArrowSize = 0;
    *ThumbSize = 0;
    *ThumbPosition = 0;
    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return FALSE;

    switch (Bar)
    {
        case SB_HORZ:
            W32kClientInWindow(Window, Rect);
            Rect->top = Rect->bottom;
            Rect->bottom += W32kWindowMetric(Window, SM_CYHSCROLL);
            Vertical = FALSE;
            break;

        case SB_VERT:
            W32kClientInWindow(Window, Rect);
            if (Window->ExStyle & WS_EX_LEFTSCROLLBAR)
            {
                Rect->right = Rect->left;
                Rect->left -= W32kWindowMetric(Window, SM_CXVSCROLL);
            }
            else
            {
                Rect->left = Rect->right;
                Rect->right += W32kWindowMetric(Window, SM_CXVSCROLL);
            }
            Vertical = TRUE;
            break;

        case SB_CTL:
            Rect->right = Window->ClientRect.right - Window->ClientRect.left;
            Rect->bottom = Window->ClientRect.bottom - Window->ClientRect.top;
            Vertical = (Window->Style & SBS_VERT) != 0;
            break;

        default:
            return FALSE;
    }

    Pixels = Vertical ? Rect->bottom - Rect->top : Rect->right - Rect->left;
    if (Pixels <= 2 * Arrow + MinRect)
    {
        *ArrowSize = (Pixels > MinRect) ? (Pixels - MinRect) / 2 : 0;
        return Vertical;
    }

    Info = W32kScrollInfo(Window, Bar, TRUE);
    if (Info == NULL)
        return FALSE;

    *ArrowSize = Arrow;
    Pixels -= 2 * (Arrow - W32K_SCROLL_ARROW_THUMB_OVERLAP);
    *ThumbSize = W32kScrollThumbSize(Window, Info, Pixels);

    Pixels -= *ThumbSize;
    if (Pixels < 0 || (Info->Flags & ESB_DISABLE_BOTH) == ESB_DISABLE_BOTH)
    {
        *ThumbPosition = 0;
        *ThumbSize = 0;
        return Vertical;
    }

    Max = W32kScrollMaxPosition(Info);
    *ThumbPosition = *ArrowSize - W32K_SCROLL_ARROW_THUMB_OVERLAP;
    if (Info->Minimum < Max)
        *ThumbPosition += W32kScrollMulDiv(Pixels, Info->Position - Info->Minimum, Max - Info->Minimum);
    return Vertical;
}

static
VOID
W32kSetScrollPainted(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ BOOLEAN Painted)
{
    PW32K_SCROLL_INFO Info;

    if (Bar != SB_HORZ && Bar != SB_VERT)
        return;
    Info = W32kScrollInfo(Window, Bar, FALSE);
    if (Info != NULL)
        Info->Painted = Painted;
}

VOID
W32kResetScrollPainted(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    if (Window->Style & WS_HSCROLL)
        W32kSetScrollPainted(Window, SB_HORZ, FALSE);
    if (Window->Style & WS_VSCROLL)
        W32kSetScrollPainted(Window, SB_VERT, FALSE);
}

static
BOOLEAN
W32kIsScrollPainted(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar)
{
    PW32K_SCROLL_INFO Info;

    if (Bar != SB_HORZ && Bar != SB_VERT)
        return FALSE;
    Info = W32kScrollInfo(Window, Bar, FALSE);
    return Info != NULL && Info->Painted;
}

static
VOID
W32kDrawScrollBar(
    _Inout_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ INT Bar,
    _In_ INT HitTest,
    _In_ BOOLEAN Arrows,
    _In_ BOOLEAN Interior)
{
    W32K_DRAW_SCROLL_BAR_PARAMS Params;
    PW32K_SCROLL_TRACK Track;
    PW32K_SCROLL_INFO Info;
    RECT Clip;
    ULONG Dpi;
    INT Level = 0;
    INT MaxSize;
    INT Position;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window) || Dc == NULL)
        return;
    if ((Bar == SB_VERT && !(Window->Style & WS_VSCROLL)) || (Bar == SB_HORZ && !(Window->Style & WS_HSCROLL)))
        return;
    if (!W32kIsWindowDrawable(Window, FALSE))
        return;
    Track = W32kScrollTrack();
    Info = W32kScrollInfo(Window, Bar, TRUE);
    if (Track == NULL || Info == NULL)
        return;
    if (Bar != SB_CTL && Info->Minimum >= W32kScrollMaxPosition(Info))
        return;

    RtlZeroMemory(&Params, sizeof(Params));
    Params.EnableFlags = Info->Flags;
    if (Bar == SB_CTL && (Window->Style & (SBS_SIZEGRIP | SBS_SIZEBOX)))
    {
        Params.Rect.right = Window->ClientRect.right - Window->ClientRect.left;
        Params.Rect.bottom = Window->ClientRect.bottom - Window->ClientRect.top;
    }
    else
    {
        Params.Vertical = W32kGetScrollBarRect(Window, Bar, &Params.Rect, &Params.ArrowSize, &Params.ThumbSize,
                                               &Params.ThumbPosition);
        if (Track->MovingThumb && Track->Info.Window == W32kWindowHandle(Window) && Track->Info.Bar == Bar)
        {
            MaxSize = Params.Vertical ? Params.Rect.bottom - Params.Rect.top : Params.Rect.right - Params.Rect.left;
            MaxSize -= Params.ArrowSize - W32K_SCROLL_ARROW_THUMB_OVERLAP + Params.ThumbSize;
            Position = Track->Info.ThumbPosition;
            if (Position < Params.ArrowSize - W32K_SCROLL_ARROW_THUMB_OVERLAP)
                Position = Params.ArrowSize - W32K_SCROLL_ARROW_THUMB_OVERLAP;
            else if (Position > MaxSize)
                Position = MaxSize;
            Params.ThumbPosition = Position;
        }
    }

    if (Params.Rect.left >= Params.Rect.right || Params.Rect.top >= Params.Rect.bottom)
        return;

    Params.Window = W32kWindowHandle(Window);
    Params.Dc = Dc;
    Params.Bar = Bar;
    Params.HitTest = (UINT)HitTest;
    Params.Tracking = Track->Info;
    Params.Arrows = Arrows;
    Params.Interior = Interior;
    Dpi = Bar == SB_CTL ? W32kWindowVirtualDpi(Window) : 0;
    if (Dpi != 0)
        Level = W32kDpiBeginScale(Dc, Dpi, W32K_DEFAULT_DPI);
    W32kCallClient(W32kCallbackDrawScrollBar, &Params, sizeof(Params), NULL, NULL);
    W32kDpiEndScale(Dc, Level);

    if ((Bar == SB_HORZ || Bar == SB_VERT) && W32kWindowAlive(Window) &&
        W32kGetAppClipBox(Dc, &Clip, NULL) != ERROR &&
        max(Params.Rect.left, Clip.left) < min(Params.Rect.right, Clip.right) &&
        max(Params.Rect.top, Clip.top) < min(Params.Rect.bottom, Clip.bottom))
    {
        W32kSetScrollPainted(Window, Bar, TRUE);
    }
}

VOID
W32kDrawNcScrollBars(
    _Inout_ PW32K_WINDOW Window,
    _In_ HDC Dc,
    _In_ BOOLEAN Horizontal,
    _In_ BOOLEAN Vertical)
{
    PW32K_SCROLL_TRACK Track = W32kScrollTrack();
    INT HitTest = (Track != NULL) ? Track->Info.HitTest : W32K_SCROLL_NOWHERE;

    ASSERT(W32kIsUserLockedExclusive());

    if (Horizontal)
        W32kDrawScrollBar(Window, Dc, SB_HORZ, HitTest, TRUE, TRUE);
    if (Vertical && W32kWindowAlive(Window))
        W32kDrawScrollBar(Window, Dc, SB_VERT, HitTest, TRUE, TRUE);
}

static
VOID
W32kRefreshScrollBar(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ BOOLEAN Arrows,
    _In_ BOOLEAN Interior)
{
    PW32K_SCROLL_TRACK Track = W32kScrollTrack();
    HDC Dc;

    if (Track == NULL || !W32kWindowAlive(Window))
        return;
    Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | (Bar == SB_CTL ? 0 : DCX_WINDOW));
    if (Dc == NULL)
        return;
    W32kDrawScrollBar(Window, Dc, Bar, Track->Info.HitTest, Arrows, Interior);
    W32kReleaseDc(Dc, FALSE);
}

/* The hit rectangle grows so that a drag can leave the bar and still move the thumb */
static
BOOLEAN
W32kPointInScrollRect(
    _In_ const RECT *Bar,
    _In_ POINT Point,
    _In_ BOOLEAN Vertical)
{
    RECT Rect = *Bar;
    LONG Width;

    if (Vertical)
    {
        Width = Bar->right - Bar->left;
        Rect.left -= Width * 8;
        Rect.right += Width * 8;
        Rect.top -= Width * 2;
        Rect.bottom += Width * 2;
    }
    else
    {
        Width = Bar->bottom - Bar->top;
        Rect.left -= Width * 2;
        Rect.right += Width * 2;
        Rect.top -= Width * 8;
        Rect.bottom += Width * 8;
    }
    return W32kScrollPtInRect(&Rect, Point);
}

static
INT
W32kScrollHitTest(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ POINT Point,
    _In_ BOOLEAN Dragging)
{
    INT ArrowSize;
    INT ThumbSize;
    INT ThumbPosition;
    BOOLEAN Vertical;
    RECT Rect;

    Vertical = W32kGetScrollBarRect(Window, Bar, &Rect, &ArrowSize, &ThumbSize, &ThumbPosition);
    if ((Dragging && !W32kPointInScrollRect(&Rect, Point, Vertical)) || !W32kScrollPtInRect(&Rect, Point))
        return W32K_SCROLL_NOWHERE;

    if (Vertical)
    {
        if (Point.y < Rect.top + ArrowSize)
            return W32K_SCROLL_TOP_ARROW;
        if (Point.y >= Rect.bottom - ArrowSize)
            return W32K_SCROLL_BOTTOM_ARROW;
        if (ThumbSize == 0)
            return W32K_SCROLL_TOP_RECT;
        Point.y -= Rect.top;
        if (Point.y < ThumbPosition)
            return W32K_SCROLL_TOP_RECT;
        if (Point.y >= ThumbPosition + ThumbSize)
            return W32K_SCROLL_BOTTOM_RECT;
    }
    else
    {
        if (Point.x < Rect.left + ArrowSize)
            return W32K_SCROLL_TOP_ARROW;
        if (Point.x >= Rect.right - ArrowSize)
            return W32K_SCROLL_BOTTOM_ARROW;
        if (ThumbSize == 0)
            return W32K_SCROLL_TOP_RECT;
        Point.x -= Rect.left;
        if (Point.x < ThumbPosition)
            return W32K_SCROLL_TOP_RECT;
        if (Point.x >= ThumbPosition + ThumbSize)
            return W32K_SCROLL_BOTTOM_RECT;
    }
    return W32K_SCROLL_THUMB;
}

static
INT
W32kGetThumbValue(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ const RECT *Rect,
    _In_ BOOLEAN Vertical,
    _In_ INT Position)
{
    PW32K_SCROLL_INFO Info;
    INT Arrow = W32kScrollArrowSize(Window);
    INT ThumbSize;
    INT Pixels;
    INT Range;

    Info = W32kScrollInfo(Window, Bar, FALSE);
    if (Info == NULL)
        return 0;

    Pixels = Vertical ? Rect->bottom - Rect->top : Rect->right - Rect->left;
    Pixels -= 2 * (Arrow - W32K_SCROLL_ARROW_THUMB_OVERLAP);
    if (Pixels <= 0)
        return Info->Minimum;

    ThumbSize = W32kScrollThumbSize(Window, Info, Pixels);
    Pixels -= ThumbSize;
    if (Pixels <= 0)
        return Info->Minimum;

    Position = max(0, Position - (Arrow - W32K_SCROLL_ARROW_THUMB_OVERLAP));
    if (Position > Pixels)
        Position = Pixels;
    if (Info->Page == 0)
        Range = Info->Maximum - Info->Minimum;
    else
        Range = Info->Maximum - Info->Minimum - Info->Page + 1;
    return Info->Minimum + W32kScrollMulDiv(Position, Range, Pixels);
}

static
POINT
W32kClipScrollPoint(
    _In_ const RECT *Rect,
    _In_ POINT Point)
{
    if (Point.x < Rect->left)
        Point.x = Rect->left;
    else if (Point.x > Rect->right)
        Point.x = Rect->right;
    if (Point.y < Rect->top)
        Point.y = Rect->top;
    else if (Point.y > Rect->bottom)
        Point.y = Rect->bottom;
    return Point;
}

static
VOID
W32kScrollNotify(
    _In_opt_ PW32K_WINDOW Owner,
    _In_ BOOLEAN Vertical,
    _In_ WPARAM Code,
    _In_opt_ HWND Control)
{
    W32K_THREAD_LOCK Lock;

    if (Owner == NULL || !W32kWindowAlive(Owner))
        return;
    W32kThreadLock(Owner, &Lock);
    W32kSendMessage(Owner, Vertical ? WM_VSCROLL : WM_HSCROLL, Code, (LPARAM)Control, FALSE);
    W32kThreadUnlock(&Lock);
}

static
VOID
W32kUpdateScrollTimer(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Owner,
    _In_opt_ HWND Control,
    _In_ INT HitTest,
    _In_ UINT Message,
    _In_ WPARAM Code,
    _In_ BOOLEAN Vertical)
{
    PW32K_SCROLL_TRACK Track = W32kScrollTrack();
    HWND Handle = W32kWindowHandle(Window);

    if (Track == NULL)
        return;
    if (HitTest == Track->Info.HitTest)
    {
        if (!Track->TimerRunning || Message == WM_LBUTTONDOWN || Message == WM_SYSTIMER)
        {
            W32kScrollNotify(Owner, Vertical, Code, Control);
            Track->TimerRunning = TRUE;
            W32kSetSystemTimer(Handle, W32K_SCROLL_TIMER,
                               (Message == WM_LBUTTONDOWN) ? W32K_SCROLL_FIRST_DELAY : W32K_SCROLL_REPEAT_DELAY);
        }
    }
    else
    {
        Track->TimerRunning = FALSE;
        W32kKillSystemTimer(Handle, W32K_SCROLL_TIMER);
    }
}

static
VOID
W32kScrollReleaseCapture(
    _Inout_ PW32K_INPUT_QUEUE Input)
{
    if (Input->MenuOwner == NULL && Input->Capture != NULL)
        W32kSetCaptureLocked(Input, NULL);
}

static
VOID
W32kScrollTrackLeave(
    _In_ HWND Handle,
    _In_ DWORD Flags)
{
    TRACKMOUSEEVENT Tme;

    RtlZeroMemory(&Tme, sizeof(Tme));
    Tme.cbSize = sizeof(Tme);
    Tme.dwFlags = TME_QUERY;
    W32kTrackMouseEventLocked(&Tme);
    if ((Tme.dwFlags & Flags) == Flags && Tme.hwndTrack == Handle)
        return;
    RtlZeroMemory(&Tme, sizeof(Tme));
    Tme.cbSize = sizeof(Tme);
    Tme.dwFlags = Flags;
    Tme.hwndTrack = Handle;
    W32kTrackMouseEventLocked(&Tme);
}

static
VOID
W32kSizeBoxEvent(
    _Inout_ PW32K_WINDOW Window,
    _Inout_ PW32K_SCROLL_TRACK Track,
    _Inout_ PW32K_INPUT_QUEUE Input,
    _In_ UINT Message,
    _In_ POINT Point)
{
    HWND Handle = W32kWindowHandle(Window);

    switch (Message)
    {
        case WM_LBUTTONDOWN:
            W32kShowCaretLocked(Handle, FALSE);
            W32kSetCaptureLocked(Input, Window);
            Track->PreviousPoint = Point;
            Track->Info.HitTest = W32K_SCROLL_THUMB;
            break;

        case WM_MOUSEMOVE:
            Track->PreviousPoint = Point;
            break;

        case WM_LBUTTONUP:
            W32kScrollReleaseCapture(Input);
            Track->Info.HitTest = W32K_SCROLL_NOWHERE;
            if ((PW32K_WINDOW)Input->Focus == Window)
                W32kShowCaretLocked(Handle, TRUE);
            break;

        default:
            break;
    }
}

static
VOID
W32kScrollEvent(
    _Inout_ PW32K_WINDOW Window,
    _In_opt_ PW32K_WINDOW Owner,
    _In_ HDC Dc,
    _In_ INT Bar,
    _In_ UINT Message,
    _In_ POINT Point,
    _Inout_ PW32K_SCROLL_TRACK Track,
    _Inout_ PW32K_INPUT_QUEUE Input)
{
    HWND Handle = W32kWindowHandle(Window);
    HWND Control = (Bar == SB_CTL) ? Handle : NULL;
    INT HitTest = W32K_SCROLL_NOWHERE;
    INT ArrowSize;
    INT ThumbSize;
    INT ThumbPosition;
    INT Position;
    INT Value;
    BOOLEAN Vertical;
    BOOLEAN Captured;
    RECT Rect;

    Vertical = W32kGetScrollBarRect(Window, Bar, &Rect, &ArrowSize, &ThumbSize, &ThumbPosition);
    Captured = (Vertical == (Track->Info.Vertical != FALSE)) && (PW32K_WINDOW)Input->Capture == Window;

    switch (Message)
    {
        case WM_LBUTTONDOWN:
            W32kShowCaretLocked(Handle, FALSE);
            Track->Info.Vertical = Vertical;
            HitTest = W32kScrollHitTest(Window, Bar, Point, FALSE);
            Track->Info.HitTest = HitTest;
            Track->LastClickPosition = Vertical ? Point.y - Rect.top : Point.x - Rect.left;
            Track->LastMousePosition = Track->LastClickPosition;
            Track->TrackThumbPosition = ThumbPosition;
            Track->PreviousPoint = Point;
            if (Bar == SB_CTL && (Window->Style & WS_TABSTOP))
                W32kSetFocus(Window);
            if (!W32kWindowAlive(Window))
                return;
            W32kSetCaptureLocked(Input, Window);
            break;

        case WM_MOUSEMOVE:
            HitTest = W32kScrollHitTest(Window, Bar, Point, Captured);
            Track->PreviousPoint = Point;
            if (Bar == SB_CTL)
                W32kScrollTrackLeave(Handle, TME_LEAVE);
            break;

        case WM_NCMOUSEMOVE:
            HitTest = W32kScrollHitTest(Window, Bar, Point, Captured);
            Track->PreviousPoint = Point;
            if (Bar != SB_CTL)
                W32kScrollTrackLeave(Handle, TME_NONCLIENT | TME_LEAVE);
            break;

        case WM_NCMOUSELEAVE:
            if (Bar == SB_CTL)
                return;
            break;

        case WM_MOUSELEAVE:
            if (Bar != SB_CTL)
                return;
            break;

        case WM_LBUTTONUP:
            W32kScrollReleaseCapture(Input);
            if ((PW32K_WINDOW)Input->Focus == Window)
                W32kShowCaretLocked(Handle, TRUE);
            break;

        case WM_SYSTIMER:
            Point = Track->PreviousPoint;
            HitTest = W32kScrollHitTest(Window, Bar, Point, FALSE);
            break;

        default:
            return;
    }

    switch (Track->Info.HitTest)
    {
        case W32K_SCROLL_NOWHERE:
            /* A bar the application paints itself in WM_NCPAINT keeps its own hover look */
            if (Message == WM_MOUSEMOVE || Message == WM_MOUSELEAVE ||
                ((Message == WM_NCMOUSEMOVE || Message == WM_NCMOUSELEAVE) && W32kIsScrollPainted(Window, Bar)))
                W32kDrawScrollBar(Window, Dc, Bar, HitTest, TRUE, TRUE);
            break;

        case W32K_SCROLL_TOP_ARROW:
            W32kDrawScrollBar(Window, Dc, Bar, HitTest, TRUE, FALSE);
            W32kUpdateScrollTimer(Window, Owner, Control, HitTest, Message, SB_LINEUP, Vertical);
            break;

        case W32K_SCROLL_TOP_RECT:
            W32kDrawScrollBar(Window, Dc, Bar, HitTest, FALSE, TRUE);
            W32kUpdateScrollTimer(Window, Owner, Control, HitTest, Message, SB_PAGEUP, Vertical);
            break;

        case W32K_SCROLL_THUMB:
            if (Message == WM_LBUTTONDOWN)
            {
                Track->Info.Window = Handle;
                Track->Info.Bar = Bar;
                Track->Info.ThumbPosition = Track->TrackThumbPosition + Track->LastMousePosition -
                                            Track->LastClickPosition;
                Track->Info.ThumbValue = W32kGetThumbValue(Window, Bar, &Rect, Vertical, Track->Info.ThumbPosition);
                W32kScrollPublishTrack(Window, TRUE, Track->Info.ThumbValue);
                if (!Track->MovingThumb)
                {
                    Track->MovingThumb = TRUE;
                    W32kDrawScrollBar(Window, Dc, Bar, HitTest, FALSE, TRUE);
                }
            }
            else if (Message == WM_LBUTTONUP)
            {
                W32kDrawScrollBar(Window, Dc, Bar, W32K_SCROLL_NOWHERE, FALSE, TRUE);
            }
            else if (Message == WM_MOUSEMOVE)
            {
                if (!W32kPointInScrollRect(&Rect, Point, Vertical))
                {
                    Position = Track->LastClickPosition;
                }
                else
                {
                    Point = W32kClipScrollPoint(&Rect, Point);
                    Position = Vertical ? Point.y - Rect.top : Point.x - Rect.left;
                }
                if (Position != Track->LastMousePosition || !Track->MovingThumb)
                {
                    Track->LastMousePosition = Position;
                    Track->Info.ThumbPosition = Track->TrackThumbPosition + Position - Track->LastClickPosition;
                    Track->Info.ThumbValue = W32kGetThumbValue(Window, Bar, &Rect, Vertical,
                                                               Track->Info.ThumbPosition);
                    W32kScrollPublishTrack(Window, TRUE, Track->Info.ThumbValue);
                    W32kScrollNotify(Owner, Vertical, MAKEWPARAM(SB_THUMBTRACK, Track->Info.ThumbValue), Control);
                    Track->MovingThumb = TRUE;
                    W32kDrawScrollBar(Window, Dc, Bar, HitTest, FALSE, TRUE);
                }
            }
            break;

        case W32K_SCROLL_BOTTOM_RECT:
            W32kDrawScrollBar(Window, Dc, Bar, HitTest, FALSE, TRUE);
            W32kUpdateScrollTimer(Window, Owner, Control, HitTest, Message, SB_PAGEDOWN, Vertical);
            break;

        case W32K_SCROLL_BOTTOM_ARROW:
            W32kDrawScrollBar(Window, Dc, Bar, HitTest, TRUE, FALSE);
            W32kUpdateScrollTimer(Window, Owner, Control, HitTest, Message, SB_LINEDOWN, Vertical);
            break;

        default:
            break;
    }

    if (!W32kWindowAlive(Window))
        return;

    if (Message == WM_LBUTTONDOWN && HitTest == W32K_SCROLL_THUMB)
    {
        Value = W32kGetThumbValue(Window, Bar, &Rect, Vertical,
                                  Track->TrackThumbPosition + Track->LastMousePosition - Track->LastClickPosition);
        W32kScrollNotify(Owner, Vertical, MAKEWPARAM(SB_THUMBTRACK, Value), Control);
    }

    if (Message == WM_LBUTTONUP && W32kWindowAlive(Window))
    {
        HitTest = Track->Info.HitTest;
        Track->Info.HitTest = W32K_SCROLL_NOWHERE;
        if (HitTest == W32K_SCROLL_THUMB)
        {
            Value = W32kGetThumbValue(Window, Bar, &Rect, Vertical,
                                      Track->TrackThumbPosition + Track->LastMousePosition -
                                      Track->LastClickPosition);
            W32kScrollNotify(Owner, Vertical, MAKEWPARAM(SB_THUMBPOSITION, Value), Control);
        }
        W32kScrollNotify(Owner, Vertical, SB_ENDSCROLL, Control);

        if (W32kWindowAlive(Window))
            W32kScrollPublishTrack(Window, FALSE, 0);
        Track->Info.Window = NULL;
        Track->MovingThumb = FALSE;
        Track->TimerRunning = FALSE;
        W32kDrawScrollBar(Window, Dc, Bar, W32K_SCROLL_NOWHERE, TRUE, TRUE);
    }
}

/* Point is in client coordinates for SB_CTL and in window coordinates for SB_HORZ and SB_VERT */
static
VOID
W32kHandleScrollEventLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ UINT Message,
    _In_ POINT Point)
{
    W32K_THREAD_LOCK WindowLock;
    W32K_THREAD_LOCK OwnerLock;
    PW32K_SCROLL_TRACK Track;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Owner;
    HDC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Track = W32kScrollTrack();
    Input = W32kThreadInput(W32kGetCurrentThread());
    if (Track == NULL || Input == NULL || W32kScrollInfo(Window, Bar, FALSE) == NULL)
        return;
    if (Track->Info.HitTest == W32K_SCROLL_NOWHERE && Message != WM_LBUTTONDOWN && Message != WM_MOUSEMOVE &&
        Message != WM_MOUSELEAVE && Message != WM_NCMOUSEMOVE && Message != WM_NCMOUSELEAVE)
        return;

    if (Bar == SB_CTL && (Window->Style & (SBS_SIZEGRIP | SBS_SIZEBOX)))
    {
        W32kSizeBoxEvent(Window, Track, Input, Message, Point);
        return;
    }

    W32kThreadLock(Window, &WindowLock);
    Owner = (Bar == SB_CTL) ? W32kScrollParent(Window) : Window;
    if (Owner != NULL)
        W32kThreadLock(Owner, &OwnerLock);
    Dc = W32kGetDcEx(Window, NULL, DCX_CACHE | (Bar == SB_CTL ? 0 : DCX_WINDOW));

    W32kScrollEvent(Window, Owner, Dc, Bar, Message, Point, Track, Input);

    if (Dc != NULL)
        W32kReleaseDc(Dc, FALSE);
    if (Owner != NULL)
        W32kThreadUnlock(&OwnerLock);
    W32kThreadUnlock(&WindowLock);
}

VOID
W32kHandleScrollEvent(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ UINT Message,
    _In_ POINT Point)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = (W32Thread != NULL) ? W32kThreadInput(W32Thread) : NULL;
    W32K_POOL_LOCK InputLock;

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL)
        return;
    /* AttachThreadInput during a callback takes the thread to another queue */
    W32kLockInputQueue(Input, &InputLock);
    W32kHandleScrollEventLocked(Window, Bar, Message, Point);
    W32kUnlockInputQueue(&InputLock);
}

/* Point is in screen coordinates for SB_HORZ and SB_VERT and in client coordinates for SB_CTL */
static
VOID
W32kTrackScrollBarLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ POINT Point)
{
    W32K_THREAD_LOCK Lock;
    PW32K_THREAD W32Thread;
    PW32K_INPUT_QUEUE Input;
    POINT Origin = { 0, 0 };
    MSG Message;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    W32Thread = W32kGetCurrentThread();
    Input = W32kThreadInput(W32Thread);
    if (Input == NULL)
        return;

    if (Bar != SB_CTL)
    {
        /* The bars of a WS_EX_LAYOUTRTL window lie in its mirrored window coordinates, as its window DC draws them */
        if (Window->ExStyle & WS_EX_LAYOUTRTL)
        {
            Origin.x = Window->ClientRect.right - Window->WindowRect.right;
            Point.x = Window->WindowRect.right - Point.x;
        }
        else
        {
            Origin.x = Window->WindowRect.left - Window->ClientRect.left;
            Point.x -= Window->WindowRect.left;
        }
        Origin.y = Window->WindowRect.top - Window->ClientRect.top;
        Point.y -= Window->WindowRect.top;
    }

    W32kThreadLock(Window, &Lock);
    W32kHandleScrollEvent(Window, Bar, WM_LBUTTONDOWN, Point);
    do
    {
        if (!W32kDefGetTrackMessage(W32Thread, 0, 0, &Message))
            break;
        if (W32kCallMsgFilter(&Message, MSGF_SCROLLBAR))
            continue;
        if (Message.message == WM_LBUTTONUP || Message.message == WM_MOUSEMOVE ||
            Message.message == WM_MOUSELEAVE || Message.message == WM_NCMOUSEMOVE ||
            Message.message == WM_NCMOUSELEAVE ||
            (Message.message == WM_SYSTIMER && Message.wParam == W32K_SCROLL_TIMER))
        {
            Point.x = (SHORT)LOWORD(Message.lParam) - Origin.x;
            Point.y = (SHORT)HIWORD(Message.lParam) - Origin.y;
            W32kHandleScrollEvent(Window, Bar, Message.message, Point);
        }
        else
        {
            W32kDefDispatchTrackMessage(&Message);
        }
        if (!W32kWindowAlive(Window))
        {
            W32kScrollReleaseCapture(Input);
            break;
        }
    } while (Message.message != WM_LBUTTONUP && (PW32K_WINDOW)Input->Capture == Window);
    W32kThreadUnlock(&Lock);
}

VOID
W32kTrackScrollBar(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ POINT Point)
{
    PW32K_THREAD W32Thread = W32kGetCurrentThread();
    PW32K_INPUT_QUEUE Input = (W32Thread != NULL) ? W32kThreadInput(W32Thread) : NULL;
    W32K_POOL_LOCK InputLock;

    ASSERT(W32kIsUserLockedExclusive());

    if (Input == NULL)
        return;
    /* AttachThreadInput during a callback takes the thread to another queue */
    W32kLockInputQueue(Input, &InputLock);
    W32kTrackScrollBarLocked(Window, Bar, Point);
    W32kUnlockInputQueue(&InputLock);
}

static
BOOLEAN
W32kValidScrollInfo(
    _In_ const SCROLLINFO *Info)
{
    return Info->cbSize == sizeof(*Info) || Info->cbSize == sizeof(*Info) - sizeof(Info->nTrackPos);
}

static
BOOL
W32kGetScrollInfoLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _Inout_ LPSCROLLINFO Info)
{
    PW32K_SCROLL_TRACK Track;
    PW32K_SCROLL_INFO Scroll;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kValidScrollInfo(Info))
        return FALSE;
    Scroll = W32kScrollInfo(Window, Bar, FALSE);
    if (Scroll == NULL)
        return FALSE;

    if (Info->fMask & SIF_PAGE)
        Info->nPage = (UINT)Scroll->Page;
    if (Info->fMask & SIF_POS)
        Info->nPos = Scroll->Position;
    if ((Info->fMask & SIF_TRACKPOS) && Info->cbSize == sizeof(*Info))
    {
        Track = W32kScrollTrack();
        Info->nTrackPos = (Track != NULL && Track->Info.Window == W32kWindowHandle(Window)) ?
                          Track->Info.ThumbValue : Scroll->Position;
    }
    if (Info->fMask & SIF_RANGE)
    {
        Info->nMin = Scroll->Minimum;
        Info->nMax = Scroll->Maximum;
    }
    return (Info->fMask & SIF_ALL) != 0;
}

static
INT
W32kSetScrollInfoLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ const SCROLLINFO *Info,
    _In_ BOOL Redraw)
{
    PW32K_SCROLL_INFO Scroll;
    PBOOL RangeSet = NULL;
    /* The theme code draws the bars of a themed window itself */
    BOOLEAN Themed = (Info->fMask & SIF_THEMED) != 0;
    BOOLEAN Show;
    UINT NewFlags;
    ULONG Action = 0;
    INT Result = 0;
    INT Maximum;

    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kValidScrollInfo(Info))
        return 0;
    Scroll = W32kScrollInfo(Window, Bar, TRUE);
    if (Scroll == NULL)
        return 0;
    if (Bar != SB_CTL)
    {
        ASSERT(Bar == SB_HORZ || Bar == SB_VERT);
        ASSERT(Window->Scroll != NULL);
        RangeSet = &Window->Scroll->RangeSet[Bar];
    }
    /* The first range of a bar shows it even when it repeats the defaults, as the theme code does every time */
    Show = Themed || (RangeSet != NULL && !*RangeSet);

    /* SIF_RETURNPREV is not in the documentation: the call returns the position it replaces */
    if (Info->fMask & SIF_RETURNPREV)
        Result = Scroll->Position;

    if ((Info->fMask & SIF_PAGE) && Scroll->Page != (INT)Info->nPage)
    {
        Scroll->Page = (INT)Info->nPage;
        Action |= W32K_SA_SSI_REFRESH;
    }
    if ((Info->fMask & SIF_POS) && Scroll->Position != Info->nPos)
    {
        Scroll->Position = Info->nPos;
        Action |= W32K_SA_SSI_REFRESH;
    }
    if (Info->fMask & SIF_RANGE)
    {
        if (RangeSet != NULL)
            *RangeSet = TRUE;
        Maximum = max(Info->nMin, Info->nMax);
        if (Scroll->Minimum != Info->nMin || Scroll->Maximum != Maximum)
        {
            Action |= W32K_SA_SSI_REFRESH;
            Scroll->Minimum = Info->nMin;
            Scroll->Maximum = Maximum;
        }
    }

    if ((UINT)Scroll->Page > W32kScrollMaxPage(Scroll->Minimum, Scroll->Maximum))
        Scroll->Page = (INT)W32kScrollMaxPage(Scroll->Minimum, Scroll->Maximum);

    if (Scroll->Position < Scroll->Minimum)
        Scroll->Position = Scroll->Minimum;
    else if (Scroll->Position > W32kScrollMaxPosition(Scroll))
        Scroll->Position = W32kScrollMaxPosition(Scroll);

    /* SIF_DISABLENOSCROLL alone leaves the state of the bar as it is */
    if (Info->fMask & SIF_ALL)
    {
        if (Info->fMask & (SIF_RANGE | SIF_PAGE | SIF_DISABLENOSCROLL))
        {
            NewFlags = Scroll->Flags;
            if (Scroll->Minimum >= W32kScrollMaxPosition(Scroll))
            {
                if (Info->fMask & SIF_DISABLENOSCROLL)
                {
                    NewFlags = ESB_DISABLE_BOTH;
                    Action |= W32K_SA_SSI_REFRESH;
                }
                else if (Bar != SB_CTL && (Action & W32K_SA_SSI_REFRESH))
                {
                    Action = W32K_SA_SSI_HIDE;
                }
            }
            else if ((Info->fMask & ~SIF_THEMED) != SIF_PAGE)
            {
                NewFlags = ESB_ENABLE_BOTH;
                if (Bar != SB_CTL && (Show || (Action & W32K_SA_SSI_REFRESH)))
                    Action |= W32K_SA_SSI_SHOW;
            }

            if (Bar == SB_CTL && Redraw && W32kIsWindowShown(Window) &&
                (NewFlags == ESB_ENABLE_BOTH || NewFlags == ESB_DISABLE_BOTH))
            {
                NtUserEnableWindow(W32kWindowHandle(Window), NewFlags == ESB_ENABLE_BOTH);
                if (!W32kWindowAlive(Window))
                    return 0;
                Scroll = W32kScrollInfo(Window, Bar, FALSE);
                if (Scroll == NULL)
                    return 0;
            }

            if (Scroll->Flags != NewFlags)
            {
                Scroll->Flags = NewFlags;
                Action |= W32K_SA_SSI_REPAINT_ARROWS;
            }
        }
    }

    if (!(Info->fMask & SIF_RETURNPREV))
        Result = Scroll->Position;

    if (Action & W32K_SA_SSI_HIDE)
    {
        W32kShowScrollBarLocked(Window, Bar, FALSE, FALSE);
        return Result;
    }
    if (!(Action & W32K_SA_SSI_SHOW) || !W32kShowScrollBarLocked(Window, Bar, TRUE, TRUE))
    {
        if (Redraw && !Themed)
            W32kRefreshScrollBar(Window, Bar, TRUE, TRUE);
        else if ((Action & W32K_SA_SSI_REPAINT_ARROWS) && !Themed)
            W32kRefreshScrollBar(Window, Bar, TRUE, FALSE);
    }
    if (Redraw && W32kWindowAlive(Window))
    {
        if (Bar == SB_CTL)
            W32kNotifyWinEvent(EVENT_OBJECT_VALUECHANGE, Window, OBJID_CLIENT, 0);
        else if (Bar == SB_HORZ && (Window->Style & WS_HSCROLL))
            W32kNotifyWinEvent(EVENT_OBJECT_VALUECHANGE, Window, OBJID_HSCROLL, 0);
        else if (Bar == SB_VERT && (Window->Style & WS_VSCROLL))
            W32kNotifyWinEvent(EVENT_OBJECT_VALUECHANGE, Window, OBJID_VSCROLL, 0);
    }
    return Result;
}

static
BOOL
W32kGetScrollBarInfoLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ LONG Id,
    _Inout_ PSCROLLBARINFO Info)
{
    PW32K_SCROLL_TRACK Track;
    PW32K_SCROLL_INFO Scroll;
    PW32K_INPUT_QUEUE Input;
    BOOLEAN Pressed;
    LONG Left;
    LONG BarLength;
    LONG TrackEnd;
    INT ThumbSize;
    INT Bar;

    ASSERT(W32kIsUserLockedExclusive());

    switch (Id)
    {
        case OBJID_CLIENT:
            Bar = SB_CTL;
            break;
        case OBJID_HSCROLL:
            Bar = SB_HORZ;
            break;
        case OBJID_VSCROLL:
            Bar = SB_VERT;
            break;
        default:
            return FALSE;
    }
    if (Info->cbSize != sizeof(*Info))
        return FALSE;

    W32kGetScrollBarRect(Window, Bar, &Info->rcScrollBar, &Info->dxyLineButton, &ThumbSize, &Info->xyThumbTop);
    if (Bar != SB_CTL && (Window->ExStyle & WS_EX_LAYOUTRTL))
    {
        Left = Info->rcScrollBar.left;
        Info->rcScrollBar.left = Window->WindowRect.right - Window->WindowRect.left - Info->rcScrollBar.right;
        Info->rcScrollBar.right = Window->WindowRect.right - Window->WindowRect.left - Left;
    }
    W32kOffsetRect(&Info->rcScrollBar, Window->WindowRect.left, Window->WindowRect.top);
    Info->xyThumbBottom = Info->xyThumbTop + ThumbSize;

    Scroll = W32kScrollInfo(Window, Bar, TRUE);
    if (Scroll == NULL)
        return FALSE;

    Info->rgstate[0] = 0;
    if ((Bar == SB_HORZ && !(Window->Style & WS_HSCROLL)) || (Bar == SB_VERT && !(Window->Style & WS_VSCROLL)))
        Info->rgstate[0] |= STATE_SYSTEM_INVISIBLE;
    if (Scroll->Minimum >= W32kScrollMaxPosition(Scroll) && Bar != SB_CTL)
    {
        Info->rgstate[0] |= STATE_SYSTEM_INVISIBLE;
        RtlZeroMemory(&Info->rcScrollBar, sizeof(Info->rcScrollBar));
        Info->dxyLineButton = 0;
        Info->xyThumbTop = 0;
        Info->xyThumbBottom = 0;
    }
    if ((Bar == SB_CTL && (Window->Style & WS_DISABLED)) ||
        (Scroll->Flags == ESB_DISABLE_BOTH && !(Info->rgstate[0] & STATE_SYSTEM_INVISIBLE)))
    {
        Info->rgstate[0] |= STATE_SYSTEM_UNAVAILABLE;
    }

    Track = W32kScrollTrack();
    Input = W32kThreadInput(W32kGetCurrentThread());
    Pressed = Track != NULL && Input != NULL && (Bar == SB_VERT) == (Track->Info.Vertical != FALSE) &&
              (PW32K_WINDOW)Input->Capture == Window;

    Info->rgstate[1] = 0;
    if (Pressed && Track->Info.HitTest == W32K_SCROLL_TOP_ARROW)
        Info->rgstate[1] |= STATE_SYSTEM_PRESSED;
    if (Scroll->Flags & ESB_DISABLE_LTUP)
        Info->rgstate[1] |= STATE_SYSTEM_UNAVAILABLE;

    BarLength = (Bar == SB_VERT || (Bar == SB_CTL && (Window->Style & SBS_VERT))) ?
                Info->rcScrollBar.bottom - Info->rcScrollBar.top :
                Info->rcScrollBar.right - Info->rcScrollBar.left;
    TrackEnd = BarLength - Info->dxyLineButton;

    Info->rgstate[2] = 0;
    if (Info->xyThumbTop <= Info->dxyLineButton)
        Info->rgstate[2] |= STATE_SYSTEM_INVISIBLE;
    if (Pressed && Track->Info.HitTest == W32K_SCROLL_TOP_RECT)
        Info->rgstate[2] |= STATE_SYSTEM_PRESSED;

    Info->rgstate[3] = 0;
    if (Pressed && Track->Info.HitTest == W32K_SCROLL_THUMB)
        Info->rgstate[3] |= STATE_SYSTEM_PRESSED;

    Info->rgstate[4] = 0;
    if (Info->xyThumbBottom >= TrackEnd)
        Info->rgstate[4] |= STATE_SYSTEM_INVISIBLE;
    if (Pressed && Track->Info.HitTest == W32K_SCROLL_BOTTOM_RECT)
        Info->rgstate[4] |= STATE_SYSTEM_PRESSED;

    Info->rgstate[5] = 0;
    if (Pressed && Track->Info.HitTest == W32K_SCROLL_BOTTOM_ARROW)
        Info->rgstate[5] |= STATE_SYSTEM_PRESSED;
    if (Scroll->Flags & ESB_DISABLE_RTDN)
        Info->rgstate[5] |= STATE_SYSTEM_UNAVAILABLE;
    if (Bar == SB_CTL && (Window->Style & WS_DISABLED))
    {
        Info->rgstate[1] |= STATE_SYSTEM_UNAVAILABLE;
        Info->rgstate[2] |= STATE_SYSTEM_UNAVAILABLE;
        Info->rgstate[4] |= STATE_SYSTEM_UNAVAILABLE;
        Info->rgstate[5] |= STATE_SYSTEM_UNAVAILABLE;
    }
    return TRUE;
}

static
BOOL
W32kEnableScrollBarLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Bar,
    _In_ UINT Flags)
{
    PW32K_SCROLL_INFO Scroll;
    BOOLEAN Unchanged;

    ASSERT(W32kIsUserLockedExclusive());

    Flags &= ESB_DISABLE_BOTH;
    if (Bar == SB_BOTH)
    {
        Scroll = W32kScrollInfo(Window, SB_VERT, TRUE);
        if (Scroll == NULL)
            return FALSE;
        Unchanged = Scroll->Flags == Flags;
        Scroll->Flags = Flags;
        if (!Unchanged)
            W32kRefreshScrollBar(Window, SB_VERT, TRUE, TRUE);
        if (!W32kWindowAlive(Window))
            return FALSE;
        Bar = SB_HORZ;
    }
    else
    {
        Unchanged = Bar != SB_CTL;
    }

    Scroll = W32kScrollInfo(Window, (INT)Bar, TRUE);
    if (Scroll == NULL)
        return FALSE;
    if (Unchanged)
        Unchanged = Scroll->Flags == Flags;
    Scroll->Flags = Flags;
    if (Unchanged)
        return FALSE;

    if (Bar == SB_CTL && (Flags == ESB_DISABLE_BOTH || Flags == ESB_ENABLE_BOTH))
    {
        NtUserEnableWindow(W32kWindowHandle(Window), Flags == ESB_ENABLE_BOTH);
        if (!W32kWindowAlive(Window))
            return TRUE;
    }
    W32kRefreshScrollBar(Window, (INT)Bar, TRUE, TRUE);
    return TRUE;
}

static
INT
W32kSetScrollInfoService(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Bar,
    _In_ const SCROLLINFO *Info,
    _In_ BOOL Redraw)
{
    SCROLLINFO Copy;

    ASSERT(W32kIsUserLockedExclusive());

    /* A scroll bar control answers through its own window procedure, which the application may subclass */
    if (Bar == SB_CTL)
    {
        Copy = *Info;
        return (INT)W32kSendMessage(Window, SBM_SETSCROLLINFO, Redraw, (LPARAM)&Copy, TRUE);
    }
    return W32kSetScrollInfoLocked(Window, Bar, Info, Redraw);
}

VOID
W32kInitWindowScrollBars(
    _Inout_ PW32K_WINDOW Window)
{
    ASSERT(W32kIsUserLockedExclusive());

    (VOID)W32kWindowScrollView(Window, TRUE);
}

VOID
W32kScrollNcMouseMove(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM HitTest,
    _In_ LPARAM Position)
{
    POINT Point;

    ASSERT(W32kIsUserLockedExclusive());

    if (HitTest != HTHSCROLL && HitTest != HTVSCROLL)
        return;
    Point.x = (SHORT)LOWORD(Position) - Window->WindowRect.left;
    Point.y = (SHORT)HIWORD(Position) - Window->WindowRect.top;
    W32kHandleScrollEvent(Window, (HitTest == HTHSCROLL) ? SB_HORZ : SB_VERT, WM_NCMOUSEMOVE, Point);
}

VOID
W32kScrollNcMouseLeave(
    _Inout_ PW32K_WINDOW Window)
{
    W32K_THREAD_LOCK Lock;
    POINT Point = { 0, 0 };

    ASSERT(W32kIsUserLockedExclusive());

    W32kThreadLock(Window, &Lock);
    if (Window->Style & WS_HSCROLL)
        W32kHandleScrollEvent(Window, SB_HORZ, WM_NCMOUSELEAVE, Point);
    if (W32kWindowAlive(Window) && (Window->Style & WS_VSCROLL))
        W32kHandleScrollEvent(Window, SB_VERT, WM_NCMOUSELEAVE, Point);
    W32kThreadUnlock(&Lock);
}

static
VOID
W32kCreateScrollBar(
    _Inout_ PW32K_WINDOW Window,
    _In_ const CREATESTRUCTW *Create)
{
    PW32K_SCROLL_BAR_DATA Data;
    INT Width = W32kWindowMetric(Window, SM_CXVSCROLL) + W32kWindowMetric(Window, SM_CXBORDER);
    INT Height = W32kWindowMetric(Window, SM_CYHSCROLL) + W32kWindowMetric(Window, SM_CYBORDER);
    UINT Flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW;

    if (Window->View == NULL ||
        Window->WindowExtra < (LONG)sizeof(W32K_SCROLL_BAR_DATA))
        return;
    Data = (PW32K_SCROLL_BAR_DATA)(Window->View + 1);
    Data->Magic = W32K_SCROLL_BAR_MAGIC;
    if (Create->style & WS_DISABLED)
        Data->Info.Flags = ESB_DISABLE_BOTH;

    if (Create->style & (SBS_SIZEGRIP | SBS_SIZEBOX))
    {
        if (Create->style & SBS_SIZEBOXTOPLEFTALIGN)
            W32kSetWindowPos(Window, NULL, Create->x, Create->y, Width, Height, Flags);
        else if (Create->style & SBS_SIZEBOXBOTTOMRIGHTALIGN)
            W32kSetWindowPos(Window, NULL, Create->x + Create->cx - Width, Create->y + Create->cy - Height,
                             Width, Height, Flags);
    }
    else if (Create->style & SBS_VERT)
    {
        if (Create->style & SBS_LEFTALIGN)
            W32kSetWindowPos(Window, NULL, Create->x, Create->y, Width, Create->cy, Flags);
        else if (Create->style & SBS_RIGHTALIGN)
            W32kSetWindowPos(Window, NULL, Create->x + Create->cx - Width, Create->y, Width, Create->cy, Flags);
    }
    else
    {
        if (Create->style & SBS_TOPALIGN)
            W32kSetWindowPos(Window, NULL, Create->x, Create->y, Create->cx, Height, Flags);
        else if (Create->style & SBS_BOTTOMALIGN)
            W32kSetWindowPos(Window, NULL, Create->x, Create->y + Create->cy - Height, Create->cx, Height, Flags);
    }
}

static
VOID
W32kScrollBarKey(
    _Inout_ PW32K_WINDOW Window,
    _In_ WPARAM Key,
    _In_ LPARAM KeyData)
{
    PW32K_WINDOW Parent;
    WPARAM Code;

    if (!(HIWORD(KeyData) & KF_REPEAT))
        W32kShowCaretLocked(W32kWindowHandle(Window), FALSE);

    switch (Key)
    {
        case VK_PRIOR:
            Code = SB_PAGEUP;
            break;
        case VK_NEXT:
            Code = SB_PAGEDOWN;
            break;
        case VK_HOME:
            Code = SB_TOP;
            break;
        case VK_END:
            Code = SB_BOTTOM;
            break;
        case VK_UP:
        case VK_LEFT:
            Code = SB_LINEUP;
            break;
        case VK_DOWN:
        case VK_RIGHT:
            Code = SB_LINEDOWN;
            break;
        default:
            return;
    }

    Parent = W32kScrollParent(Window);
    W32kScrollNotify(Parent, (Window->Style & SBS_VERT) != 0, Code, W32kWindowHandle(Window));
}

static
VOID
W32kScrollBarFocus(
    _Inout_ PW32K_WINDOW Window,
    _In_ BOOLEAN Set)
{
    HWND Handle = W32kWindowHandle(Window);
    W32K_RGN Region;
    INT ArrowSize;
    INT ThumbSize;
    INT ThumbPosition;
    BOOLEAN Vertical;
    ULONG Dpi;
    RECT Rect;

    Vertical = W32kGetScrollBarRect(Window, SB_CTL, &Rect, &ArrowSize, &ThumbSize, &ThumbPosition);
    Dpi = W32kWindowVirtualDpi(Window);
    if (Set)
    {
        /* The caret is in the pixels of the window */
        if (Dpi != 0)
        {
            Rect.right = W32kDpiToLogical(Rect.right, Dpi);
            Rect.bottom = W32kDpiToLogical(Rect.bottom, Dpi);
            ThumbSize = W32kDpiToLogical(ThumbSize, Dpi);
            ThumbPosition = W32kDpiToLogical(ThumbPosition, Dpi);
        }
        if (!Vertical)
        {
            NtUserCreateCaret(Handle, W32K_SCROLL_GRAY_CARET, ThumbSize - 2, Rect.bottom - Rect.top - 2);
            NtUserSetCaretPos(ThumbPosition + 1, Rect.top + 1);
        }
        else
        {
            NtUserCreateCaret(Handle, W32K_SCROLL_GRAY_CARET, Rect.right - Rect.left - 2, ThumbSize - 2);
            NtUserSetCaretPos(Rect.top + 1, ThumbPosition + 1);
        }
        W32kShowCaretLocked(Handle, TRUE);
        return;
    }

    if (!Vertical)
    {
        Rect.left = ThumbPosition + 1;
        Rect.right = Rect.left + ThumbSize;
    }
    else
    {
        Rect.top = ThumbPosition + 1;
        Rect.bottom = Rect.top + ThumbSize;
    }
    W32kShowCaretLocked(Handle, FALSE);
    W32kRgnInitialize(&Region);
    W32kRgnSetRect(&Region, Rect.left, Rect.top, Rect.right, Rect.bottom);
    W32kRedrawWindow(Window, &Region, RDW_INVALIDATE);
    W32kRgnFree(&Region);
    NtUserDestroyCaret();
}

static
NTSTATUS
W32kScrollCopyIn(
    _Out_writes_bytes_(Size) PVOID Target,
    _In_ LPARAM Source,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForRead((PVOID)Source, Size, sizeof(ULONG));
        RtlCopyMemory(Target, (PVOID)Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
W32kScrollCopyOut(
    _In_ LPARAM Target,
    _In_reads_bytes_(Size) const VOID *Source,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        ProbeForWrite((PVOID)Target, Size, sizeof(ULONG));
        RtlCopyMemory((PVOID)Target, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* SCROLLINFO comes in the size the caller gives, with or without nTrackPos */
static
NTSTATUS
W32kCaptureScrollInfo(
    _Out_ LPSCROLLINFO Info,
    _In_ LPARAM Source)
{
    NTSTATUS Status;
    UINT Size;

    RtlZeroMemory(Info, sizeof(*Info));
    Status = W32kScrollCopyIn(&Size, Source, sizeof(Size));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Size != sizeof(*Info))
        Size = sizeof(*Info) - sizeof(Info->nTrackPos);
    return W32kScrollCopyIn(Info, Source, Size);
}

static
LRESULT
W32kScrollBarRange(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam)
{
    PW32K_SCROLL_INFO Scroll;
    INT Previous;
    INT Minimum;
    INT Maximum;

    switch (Message)
    {
        case SBM_SETRANGE:
        case SBM_SETRANGEREDRAW:
            Scroll = W32kScrollInfo(Window, SB_CTL, FALSE);
            if (Scroll == NULL)
                return 0;
            Previous = Scroll->Position;
            Scroll->Minimum = (INT)WParam;
            Scroll->Maximum = (INT)LParam;
            if (Message == SBM_SETRANGEREDRAW)
                W32kRefreshScrollBar(Window, SB_CTL, TRUE, TRUE);
            if (!W32kWindowAlive(Window))
                return 0;
            Scroll = W32kScrollInfo(Window, SB_CTL, FALSE);
            if (Scroll != NULL && Previous != Scroll->Position)
                return Previous;
            return 0;

        case SBM_GETRANGE:
            Scroll = W32kScrollInfo(Window, SB_CTL, FALSE);
            if (Scroll == NULL)
                return FALSE;
            Minimum = Scroll->Minimum;
            Maximum = Scroll->Maximum;
            if (WParam != 0 && !NT_SUCCESS(W32kScrollCopyOut((LPARAM)WParam, &Minimum, sizeof(Minimum))))
                return FALSE;
            if (LParam != 0 && !NT_SUCCESS(W32kScrollCopyOut(LParam, &Maximum, sizeof(Maximum))))
                return FALSE;
            return TRUE;

        default:
            return 0;
    }
}

/* The scroll bar control procedure user32 reaches through NtUserMessageCall; pointers are the caller's */
LRESULT
W32kScrollBarProc(
    _Inout_ PW32K_WINDOW Window,
    _In_ UINT Message,
    _In_ WPARAM WParam,
    _In_ LPARAM LParam,
    _In_ BOOLEAN Ansi)
{
    W32K_THREAD_LOCK ParentLock;
    PW32K_SCROLL_INFO Scroll;
    PW32K_INPUT_QUEUE Input;
    PW32K_WINDOW Parent;
    CREATESTRUCTW Create;
    SCROLLBARINFO BarInfo;
    SCROLLINFO Info;
    PAINTSTRUCT Paint;
    NTSTATUS Status;
    LRESULT Result;
    POINT Point;
    HDC Dc;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    if (!W32kWindowAlive(Window))
        return 0;

    switch (Message)
    {
        case WM_CREATE:
            if (LParam == 0 || !NT_SUCCESS(W32kScrollCopyIn(&Create, LParam, sizeof(Create))))
                return 0;
            /* The bar keeps its state in the extra bytes, which the class of a superclass may be short of */
            if (Window->WindowExtra < W32K_SCROLL_BAR_EXTRA)
                return -1;
            W32kSetWindowFnidLocked(Window, W32K_FNID_BUILTIN | W32kProcScrollBar);
            W32kCreateScrollBar(Window, &Create);
            return 0;

        case WM_KEYDOWN:
            W32kScrollBarKey(Window, WParam, LParam);
            return 0;

        case WM_KEYUP:
            W32kShowCaretLocked(W32kWindowHandle(Window), TRUE);
            return 0;

        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONDOWN:
            if (Window->Style & SBS_SIZEGRIP)
            {
                Parent = W32kScrollParent(Window);
                if (Parent != NULL)
                {
                    W32kThreadLock(Parent, &ParentLock);
                    W32kSendMessage(Parent, WM_SYSCOMMAND,
                                    SC_SIZE + ((Window->ExStyle & WS_EX_LAYOUTRTL) ? WMSZ_BOTTOMLEFT : WMSZ_BOTTOMRIGHT),
                                    LParam, FALSE);
                    W32kThreadUnlock(&ParentLock);
                }
                return 0;
            }
            Point.x = (SHORT)LOWORD(LParam);
            Point.y = (SHORT)HIWORD(LParam);
            W32kTrackScrollBar(Window, SB_CTL, Point);
            return 0;

        case WM_LBUTTONUP:
        case WM_NCMOUSEMOVE:
        case WM_NCMOUSELEAVE:
        case WM_MOUSEMOVE:
        case WM_MOUSELEAVE:
        case WM_SYSTIMER:
            Point.x = (SHORT)LOWORD(LParam);
            Point.y = (SHORT)HIWORD(LParam);
            W32kHandleScrollEvent(Window, SB_CTL, Message, Point);
            return 0;

        case WM_ENABLE:
            Scroll = W32kScrollInfo(Window, SB_CTL, FALSE);
            if (Scroll != NULL)
            {
                Scroll->Flags = WParam ? ESB_ENABLE_BOTH : ESB_DISABLE_BOTH;
                W32kRefreshScrollBar(Window, SB_CTL, TRUE, TRUE);
            }
            return 0;

        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            W32kScrollBarFocus(Window, Message == WM_SETFOCUS);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_GETDLGCODE:
            return DLGC_WANTARROWS;

        case WM_PAINT:
        {
            PW32K_SCROLL_TRACK Track = W32kScrollTrack();
            INT HitTest = (Track != NULL) ? Track->Info.HitTest : W32K_SCROLL_NOWHERE;

            if (WParam != 0)
            {
                W32kDrawScrollBar(Window, (HDC)WParam, SB_CTL, HitTest, TRUE, TRUE);
                return 0;
            }
            Dc = W32kBeginPaint(Window, &Paint);
            W32kDrawScrollBar(Window, Dc, SB_CTL, HitTest, TRUE, TRUE);
            W32kEndPaint(Window, Dc);
            return 0;
        }

        case SBM_SETRANGE:
        case SBM_SETRANGEREDRAW:
        case SBM_GETRANGE:
            return W32kScrollBarRange(Window, Message, WParam, LParam);

        case SBM_GETSCROLLINFO:
            if (LParam == 0 || !NT_SUCCESS(W32kCaptureScrollInfo(&Info, LParam)))
                return FALSE;
            Result = W32kGetScrollInfoLocked(Window, SB_CTL, &Info);
            Status = W32kScrollCopyOut(LParam, &Info, (Info.cbSize == sizeof(Info)) ? sizeof(Info) :
                                       sizeof(Info) - sizeof(Info.nTrackPos));
            return NT_SUCCESS(Status) ? Result : FALSE;

        case SBM_GETSCROLLBARINFO:
            if (LParam == 0 || !NT_SUCCESS(W32kScrollCopyIn(&BarInfo, LParam, sizeof(BarInfo.cbSize))))
                return FALSE;
            if (BarInfo.cbSize != sizeof(BarInfo))
                return FALSE;
            Result = W32kGetScrollBarInfoLocked(Window, OBJID_CLIENT, &BarInfo);
            if (!Result || !NT_SUCCESS(W32kScrollCopyOut(LParam, &BarInfo, sizeof(BarInfo))))
                return FALSE;
            return Result;

        case SBM_SETSCROLLINFO:
            if (LParam == 0 || !NT_SUCCESS(W32kCaptureScrollInfo(&Info, LParam)))
                return 0;
            return W32kSetScrollInfoLocked(Window, SB_CTL, &Info, (BOOL)WParam);

        case WM_SETCURSOR:
            if (Window->Style & SBS_SIZEGRIP)
            {
                Input = W32kThreadInput(W32kGetCurrentThread());
                if (Input != NULL)
                    W32kSetCursorObjectLocked(Input, W32kGetSystemCursor((Window->ExStyle & WS_EX_LAYOUTRTL) ?
                                                                             W32kSystemCursorSizeNesw :
                                                                             W32kSystemCursorSizeNwse));
                return TRUE;
            }
            return W32kDefWindowProc(Window, Message, WParam, LParam, Ansi, FALSE);

        case SBM_SETPOS:
            RtlZeroMemory(&Info, sizeof(Info));
            Info.cbSize = sizeof(Info);
            Info.nPos = (INT)WParam;
            Info.fMask = SIF_POS | SIF_RETURNPREV;
            return W32kSetScrollInfoService(Window, SB_CTL, &Info, (BOOL)LParam);

        case SBM_GETPOS:
            Scroll = W32kScrollInfo(Window, SB_CTL, FALSE);
            return (Scroll != NULL) ? Scroll->Position : 0;

        case SBM_ENABLE_ARROWS:
            return W32kEnableScrollBarLocked(Window, SB_CTL, (UINT)WParam);

        case 0x00E5:
        case 0x00E7:
        case 0x00E8:
        case 0x00EC:
        case 0x00ED:
        case 0x00EE:
        case 0x00EF:
            return 0;

        default:
            return W32kDefWindowProc(Window, Message, WParam, LParam, Ansi, FALSE);
    }
}

static
PW32K_WINDOW
W32kScrollServiceWindow(
    _In_ HWND Handle)
{
    PW32K_WINDOW Window = W32kValidateWindow(Handle);

    if (Window == NULL)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return Window;
}

INT
NTAPI
NtUserSetScrollInfo(
    _In_ HWND Handle,
    _In_ INT Bar,
    _In_ LPCSCROLLINFO UserInfo,
    _In_ BOOL Redraw)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    SCROLLINFO Info;
    NTSTATUS Status;
    INT Result;

    PAGED_CODE();

    Status = W32kCaptureScrollInfo(&Info, (LPARAM)UserInfo);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return 0;
    }

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return 0;
    }
    if (Bar == SB_CTL && Window->Fnid != (W32K_FNID_BUILTIN | W32kProcScrollBar))
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    W32kThreadLock(Window, &Lock);
    Result = W32kSetScrollInfoService(Window, Bar, &Info, Redraw);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Result;
}

BOOL
NTAPI
NtUserGetScrollBarInfo(
    _In_ HWND Handle,
    _In_ LONG Id,
    _Inout_ PSCROLLBARINFO UserInfo)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    SCROLLBARINFO Info;
    NTSTATUS Status;
    ULONG Dpi;
    BOOL Result;

    PAGED_CODE();

    RtlZeroMemory(&Info, sizeof(Info));
    Status = W32kScrollCopyIn(&Info.cbSize, (LPARAM)UserInfo, sizeof(Info.cbSize));
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    W32kEnterUserExclusive();
    Window = W32kScrollServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    /* OBJID_CLIENT asks the control through its own window procedure */
    if (Id == OBJID_CLIENT)
        Result = (BOOL)W32kSendMessage(Window, SBM_GETSCROLLBARINFO, 0, (LPARAM)&Info, TRUE);
    else
        Result = W32kGetScrollBarInfoLocked(Window, Id, &Info);
    W32kThreadUnlock(&Lock);
    Dpi = W32kCallerVirtualDpi();
    if (Result && Dpi != 0)
    {
        W32kDpiRectToLogical(&Info.rcScrollBar, Dpi);
        Info.dxyLineButton = W32kDpiToLogical(Info.dxyLineButton, Dpi);
        Info.xyThumbTop = W32kDpiToLogical(Info.xyThumbTop, Dpi);
        Info.xyThumbBottom = W32kDpiToLogical(Info.xyThumbBottom, Dpi);
    }
    W32kLeaveUser();

    if (!Result)
        return FALSE;
    Status = W32kScrollCopyOut((LPARAM)UserInfo, &Info, sizeof(Info));
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

typedef struct _W32K_SCROLL_DATA
{
    INT Minimum;
    INT Maximum;
    INT Page;
    INT Position;
} W32K_SCROLL_DATA;

/* FIXME: the scroll data the caller read from its mapped copy is not used; the window's own scroll info answers */
BOOL
NTAPI
NtUserSBGetParms(
    _In_ HWND Handle,
    _In_ INT Bar,
    _In_opt_ PVOID ScrollData,
    _Inout_ LPSCROLLINFO UserInfo)
{
    W32K_SCROLL_DATA Data;
    PW32K_SCROLL_TRACK Track;
    PW32K_WINDOW Window;
    SCROLLINFO Info;
    NTSTATUS Status;

    PAGED_CODE();

    if (Bar != SB_HORZ && Bar != SB_VERT && Bar != SB_CTL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = W32kCaptureScrollInfo(&Info, (LPARAM)UserInfo);
    if (NT_SUCCESS(Status))
    {
        _SEH2_TRY
        {
            ProbeForRead(ScrollData, sizeof(Data), sizeof(ULONG));
            Data = *(volatile W32K_SCROLL_DATA *)ScrollData;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    if (!W32kValidScrollInfo(&Info) || !(Info.fMask & SIF_ALL))
        return FALSE;

    W32kEnterUserShared();
    Window = W32kScrollServiceWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    if (Info.fMask & SIF_PAGE)
        Info.nPage = (UINT)Data.Page;
    if (Info.fMask & SIF_POS)
        Info.nPos = Data.Position;
    if ((Info.fMask & SIF_TRACKPOS) && Info.cbSize == sizeof(Info))
    {
        Track = W32kScrollTrack();
        Info.nTrackPos = (Track != NULL && Track->Info.Window == W32kWindowHandle(Window)) ?
                         Track->Info.ThumbValue : Data.Position;
    }
    if (Info.fMask & SIF_RANGE)
    {
        Info.nMin = Data.Minimum;
        Info.nMax = Data.Maximum;
    }
    W32kLeaveUser();

    Status = W32kScrollCopyOut((LPARAM)UserInfo, &Info, (Info.cbSize == sizeof(Info)) ? sizeof(Info) :
                               sizeof(Info) - sizeof(Info.nTrackPos));
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
NTAPI
NtUserShowScrollBar(
    _In_ HWND Handle,
    _In_ INT Bar,
    _In_ BOOL Show)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;

    PAGED_CODE();

    if (Handle == NULL)
        return FALSE;

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    W32kShowScrollBarLocked(Window, Bar, (Bar == SB_VERT) ? FALSE : (Show != FALSE),
                            (Bar == SB_HORZ) ? FALSE : (Show != FALSE));
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return TRUE;
}

BOOL
NTAPI
NtUserEnableScrollBar(
    _In_ HWND Handle,
    _In_ UINT Bar,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    BOOL Result;

    PAGED_CODE();

    W32kEnterUserExclusive();
    Window = W32kValidateWindowToChange(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        return FALSE;
    }
    W32kThreadLock(Window, &Lock);
    Result = W32kEnableScrollBarLocked(Window, Bar, Flags);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();
    return Result;
}
