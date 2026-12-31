/*
 * Window scrolling
 *
 * Copyright 1993, 1994, 1995, 2001, 2004, 2005, 2008 Alexandre Julliard
 * Copyright 1996, 1997 Alex Korobka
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
#include <stdlib.h>

static
BOOLEAN
W32kScrollIntersectRect(
    _Out_ PRECT Result,
    _In_ const RECT *A,
    _In_ const RECT *B)
{
    RECT Rect;

    Rect.left = max(A->left, B->left);
    Rect.top = max(A->top, B->top);
    Rect.right = min(A->right, B->right);
    Rect.bottom = min(A->bottom, B->bottom);
    if (Rect.left >= Rect.right || Rect.top >= Rect.bottom)
    {
        RtlZeroMemory(Result, sizeof(*Result));
        return FALSE;
    }
    *Result = Rect;
    return TRUE;
}

static
BOOLEAN
W32kScrollRectEmpty(
    _In_ const RECT *Rect)
{
    return Rect->left >= Rect->right || Rect->top >= Rect->bottom;
}

static
VOID
W32kScrollSetNormalRect(
    _Inout_ PW32K_RGN Region,
    _In_ const POINT *Points)
{
    W32kRgnSetRect(Region, min(Points[0].x, Points[1].x), min(Points[0].y, Points[1].y),
                   max(Points[0].x, Points[1].x), max(Points[0].y, Points[1].y));
}

BOOLEAN
W32kIsWindowDrawable(
    _In_ PW32K_WINDOW Window,
    _In_ BOOLEAN Icon)
{
    PW32K_WINDOW Parent;

    if (!(Window->Style & WS_VISIBLE))
        return FALSE;
    if ((Window->Style & WS_MINIMIZE) && Icon && Window->Class != NULL && Window->Class->Icon != 0)
        return FALSE;
    if (Window->Flags & W32K_WINDOW_DESKTOP)
        return TRUE;
    for (Parent = Window->Parent; Parent != NULL; Parent = Parent->Parent)
    {
        if (Parent->Flags & W32K_WINDOW_DESKTOP)
            return TRUE;
        if ((Parent->Style & (WS_VISIBLE | WS_MINIMIZE)) != WS_VISIBLE)
            return FALSE;
    }
    return FALSE;
}

BOOL
W32kScrollDc(
    _In_ HDC Handle,
    _In_ INT Dx,
    _In_ INT Dy,
    _In_opt_ const RECT *Scroll,
    _In_opt_ const RECT *Clip,
    _Inout_opt_ PW32K_RGN Update,
    _Out_opt_ PRECT UpdateRect)
{
    W32K_DC_ATTR Attr;
    W32K_RGN Visible;
    W32K_RGN Saved;
    W32K_RGN Target;
    W32K_RGN Local;
    W32K_RGN Entering;
    PW32K_RGN Result = NULL;
    BOOLEAN HadClip;
    BOOLEAN Valid;
    POINT Points[2];
    RECT ClipRect;
    RECT Moved;
    RECT Source;
    RECT Box;
    XFORM World;
    PW32K_DC Dc;
    INT DxDevice;
    INT DyDevice;
    BOOL Done;

    PAGED_CODE();

    Dc = W32kLockDcQuiet(Handle);
    if (Dc == NULL)
        return FALSE;
    W32kRgnInitialize(&Visible);
    W32kRgnInitialize(&Saved);
    W32kRgnInitialize(&Target);
    W32kRgnInitialize(&Local);
    Valid = W32kRgnCopy(&Visible, &Dc->Vis);
    W32kRgnOffset(&Visible, -Dc->Origin.x, -Dc->Origin.y);
    HadClip = Dc->HasClip;
    if (Valid && HadClip)
        Valid = W32kRgnCopy(&Saved, &Dc->Clip) && W32kRgnCombine(&Visible, &Visible, &Saved, RGN_AND);
    W32kDcReadAttr(Dc, &Attr);
    World = Dc->World;
    W32kUnlockDc(Dc);
    if (!Valid)
    {
        W32kRgnFree(&Visible);
        W32kRgnFree(&Saved);
        W32kSetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }

    if (Clip != NULL)
        ClipRect = *Clip;
    else
        W32kGetAppClipBox(Handle, &ClipRect, NULL);
    Source = ClipRect;
    Moved = ClipRect;
    W32kOffsetRect(&Moved, -Dx, -Dy);
    W32kScrollIntersectRect(&Source, &Source, &Moved);
    if (Scroll != NULL)
        W32kScrollIntersectRect(&Source, &Source, Scroll);

    Points[0].x = Source.left;
    Points[0].y = Source.top;
    Points[1].x = Source.right;
    Points[1].y = Source.bottom;
    W32kDcLogicalToDevice(&Attr, &World, Points, 2);
    W32kScrollSetNormalRect(&Target, Points);

    Points[0].x = 0;
    Points[0].y = 0;
    Points[1].x = Dx;
    Points[1].y = Dy;
    W32kDcLogicalToDevice(&Attr, &World, Points, 2);
    DxDevice = Points[1].x - Points[0].x;
    DyDevice = Points[1].y - Points[0].y;

    W32kRgnCombine(&Target, &Target, &Visible, RGN_AND);
    W32kRgnOffset(&Target, DxDevice, DyDevice);
    W32kSelectDcClipRegion(Handle, &Target, RGN_AND);

    if (Update != NULL || UpdateRect != NULL)
    {
        if (Scroll != NULL)
        {
            if (Clip != NULL)
                W32kScrollIntersectRect(&ClipRect, Clip, Scroll);
            else
                ClipRect = *Scroll;
        }
        else if (Clip != NULL)
        {
            ClipRect = *Clip;
        }
        else
        {
            W32kGetAppClipBox(Handle, &ClipRect, NULL);
        }
        Points[0].x = ClipRect.left;
        Points[0].y = ClipRect.top;
        Points[1].x = ClipRect.right;
        Points[1].y = ClipRect.bottom;
        W32kDcLogicalToDevice(&Attr, &World, Points, 2);
        Result = (Update != NULL) ? Update : &Local;
        W32kScrollSetNormalRect(Result, Points);
        if (Scroll != NULL && Clip != NULL)
        {
            /* The pixels that would come from outside the clip rectangle are not copied but reported */
            ClipRect = *Scroll;
            W32kOffsetRect(&ClipRect, Dx, Dy);
            W32kScrollIntersectRect(&ClipRect, &ClipRect, Clip);
            Points[0].x = ClipRect.left;
            Points[0].y = ClipRect.top;
            Points[1].x = ClipRect.right;
            Points[1].y = ClipRect.bottom;
            W32kDcLogicalToDevice(&Attr, &World, Points, 2);
            W32kRgnInitialize(&Entering);
            W32kScrollSetNormalRect(&Entering, Points);
            W32kRgnCombine(Result, Result, &Entering, RGN_OR);
            W32kRgnFree(&Entering);
        }
        W32kRgnCombine(Result, Result, &Visible, RGN_AND);
        W32kRgnCombine(Result, Result, &Target, RGN_DIFF);
    }

    W32kGetAppClipBox(Handle, &Box, NULL);
    Done = NtGdiBitBlt(Handle, Box.left, Box.top, Box.right - Box.left, Box.bottom - Box.top, Handle, Box.left - Dx,
                       Box.top - Dy, SRCCOPY, CLR_INVALID, 0);

    if (Done && UpdateRect != NULL)
    {
        ASSERT(Result != NULL);
        RtlZeroMemory(Points, sizeof(Points));
        if (W32kRgnComplexity(Result) != NULLREGION)
        {
            Points[0].x = Result->Extents.left;
            Points[0].y = Result->Extents.top;
            Points[1].x = Result->Extents.right;
            Points[1].y = Result->Extents.bottom;
        }
        W32kDcDeviceToLogical(&Attr, &World, Points, 2);
        UpdateRect->left = Points[0].x;
        UpdateRect->top = Points[0].y;
        UpdateRect->right = Points[1].x;
        UpdateRect->bottom = Points[1].y;
    }

    W32kSelectDcClipRegion(Handle, HadClip ? &Saved : NULL, RGN_COPY);
    W32kRgnFree(&Local);
    W32kRgnFree(&Target);
    W32kRgnFree(&Saved);
    W32kRgnFree(&Visible);
    return Done;
}

