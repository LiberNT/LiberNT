/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Window region rectangles shared by the software and GPU compositors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif
extern const RECTL *g_DwmShapeRects;
extern ULONG g_DwmShapeRectTotal;
#ifdef __cplusplus
}
#endif

static inline LONG
DwmShapeClampEdge(LONGLONG Edge)
{
    return Edge < (LONGLONG)(LONG)MINLONG ? (LONG)MINLONG : Edge > MAXLONG ? MAXLONG : (LONG)Edge;
}

/* Screen rectangle of a window rectangle, scaled like the window during an animation. */
static inline void
DwmWindowRectToScreen(const DWM_WIN *Window, const RECTL *Shape, LONG OriginX, LONG OriginY, RECT *Rect)
{
    LONGLONG Left, Top, Right, Bottom, X, Y;

    Left = Shape->left;
    Top = Shape->top;
    Right = Shape->right;
    Bottom = Shape->bottom;
    if (Window->AnimFlags != 0)
    {
        X = Window->AnimX;
        Y = Window->AnimY;
        if (Window->AnimFlags != DWM_ANIM_MAXIMIZE && Window->cx > 0 && Window->cy > 0)
        {
            Left = Left * Window->AnimCx / Window->cx;
            Right = Right * Window->AnimCx / Window->cx;
            Top = Top * Window->AnimCy / Window->cy;
            Bottom = Bottom * Window->AnimCy / Window->cy;
        }
    }
    else
    {
        X = Window->x;
        Y = Window->y;
    }
    Rect->left = DwmShapeClampEdge(X - OriginX + Left);
    Rect->top = DwmShapeClampEdge(Y - OriginY + Top);
    Rect->right = DwmShapeClampEdge(X - OriginX + Right);
    Rect->bottom = DwmShapeClampEdge(Y - OriginY + Bottom);
}

static inline BOOL
DwmWindowShapeRect(const DWM_WIN *Window, ULONG Index, LONG OriginX, LONG OriginY, RECT *Rect)
{
    if (!(Window->LayerFlags & DWM_WINDOW_SHAPED) || Index >= Window->ShapeRectCount ||
        g_DwmShapeRects == NULL || Window->ShapeRectBase > g_DwmShapeRectTotal ||
        Window->ShapeRectCount > g_DwmShapeRectTotal - Window->ShapeRectBase)
        return FALSE;
    DwmWindowRectToScreen(Window, &g_DwmShapeRects[Window->ShapeRectBase + Index], OriginX, OriginY, Rect);
    return TRUE;
}

/* Index-th part of the frame that the windows above it leave visible. FALSE once the parts are exhausted. */
static inline BOOL
DwmFrameShownRect(const DWM_WIN *Window, ULONG Index, LONG OriginX, LONG OriginY, RECT *Rect)
{
    RECTL Shown;

    if (Index >= Window->DxShownCount || g_DwmShapeRects == NULL || Window->DxShownBase > g_DwmShapeRectTotal ||
        Window->DxShownCount > g_DwmShapeRectTotal - Window->DxShownBase)
        return FALSE;
    Shown = g_DwmShapeRects[Window->DxShownBase + Index];
    Shown.left -= Window->SourceX;
    Shown.right -= Window->SourceX;
    Shown.top -= Window->SourceY;
    Shown.bottom -= Window->SourceY;
    DwmWindowRectToScreen(Window, &Shown, OriginX, OriginY, Rect);
    return TRUE;
}

/* Index-th part of Clip the window shows: Clip itself once for an unshaped window, else Clip
 * inside each region rectangle, possibly empty. FALSE once the parts are exhausted. */
static inline BOOL
DwmWindowShapeClip(const DWM_WIN *Window, ULONG Index, const RECT *Clip, LONG OriginX, LONG OriginY, RECT *Part)
{
    RECT Shape;

    if (!(Window->LayerFlags & DWM_WINDOW_SHAPED))
    {
        if (Index != 0)
            return FALSE;
        *Part = *Clip;
        return TRUE;
    }
    if (!DwmWindowShapeRect(Window, Index, OriginX, OriginY, &Shape))
        return FALSE;
    if (!IntersectRect(Part, Clip, &Shape))
        SetRectEmpty(Part);
    return TRUE;
}

/* Index-th part of Covered where windows above the frame hide it: the gaps around the visible rectangles, which come in
 * bands from top to bottom. Possibly empty. FALSE once the parts are exhausted. */
static inline BOOL
DwmFrameHiddenRect(const DWM_WIN *Window, ULONG Index, LONG OriginX, LONG OriginY, const RECT *Covered, RECT *Hidden)
{
    const ULONG Shown = Index / 3;
    RECT Rect, Other, Gap = *Covered;
    BOOL First, Last;

    if (!(Window->LayerFlags & DWM_WINDOW_DX_CLIPPED))
        return FALSE;
    if (Window->DxShownCount == 0)
    {
        *Hidden = *Covered;
        return Index == 0;
    }
    if (Shown == Window->DxShownCount)
    {
        if (Index % 3 != 0 || !DwmFrameShownRect(Window, Shown - 1, OriginX, OriginY, &Rect))
            return FALSE;
        Gap.top = Rect.bottom;
    }
    else
    {
        if (!DwmFrameShownRect(Window, Shown, OriginX, OriginY, &Rect))
            return FALSE;
        First = Shown == 0 || (DwmFrameShownRect(Window, Shown - 1, OriginX, OriginY, &Other) && Other.top != Rect.top);
        if (Index % 3 == 0)
        {
            Gap.top = Shown == 0 ? Covered->top : Other.bottom;
            Gap.bottom = First ? Rect.top : Gap.top;
        }
        else if (Index % 3 == 1)
        {
            if (!First)
                Gap.left = Other.right;
            Gap.right = Rect.left;
        }
        else
        {
            Last = !DwmFrameShownRect(Window, Shown + 1, OriginX, OriginY, &Other) || Other.top != Rect.top;
            Gap.left = Last ? Rect.right : Covered->right;
        }
        if (Index % 3 != 0)
        {
            Gap.top = Rect.top;
            Gap.bottom = Rect.bottom;
        }
    }
    if (!IntersectRect(Hidden, &Gap, Covered))
        SetRectEmpty(Hidden);
    return TRUE;
}
