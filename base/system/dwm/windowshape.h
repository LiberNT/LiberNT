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

/* Screen rectangle of one window region rectangle, scaled like the window during an animation. */
static inline BOOL
DwmWindowShapeRect(const DWM_WIN *Window, ULONG Index, LONG OriginX, LONG OriginY, RECT *Rect)
{
    const RECTL *Shape;
    LONGLONG Left, Top, Right, Bottom, X, Y;

    if (!(Window->LayerFlags & DWM_WINDOW_SHAPED) || Index >= Window->ShapeRectCount ||
        g_DwmShapeRects == NULL || Window->ShapeRectBase > g_DwmShapeRectTotal ||
        Window->ShapeRectCount > g_DwmShapeRectTotal - Window->ShapeRectBase)
        return FALSE;
    Shape = &g_DwmShapeRects[Window->ShapeRectBase + Index];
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