static
NTSTATUS
W32kScrollCaptureRect(
    _In_opt_ const RECT *UserRect,
    _Out_ PRECT Rect,
    _Out_ const RECT **Pointer)
{
    NTSTATUS Status = STATUS_SUCCESS;

    *Pointer = NULL;
    RtlZeroMemory(Rect, sizeof(*Rect));
    if (UserRect == NULL)
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        ProbeForRead((PVOID)UserRect, sizeof(*UserRect), sizeof(ULONG));
        *Rect = *UserRect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status))
        *Pointer = Rect;
    return Status;
}

static
NTSTATUS
W32kScrollReturnRect(
    _Out_opt_ LPRECT UserRect,
    _In_ const RECT *Rect)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (UserRect == NULL)
        return STATUS_SUCCESS;
    _SEH2_TRY
    {
        ProbeForWrite(UserRect, sizeof(*UserRect), sizeof(ULONG));
        *UserRect = *Rect;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

BOOL
NTAPI
NtUserScrollDC(
    _In_ HDC Dc,
    _In_ INT Dx,
    _In_ INT Dy,
    _In_opt_ const RECT *UserScroll,
    _In_opt_ const RECT *UserClip,
    _In_opt_ HRGN UpdateRegion,
    _Out_opt_ LPRECT UserUpdate)
{
    const RECT *Scroll;
    const RECT *Clip;
    W32K_RGN Update;
    RECT ScrollRect;
    RECT ClipRect;
    RECT UpdateRect;
    PVOID Region;
    NTSTATUS Status;
    BOOL Done;

    PAGED_CODE();

    Status = W32kScrollCaptureRect(UserScroll, &ScrollRect, &Scroll);
    if (NT_SUCCESS(Status))
        Status = W32kScrollCaptureRect(UserClip, &ClipRect, &Clip);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return FALSE;
    }

    if (UpdateRegion != NULL)
    {
        Region = W32kReferenceGdiHandle(UpdateRegion, W32kGdiTypeRegion);
        if (Region == NULL)
        {
            W32kSetLastError(ERROR_INVALID_HANDLE);
            return FALSE;
        }
        W32kDereferenceGdiObject(Region);
    }

    W32kMergeFramesUnder(Dc, NULL);
    RtlZeroMemory(&UpdateRect, sizeof(UpdateRect));
    W32kRgnInitialize(&Update);
    W32kEnterUserExclusive();
    Done = W32kScrollDc(Dc, Dx, Dy, Scroll, Clip, (UpdateRegion != NULL) ? &Update : NULL,
                        (UserUpdate != NULL) ? &UpdateRect : NULL);
    W32kLeaveUser();

    if (Done && UpdateRegion != NULL)
        W32kStoreRegion(UpdateRegion, &Update);
    W32kRgnFree(&Update);
    if (Done && UserUpdate != NULL)
    {
        Status = W32kScrollReturnRect(UserUpdate, &UpdateRect);
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }
    return Done;
}

