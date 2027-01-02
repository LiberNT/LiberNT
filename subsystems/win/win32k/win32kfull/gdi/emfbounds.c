/*
 * The bounds of the shapes recorded in an enhanced metafile
 *
 * Copyright 1999 Huw D M Davies
 * Copyright 2021 Jacek Caban for CodeWeavers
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

#include "pathp.h"

static
VOID
W32kMetafileAddBounds(
    _Inout_ PW32K_DC Dc,
    _Inout_ PW32K_PATH_CONTEXT Context,
    _In_ LONG Left,
    _In_ LONG Top,
    _In_ LONG Right,
    _In_ LONG Bottom)
{
    RECTL *Bounds = &Context->Attr.EmfBounds;
    POINT Points[2] = { { Left, Top }, { Right, Bottom } };
    RECTL Device;
    RECT Box;

    W32kPathLogicalToDevice(Context, Points, 2);
    Device.left = min(Points[0].x, Points[1].x);
    Device.top = min(Points[0].y, Points[1].y);
    Device.right = max(Points[0].x, Points[1].x);
    Device.bottom = max(Points[0].y, Points[1].y);
    if (Dc->BoundsEnabled)
    {
        Box.left = Device.left;
        Box.top = Device.top;
        Box.right = Device.right < MAXLONG ? Device.right + 1 : MAXLONG;
        Box.bottom = Device.bottom < MAXLONG ? Device.bottom + 1 : MAXLONG;
        W32kAddDeviceBounds(Dc, &Box);
    }
    if (Bounds->left > Bounds->right)
    {
        *Bounds = Device;
        return;
    }
    Bounds->left = min(Bounds->left, Device.left);
    Bounds->top = min(Bounds->top, Device.top);
    Bounds->right = max(Bounds->right, Device.right);
    Bounds->bottom = max(Bounds->bottom, Device.bottom);
}

static
BOOL
W32kMetafileArcBounds(
    _Inout_ PW32K_DC Dc,
    _Inout_ PW32K_PATH_CONTEXT Context,
    _In_reads_(8) const INT *Value,
    _In_ INT Lines,
    _In_ BOOLEAN Clockwise)
{
    LONG Left = min(Value[0], Value[2]), Top = min(Value[1], Value[3]);
    LONG Right = max(Value[0], Value[2]), Bottom = max(Value[1], Value[3]);
    double Start, End, Swap, StartX, StartY, EndX, EndY;
    LONG CenterX, CenterY;
    RECT Box;
    INT Quadrant;

    if (Left == Right || Top == Bottom)
        return FALSE;
    if (Context->Attr.GraphicsMode == GM_COMPATIBLE)
    {
        Right--;
        Bottom--;
    }
    CenterX = (Left + Right + 1) / 2;
    CenterY = (Top + Bottom + 1) / 2;
    Start = atan2(-(double)(Value[5] - CenterY), (double)(Value[4] - CenterX));
    End = atan2(-(double)(Value[7] - CenterY), (double)(Value[6] - CenterX));
    if (Clockwise)
    {
        Swap = Start;
        Start = End;
        End = Swap;
    }
    StartX = (Right - Left + 1) / 2 * cos(Start) + CenterX;
    StartY = -(Bottom - Top + 1) / 2 * sin(Start) + CenterY;
    EndX = (Right - Left + 1) / 2 * cos(End) + CenterX;
    EndY = -(Bottom - Top + 1) / 2 * sin(End) + CenterY;
    if (Start < 0)
        Start += 2 * M_PI;
    if (End < 0)
        End += 2 * M_PI;
    if (End < Start)
        End += 2 * M_PI;
    ASSERT(End >= Start);

    Box.left = (LONG)min(StartX, EndX);
    Box.top = (LONG)min(StartY, EndY);
    Box.right = (LONG)max(StartX, EndX);
    Box.bottom = (LONG)max(StartY, EndY);
    for (Quadrant = 0; Quadrant <= 8; Quadrant++)
    {
        if (Quadrant * M_PI_2 < Start || Quadrant * M_PI_2 > End)
            continue;
        switch (Quadrant % 4)
        {
            case 0:
                Box.right = Right;
                break;
            case 1:
                Box.top = Top;
                break;
            case 2:
                Box.left = Left;
                break;
            default:
                Box.bottom = Bottom;
                break;
        }
    }
    if (Lines == 2)
    {
        Box.left = min(Box.left, CenterX);
        Box.top = min(Box.top, CenterY);
        Box.right = max(Box.right, CenterX);
        Box.bottom = max(Box.bottom, CenterY);
    }
    else if (Lines == -1)
    {
        Box.left = min(Box.left, Context->Attr.CurrentPosition.x);
        Box.top = min(Box.top, Context->Attr.CurrentPosition.y);
        Box.right = max(Box.right, Context->Attr.CurrentPosition.x);
        Box.bottom = max(Box.bottom, Context->Attr.CurrentPosition.y);
    }
    W32kMetafileAddBounds(Dc, Context, Box.left, Box.top, Box.right, Box.bottom);
    return TRUE;
}

/* gdi32 adds the bounds of the other shapes when it records them */
BOOL
W32kMetafileShape(
    _Inout_ PW32K_DC Dc,
    _Inout_ PW32K_PATH_CONTEXT Context,
    _In_ const W32K_SHAPE *Shape)
{
    const INT *v = Shape->Value;
    INT Arc[8];
    LONG Shrink = Context->Attr.GraphicsMode == GM_COMPATIBLE ? 1 : 0;
    LONG Radius;

    switch (Shape->Kind)
    {
        case W32kShapeLineTo:
            W32kMetafileAddBounds(Dc, Context, min(v[0], Context->Attr.CurrentPosition.x),
                                  min(v[1], Context->Attr.CurrentPosition.y), max(v[0], Context->Attr.CurrentPosition.x),
                                  max(v[1], Context->Attr.CurrentPosition.y));
            return TRUE;
        case W32kShapeRectangle:
        case W32kShapeRoundRect:
        case W32kShapeEllipse:
            if (v[0] == v[2] || v[1] == v[3])
                return FALSE;
            W32kMetafileAddBounds(Dc, Context, min(v[0], v[2]), min(v[1], v[3]), max(v[0], v[2]) - Shrink,
                                  max(v[1], v[3]) - Shrink);
            return TRUE;
        case W32kShapeArc:
            return W32kMetafileArcBounds(Dc, Context, v, Shape->Lines, Context->Attr.ArcDirection == AD_CLOCKWISE);
        case W32kShapeAngleArc:
            Radius = (LONG)Shape->Radius;
            Arc[0] = v[0] - Radius;
            Arc[1] = v[1] - Radius;
            Arc[2] = v[0] + Radius;
            Arc[3] = v[1] + Radius;
            Arc[4] = W32kRound(v[0] + cos(Shape->StartAngle * M_PI / 180) * Radius);
            Arc[5] = W32kRound(v[1] - sin(Shape->StartAngle * M_PI / 180) * Radius);
            Arc[6] = Shape->Position.x;
            Arc[7] = Shape->Position.y;
            return W32kMetafileArcBounds(Dc, Context, Arc, -1, Shape->SweepAngle < 0);
        default:
            return TRUE;
    }
}

VOID
W32kMetafilePixel(
    _In_ PW32K_DC Dc,
    _In_ INT X,
    _In_ INT Y)
{
    W32K_PATH_CONTEXT Context;

    ASSERT(Dc->Lock != 0);
    ASSERT(W32kDcRecordsMetafile(Dc));
    W32kPathContext(Dc, &Context);
    W32kMetafileAddBounds(Dc, &Context, X, Y, X, Y);
    W32kDcWriteAttr(Dc, &Context.Attr);
}
