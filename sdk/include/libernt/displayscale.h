/*
 * PROJECT:     LiberNT headers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fits the picture of a duplicated desktop onto a display of another size
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

/* The largest area of the screen with the shape of the desktop, centered */
static __inline VOID
MultiScalePicture(const SIZEL *Desktop, const SIZEL *Screen, RECTL *Picture)
{
    LONGLONG Width = Screen->cx, Height = Screen->cy;

    if (Width * Desktop->cy > Height * Desktop->cx)
        Width = max(Height * Desktop->cx / Desktop->cy, 1);
    else
        Height = max(Width * Desktop->cy / Desktop->cx, 1);
    Picture->left = (LONG)((Screen->cx - Width) / 2);
    Picture->top = (LONG)((Screen->cy - Height) / 2);
    Picture->right = Picture->left + (LONG)Width;
    Picture->bottom = Picture->top + (LONG)Height;
}

static __inline LONG
MultiScaleDown(LONG Value, LONG To, LONG From)
{
    return (LONG)((LONGLONG)Value * To / From);
}

static __inline LONG
MultiScaleUp(LONG Value, LONG To, LONG From)
{
    return (LONG)(((LONGLONG)Value * To + From - 1) / From);
}

static __inline VOID
MultiScalePoint(const SIZEL *Desktop, const RECTL *Picture, POINTL *Point)
{
    Point->x = Picture->left + MultiScaleDown(Point->x, Picture->right - Picture->left, Desktop->cx);
    Point->y = Picture->top + MultiScaleDown(Point->y, Picture->bottom - Picture->top, Desktop->cy);
}

/* Every screen pixel that shows a part of the rectangle, which lies inside the desktop */
static __inline VOID
MultiScaleRect(const SIZEL *Desktop, const RECTL *Picture, const RECTL *Rect, RECTL *Scaled)
{
    LONG Width = Picture->right - Picture->left, Height = Picture->bottom - Picture->top;

    Scaled->left = Picture->left + MultiScaleDown(Rect->left, Width, Desktop->cx);
    Scaled->top = Picture->top + MultiScaleDown(Rect->top, Height, Desktop->cy);
    Scaled->right = Picture->left + MultiScaleUp(Rect->right, Width, Desktop->cx);
    Scaled->bottom = Picture->top + MultiScaleUp(Rect->bottom, Height, Desktop->cy);
}

/* A 32-bit screen pixel is the mean of the desktop pixels it covers */
static __inline VOID
MultiScaleBits(const UCHAR *Source, LONG SourceDelta, const SIZEL *Desktop, UCHAR *Target, LONG TargetDelta,
               const RECTL *Picture, const RECTL *Part)
{
    const LONG Width = Picture->right - Picture->left, Height = Picture->bottom - Picture->top;
    ULONGLONG Sum[4];
    ULONG Count, Channel;
    LONG x, y, sx, sy, Left, Right, Top, Bottom;
    const UCHAR *Pixel;

    for (y = Part->top; y < Part->bottom; y++)
    {
        Top = MultiScaleDown(y - Picture->top, Desktop->cy, Height);
        Bottom = max(MultiScaleDown(y - Picture->top + 1, Desktop->cy, Height), Top + 1);
        for (x = Part->left; x < Part->right; x++)
        {
            Left = MultiScaleDown(x - Picture->left, Desktop->cx, Width);
            Right = max(MultiScaleDown(x - Picture->left + 1, Desktop->cx, Width), Left + 1);
            Sum[0] = Sum[1] = Sum[2] = Sum[3] = 0;
            for (sy = Top; sy < Bottom; sy++)
            {
                Pixel = Source + (LONG_PTR)sy * SourceDelta + (LONG_PTR)Left * 4;
                for (sx = Left; sx < Right; sx++, Pixel += 4)
                {
                    for (Channel = 0; Channel < 4; Channel++)
                        Sum[Channel] += Pixel[Channel];
                }
            }
            Count = (ULONG)(Bottom - Top) * (ULONG)(Right - Left);
            for (Channel = 0; Channel < 4; Channel++)
                Target[(LONG_PTR)y * TargetDelta + (LONG_PTR)x * 4 + Channel] = (UCHAR)((Sum[Channel] + Count / 2) / Count);
        }
    }
}