static
PW32K_WINDOW
W32kScrollFixCaret(
    _In_ PW32K_WINDOW Window,
    _In_ const RECT *Scroll,
    _In_ INT Dx,
    _In_ INT Dy,
    _In_ UINT Flags,
    _Out_ PBOOLEAN MoveCaret,
    _Out_ PPOINT NewPosition)
{
    PW32K_INPUT_QUEUE Input = W32kThreadInput(W32kGetCurrentThread());
    PW32K_WINDOW Caret;
    RECT Mapped;
    RECT Moved;
    RECT Rect;
    ULONG Dpi;

    *MoveCaret = FALSE;
    NewPosition->x = 0;
    NewPosition->y = 0;
    if (Input == NULL || Input->Caret.Window == NULL)
        return NULL;
    Caret = (PW32K_WINDOW)Input->Caret.Window;
    Mapped = Input->Caret.Rect;
    if (Caret == Window)
    {
        /* The caret moves even outside the visible area, or it would never scroll back into view */
        *MoveCaret = TRUE;
        NewPosition->x = Input->Caret.Rect.left + Dx;
        NewPosition->y = Input->Caret.Rect.top + Dy;
    }
    else
    {
        if (!(Flags & SW_SCROLLCHILDREN) || !W32kIsChildOf(Caret, Window))
            return NULL;
        Dpi = W32kWindowVirtualDpi(Caret);
        if (Dpi != 0)
            W32kDpiConvertClientRect(Caret, &Mapped, Dpi, FALSE);
        W32kClientToScreenRect(Caret, &Mapped);
        W32kScreenToClientRect(Window, &Mapped);
        Dpi = W32kWindowVirtualDpi(Window);
        if (Dpi != 0)
            W32kDpiConvertClientRect(Window, &Mapped, Dpi, TRUE);
    }

    if (!W32kScrollIntersectRect(&Rect, Scroll, &Mapped))
    {
        Moved = *Scroll;
        W32kOffsetRect(&Moved, Dx, Dy);
        if (!W32kScrollIntersectRect(&Rect, &Moved, &Mapped))
            return NULL;
    }
    return Caret;
}

