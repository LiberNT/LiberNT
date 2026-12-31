/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The placement of a pop-up window next to an anchor point and outside an excluded rectangle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "dpivirt.h"

#define W32K_POPUP_VALID_FLAGS 0x0001FDFF

typedef struct _W32K_POPUP_AXIS
{
    LONG Anchor;
    LONG Length;
    LONG Min;
    LONG Max;
    LONG ExcludeStart;
    LONG ExcludeEnd;
    BOOLEAN EndAligned;
    BOOLEAN Centered;
} W32K_POPUP_AXIS, *PW32K_POPUP_AXIS;

/* Window coordinates wrap around */
FORCEINLINE
LONG
W32kMovePopup(
    _In_ LONG Start,
    _In_ LONG Distance)
{
    return (LONG)((ULONG)Start + (ULONG)Distance);
}

static
LONG
W32kPopupAxisStart(
    _In_ const W32K_POPUP_AXIS *Axis)
{
    if (Axis->EndAligned)
        return Axis->Anchor - Axis->Length;
    if (Axis->Centered)
        return Axis->Anchor - Axis->Length / 2;
    return Axis->Anchor;
}

static
BOOLEAN
W32kPopupAxisFits(
    _In_ const W32K_POPUP_AXIS *Axis,
    _In_ LONG Start)
{
    return Start >= Axis->Min && W32kMovePopup(Start, Axis->Length) <= Axis->Max;
}

static
LONG
W32kFitPopupAxis(
    _In_ const W32K_POPUP_AXIS *Axis)
{
    LONG Start = W32kPopupAxisStart(Axis);

    if (!Axis->Centered && !W32kPopupAxisFits(Axis, Start))
    {
        if (!Axis->EndAligned && W32kMovePopup(Start, Axis->Length) > Axis->Max && Axis->Anchor - Axis->Length >= Axis->Min)
            Start = Axis->Anchor - Axis->Length;
        else if (Axis->EndAligned && Start < Axis->Min && W32kMovePopup(Axis->Anchor, Axis->Length) <= Axis->Max)
            Start = Axis->Anchor;
    }
    if (W32kMovePopup(Start, Axis->Length) > Axis->Max)
        Start = Axis->Max - Axis->Length;
    if (Start < Axis->Min)
        Start = Axis->Min;
    return Start;
}

static
BOOLEAN
W32kAvoidOnAxis(
    _In_ const W32K_POPUP_AXIS *Axis,
    _Inout_ PLONG Start)
{
    LONG After = Axis->ExcludeEnd;
    LONG Before = Axis->ExcludeStart - Axis->Length;

    if (!Axis->EndAligned && W32kPopupAxisFits(Axis, After))
    {
        *Start = After;
        return TRUE;
    }
    if (W32kPopupAxisFits(Axis, Before))
    {
        *Start = Before;
        return TRUE;
    }
    if (Axis->EndAligned && W32kPopupAxisFits(Axis, After))
    {
        *Start = After;
        return TRUE;
    }
    return FALSE;
}

static
BOOLEAN
W32kPopupOverlaps(
    _In_ LONG X,
    _In_ LONG Y,
    _In_ const W32K_POPUP_AXIS *Horizontal,
    _In_ const W32K_POPUP_AXIS *Vertical)
{
    return X < Horizontal->ExcludeEnd && W32kMovePopup(X, Horizontal->Length) > Horizontal->ExcludeStart &&
           Y < Vertical->ExcludeEnd && W32kMovePopup(Y, Vertical->Length) > Vertical->ExcludeStart;
}