static
VOID
W32kScrollChildren(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Dx,
    _In_ INT Dy,
    _In_opt_ const RECT *Scroll)
{
    ULONG Dpi = W32kWindowVirtualDpi(Window);
    PW32K_WINDOW Child;
    W32K_POOL_LOCK ChildrenLock;
    HWND *Children;
    ULONG Count;
    ULONG Index;
    RECT Rect;
    RECT Dummy;

    Count = W32kSnapshotChildren(Window, &Children, &ChildrenLock);
    for (Index = 0; Index < Count; Index++)
    {
        Child = W32kValidateWindow(Children[Index]);
        if (!W32kWindowAlive(Child) || Child->Parent != Window)
            continue;
        Rect = Child->WindowRect;
        W32kScreenToParentRect(Child, &Rect);
        if (Dpi != 0)
            W32kDpiConvertClientRect(Window, &Rect, Dpi, TRUE);
        if (Scroll != NULL && !W32kScrollIntersectRect(&Dummy, &Rect, Scroll))
        {
            Children[Index] = NULL;
            continue;
        }
        W32kOffsetRect(&Rect, Dx, Dy);
        if (Dpi != 0)
            W32kDpiConvertClientRect(Window, &Rect, Dpi, FALSE);
        W32kMoveChildSilently(Child, Rect.left, Rect.top);
    }
    /* All of them are in place before the first one learns of it */
    for (Index = 0; Index < Count && W32kWindowAlive(Window); Index++)
    {
        Child = W32kValidateWindow(Children[Index]);
        if (!W32kWindowAlive(Child) || Child->Parent != Window)
            continue;
        Rect = Child->ClientRect;
        W32kScreenToParentRect(Child, &Rect);
        W32kSendMessage(Child, WM_MOVE, 0, MAKELONG(Rect.left, Rect.top), FALSE);
    }
    if (Children != NULL)
        W32kFreeSnapshot(Children, &ChildrenLock);
}

/* The scrolled region is in the pixels of the window, what is redrawn in those of the display */
static
VOID
W32kScrollRedraw(
    _Inout_ PW32K_WINDOW Window,
    _In_ PW32K_RGN Region,
    _In_ ULONG Flags,
    _In_ ULONG Dpi)
{
    W32K_RGN Physical;

    if (Dpi == 0)
    {
        W32kRedrawWindow(Window, Region, Flags);
        return;
    }
    W32kRgnInitialize(&Physical);
    if (W32kRgnCopy(&Physical, Region) && W32kDpiConvertClientRegion(Window, &Physical, Dpi, FALSE))
        W32kRedrawWindow(Window, &Physical, Flags);
    else
        W32kRedrawWindow(Window, NULL, Flags);
    W32kRgnFree(&Physical);
}

static
INT
W32kScrollWindowLocked(
    _Inout_ PW32K_WINDOW Window,
    _In_ INT Dx,
    _In_ INT Dy,
    _In_opt_ const RECT *Scroll,
    _In_opt_ const RECT *ClipRect,
    _Inout_opt_ PW32K_RGN Update,
    _Inout_opt_ PRECT UpdateRect,
    _In_ UINT Flags)
{
    ULONG Dpi = W32kWindowVirtualDpi(Window);
    BOOLEAN OwnRegion = (Update == NULL);
    W32K_THREAD_LOCK CaretLock;
    PW32K_WINDOW CaretWindow = NULL;
    PW32K_RGN Region = Update;
    BOOLEAN MoveCaret = FALSE;
    BOOLEAN HasSaved = FALSE;
    W32K_RGN Local;
    W32K_RGN Saved;
    W32K_RGN Temp;
    POINT CaretPosition = { 0, 0 };
    RECT Client;
    RECT Clip;
    RECT InternalClip;
    RECT Box;
    INT InternalDx;
    ULONG RedrawFlags;
    ULONG DcFlags = 0;
    INT Result = NULLREGION;
    INT Pending;
    HDC Dc;

    ASSERT(W32kIsUserLockedExclusive());

    /* TODO: SW_SMOOTHSCROLL and the other flags beyond SW_SCROLLCHILDREN, SW_INVALIDATE, SW_ERASE and SW_NODCCACHE */
    RedrawFlags = ((Flags & SW_ERASE) && (Flags & SW_INVALIDATE)) ? (RDW_INVALIDATE | RDW_ERASE) : RDW_INVALIDATE;

    RtlZeroMemory(&Client, sizeof(Client));
    if (W32kIsWindowDrawable(Window, TRUE))
    {
        Client.right = Window->ClientRect.right - Window->ClientRect.left;
        Client.bottom = Window->ClientRect.bottom - Window->ClientRect.top;
        if (Dpi != 0)
            W32kDpiConvertClientRect(Window, &Client, Dpi, TRUE);
    }
    if (ClipRect != NULL)
        W32kScrollIntersectRect(&Clip, &Client, ClipRect);
    else
        Clip = Client;
    if (Scroll != NULL)
        W32kScrollIntersectRect(&Client, &Client, Scroll);
    /* The update regions keep unmirrored client offsets; the rectangles and the DC are in the caller's coordinates */
    InternalClip = Clip;
    W32kMirrorClientRect(Window, &InternalClip);
    InternalDx = (Window->ExStyle & WS_EX_LAYOUTRTL) ? -Dx : Dx;

    W32kRgnInitialize(&Local);
    W32kRgnInitialize(&Saved);
    if (OwnRegion)
        Region = &Local;

    if (!W32kScrollRectEmpty(&Clip) && (Dx != 0 || Dy != 0))
    {
        CaretWindow = W32kScrollFixCaret(Window, &Client, Dx, Dy, Flags, &MoveCaret, &CaretPosition);
        if (CaretWindow != NULL)
        {
            W32kThreadLock(CaretWindow, &CaretLock);
            W32kShowCaretLocked(W32kWindowHandle(CaretWindow), FALSE);
        }

        if (!(Flags & SW_NODCCACHE) || W32kGetWindowDce(Window, FALSE) == NULL)
            DcFlags |= DCX_CACHE;
        if (Window->Style & WS_CLIPSIBLINGS)
            DcFlags |= DCX_CLIPSIBLINGS;
        if (Window->Class != NULL && (Window->Class->Style & CS_PARENTDC))
            DcFlags |= DCX_PARENTCLIP;
        if (!(Flags & SW_SCROLLCHILDREN) && (Window->Style & WS_CLIPCHILDREN))
            DcFlags |= DCX_CLIPCHILDREN;
        Dc = W32kGetDcEx(Window, NULL, DcFlags);
        if (Dc != NULL)
        {
            W32kScrollDc(Dc, Dx, Dy, &Client, &Clip, Region, UpdateRect);
            W32kReleaseDc(Dc, FALSE);
        }

        Pending = W32kGetUpdateRgnLocked(Window, &Temp, FALSE);
        if (Pending != NULLREGION && Pending != ERROR && Dpi != 0 &&
            !W32kDpiConvertClientRegion(Window, &Temp, Dpi, TRUE))
        {
            Pending = ERROR;
        }
        if (Pending != NULLREGION && Pending != ERROR)
        {
            if (!OwnRegion)
                HasSaved = W32kRgnCopy(&Saved, &Temp);
            W32kRgnOffset(&Temp, InternalDx, Dy);
            W32kRgnCombineRect(&Temp, &Temp, &InternalClip, RGN_AND);
            if (HasSaved)
                W32kRgnCombine(&Saved, &Saved, &Temp, RGN_OR);
            W32kScrollRedraw(Window, &Temp, RedrawFlags, Dpi);

            /* A scroll larger than the window leaves a second update area where the old content would land */
            if (abs(Dx) > abs(Client.right - Client.left) || abs(Dy) > abs(Client.bottom - Client.top))
            {
                W32kRgnSetRect(&Temp, Client.left + Dx, Client.top + Dy, Client.right + Dx, Client.bottom + Dy);
                W32kRgnCombineRect(&Temp, &Temp, &Clip, RGN_AND);
                if (UpdateRect != NULL && W32kRgnComplexity(&Temp) != NULLREGION)
                {
                    Box = Temp.Extents;
                    if (W32kScrollRectEmpty(UpdateRect))
                    {
                        *UpdateRect = Box;
                    }
                    else
                    {
                        UpdateRect->left = min(UpdateRect->left, Box.left);
                        UpdateRect->top = min(UpdateRect->top, Box.top);
                        UpdateRect->right = max(UpdateRect->right, Box.right);
                        UpdateRect->bottom = max(UpdateRect->bottom, Box.bottom);
                    }
                }
                W32kMirrorClientRgn(Window, &Temp);
                W32kRgnCombine(Region, Region, &Temp, RGN_OR);
                if (HasSaved)
                    W32kRgnCombine(&Saved, &Saved, &Temp, RGN_OR);
            }
        }
        W32kRgnFree(&Temp);
    }
    else
    {
        if (!OwnRegion)
            W32kRgnSetRect(Update, 0, 0, 0, 0);
        if (UpdateRect != NULL)
            RtlZeroMemory(UpdateRect, sizeof(*UpdateRect));
    }

    if ((Flags & SW_SCROLLCHILDREN) && W32kWindowAlive(Window))
        W32kScrollChildren(Window, Dx, Dy, Scroll);

    if ((Flags & (SW_INVALIDATE | SW_ERASE)) && W32kWindowAlive(Window))
        W32kScrollRedraw(Window, Region, RedrawFlags | ((Flags & SW_SCROLLCHILDREN) ? RDW_ALLCHILDREN : 0), Dpi);

    if (HasSaved)
        W32kRgnCombine(Update, Update, &Saved, RGN_OR);
    Result = W32kRgnComplexity(Region);

    if (MoveCaret)
        NtUserSetCaretPos(CaretPosition.x, CaretPosition.y);
    if (CaretWindow != NULL)
    {
        W32kShowCaretLocked(W32kWindowHandle(CaretWindow), TRUE);
        W32kThreadUnlock(&CaretLock);
    }
    W32kRgnFree(&Saved);
    W32kRgnFree(&Local);
    return Result;
}