VOID
W32kCalculatePopupPosition(
    _In_ const POINT *Anchor,
    _In_ const SIZE *Size,
    _In_ UINT Flags,
    _In_opt_ const RECT *Exclude,
    _Out_ PRECT Position)
{
    W32K_POPUP_AXIS Horizontal, Vertical;
    RECT Point, Monitor, Work;
    const RECT *Bounds;
    LONG X, Y;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    Point.left = Point.right = Anchor->x;
    Point.top = Point.bottom = Anchor->y;
    if (!W32kGetMonitorRectsLocked(&Point, MONITOR_DEFAULTTONEAREST, &Monitor, &Work))
    {
        W32kGetScreenRect(&Monitor);
        Work = Monitor;
    }
    if ((Flags & TPM_WORKAREA) ||
        (Anchor->x >= Work.left && Anchor->x < Work.right && Anchor->y >= Work.top && Anchor->y < Work.bottom))
        Bounds = &Work;
    else
        Bounds = &Monitor;

    RtlZeroMemory(&Horizontal, sizeof(Horizontal));
    Horizontal.Anchor = Anchor->x;
    Horizontal.Length = Size->cx;
    Horizontal.Min = Bounds->left;
    Horizontal.Max = Bounds->right;
    Horizontal.Centered = (Flags & TPM_CENTERALIGN) != 0;
    Horizontal.EndAligned = !Horizontal.Centered && (Flags & TPM_RIGHTALIGN) != 0;
    RtlZeroMemory(&Vertical, sizeof(Vertical));
    Vertical.Anchor = Anchor->y;
    Vertical.Length = Size->cy;
    Vertical.Min = Bounds->top;
    Vertical.Max = Bounds->bottom;
    Vertical.Centered = (Flags & TPM_VCENTERALIGN) != 0;
    Vertical.EndAligned = !Vertical.Centered && (Flags & TPM_BOTTOMALIGN) != 0;

    X = W32kFitPopupAxis(&Horizontal);
    Y = W32kFitPopupAxis(&Vertical);
    if (Exclude != NULL && Exclude->left < Exclude->right && Exclude->top < Exclude->bottom)
    {
        Horizontal.ExcludeStart = Exclude->left;
        Horizontal.ExcludeEnd = Exclude->right;
        Vertical.ExcludeStart = Exclude->top;
        Vertical.ExcludeEnd = Exclude->bottom;
        if (W32kPopupOverlaps(X, Y, &Horizontal, &Vertical))
        {
            /* FIXME: the placement when the pop-up fits on no side of the excluded rectangle */
            if (Flags & TPM_VERTICAL)
            {
                if (!W32kAvoidOnAxis(&Vertical, &Y))
                    W32kAvoidOnAxis(&Horizontal, &X);
            }
            else if (!W32kAvoidOnAxis(&Horizontal, &X))
            {
                W32kAvoidOnAxis(&Vertical, &Y);
            }
        }
    }

    Position->left = X;
    Position->top = Y;
    Position->right = W32kMovePopup(X, Size->cx);
    Position->bottom = W32kMovePopup(Y, Size->cy);
}

BOOL
NTAPI
NtUserCalculatePopupWindowPosition(
    _In_ const POINT *UserAnchor,
    _In_ const SIZE *UserSize,
    _In_ UINT Flags,
    _In_opt_ RECT *UserExclude,
    _Out_ RECT *UserPosition)
{
    POINT Anchor;
    SIZE Size;
    ULONG Dpi;
    RECT Exclude, Position;

    PAGED_CODE();

    if (Flags & ~W32K_POPUP_VALID_FLAGS)
    {
        W32kSetLastError(ERROR_INVALID_FLAGS);
        return FALSE;
    }
    if (UserPosition == NULL)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (UserAnchor == NULL || UserSize == NULL)
        return FALSE;

    _SEH2_TRY
    {
        ProbeForRead(UserAnchor, sizeof(*UserAnchor), sizeof(LONG));
        Anchor = *UserAnchor;
        ProbeForRead(UserSize, sizeof(*UserSize), sizeof(LONG));
        Size = *UserSize;
        if (UserExclude != NULL)
        {
            ProbeForRead(UserExclude, sizeof(*UserExclude), sizeof(LONG));
            Exclude = *UserExclude;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;

    if (Size.cx < 0 || Size.cy < 0)
    {
        W32kSetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (Flags & TPM_LAYOUTRTL)
        Flags ^= TPM_RIGHTALIGN;

    W32kEnterUserShared();
    Dpi = W32kCallerVirtualDpi();
    if (Dpi != 0)
    {
        W32kDpiPointToPhysical(&Anchor, Dpi);
        Size.cx = W32kDpiToPhysical(Size.cx, Dpi);
        Size.cy = W32kDpiToPhysical(Size.cy, Dpi);
        if (UserExclude != NULL)
            W32kDpiRectToPhysical(&Exclude, Dpi);
    }
    W32kCalculatePopupPosition(&Anchor, &Size, Flags, UserExclude != NULL ? &Exclude : NULL, &Position);
    if (Dpi != 0)
        W32kDpiRectToLogical(&Position, Dpi);
    W32kLeaveUser();

    _SEH2_TRY
    {
        ProbeForWrite(UserPosition, sizeof(*UserPosition), sizeof(LONG));
        *UserPosition = Position;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        W32kSetLastNtError(_SEH2_GetExceptionCode());
        _SEH2_YIELD(return FALSE);
    }
    _SEH2_END;
    return TRUE;
}