INT
NTAPI
NtUserScrollWindowEx(
    _In_ HWND Handle,
    _In_ INT Dx,
    _In_ INT Dy,
    _In_opt_ const RECT *UserScroll,
    _In_opt_ const RECT *UserClip,
    _In_opt_ HRGN UpdateRegion,
    _Out_opt_ LPRECT UserUpdate,
    _In_ UINT Flags)
{
    W32K_THREAD_LOCK Lock;
    PW32K_WINDOW Window;
    const RECT *Scroll;
    const RECT *Clip;
    W32K_RGN Update;
    RECT ScrollRect;
    RECT ClipRect;
    RECT UpdateRect;
    NTSTATUS Status;
    INT Result;

    PAGED_CODE();

    Status = W32kScrollCaptureRect(UserScroll, &ScrollRect, &Scroll);
    if (NT_SUCCESS(Status))
        Status = W32kScrollCaptureRect(UserClip, &ClipRect, &Clip);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return ERROR;
    }

    W32kMergeFramesInWindow(Handle);
    W32kEnterUserExclusive();
    Window = W32kValidateWindow(Handle);
    if (Window == NULL)
    {
        W32kLeaveUser();
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
        return ERROR;
    }
    RtlZeroMemory(&UpdateRect, sizeof(UpdateRect));
    W32kRgnInitialize(&Update);
    W32kThreadLock(Window, &Lock);
    Result = W32kScrollWindowLocked(Window, Dx, Dy, Scroll, Clip, (UpdateRegion != NULL) ? &Update : NULL,
                                    (UserUpdate != NULL) ? &UpdateRect : NULL, Flags);
    if (UpdateRegion != NULL)
        W32kMirrorClientRgn(Window, &Update);
    W32kThreadUnlock(&Lock);
    W32kLeaveUser();

    if (UpdateRegion != NULL && !W32kStoreRegion(UpdateRegion, &Update))
        Result = ERROR;
    W32kRgnFree(&Update);
    Status = W32kScrollReturnRect(UserUpdate, &UpdateRect);
    if (!NT_SUCCESS(Status))
    {
        W32kSetLastNtError(Status);
        return ERROR;
    }
    return Result;
}
