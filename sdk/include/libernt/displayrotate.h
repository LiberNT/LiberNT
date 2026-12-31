/*
 * PROJECT:     LiberNT headers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Turns the picture of a desktop onto the scanout surface of a rotated display
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

/* The orientation is a DMDO_ value: how many quarters the desktop is turned counterclockwise on the scanout surface */
#define DISPLAY_TURN_MASK 3

static __inline BOOLEAN
DisplayTurnSwapsSize(ULONG Orientation)
{
    ASSERT(Orientation <= DISPLAY_TURN_MASK);
    return (Orientation & 1) != 0;
}

static __inline VOID
DisplayTurnSize(ULONG Orientation, const SIZEL *Size, SIZEL *Turned)
{
    SIZEL Result = *Size;

    if (DisplayTurnSwapsSize(Orientation))
    {
        Result.cx = Size->cy;
        Result.cy = Size->cx;
    }
    *Turned = Result;
}

/* A rectangle of the desktop, which has the size Desktop, as a rectangle of the scanout surface */
static __inline VOID
DisplayTurnRect(ULONG Orientation, const SIZEL *Desktop, const RECTL *Rect, RECTL *Scanout)
{
    RECTL Result = *Rect;

    ASSERT(Orientation <= DISPLAY_TURN_MASK);
    switch (Orientation)
    {
        case 1:
            Result.left = Rect->top;
            Result.top = Desktop->cx - Rect->right;
            Result.right = Rect->bottom;
            Result.bottom = Desktop->cx - Rect->left;
            break;
        case 2:
            Result.left = Desktop->cx - Rect->right;
            Result.top = Desktop->cy - Rect->bottom;
            Result.right = Desktop->cx - Rect->left;
            Result.bottom = Desktop->cy - Rect->top;
            break;
        case 3:
            Result.left = Desktop->cy - Rect->bottom;
            Result.top = Rect->left;
            Result.right = Desktop->cy - Rect->top;
            Result.bottom = Rect->right;
            break;
    }
    *Scanout = Result;
}

/* Copies a rectangle of a 32-bit desktop picture, which lies inside it, to its place on the scanout surface */
static __inline VOID
DisplayTurnBits(ULONG Orientation, const SIZEL *Desktop, const UCHAR *Source, LONG SourceDelta,
                UCHAR *Target, LONG TargetDelta, const RECTL *Rect)
{
    const ULONG *Pixel;
    RECTL Start, Placed;
    LONG_PTR Right, Down;
    UCHAR *Row, *Place;
    LONG x, y;

    ASSERT(Rect->left >= 0);
    ASSERT(Rect->right <= Desktop->cx);
    ASSERT(Rect->top >= 0);
    ASSERT(Rect->bottom <= Desktop->cy);
    if (Rect->left >= Rect->right || Rect->top >= Rect->bottom)
        return;
    switch (Orientation)
    {
        case 1:
            Right = -(LONG_PTR)TargetDelta;
            Down = sizeof(ULONG);
            break;
        case 2:
            Right = -(LONG_PTR)sizeof(ULONG);
            Down = -(LONG_PTR)TargetDelta;
            break;
        case 3:
            Right = TargetDelta;
            Down = -(LONG_PTR)sizeof(ULONG);
            break;
        default:
            ASSERT(Orientation == 0);
            Right = sizeof(ULONG);
            Down = TargetDelta;
            break;
    }
    Start.left = Rect->left;
    Start.top = Rect->top;
    Start.right = Rect->left + 1;
    Start.bottom = Rect->top + 1;
    DisplayTurnRect(Orientation, Desktop, &Start, &Placed);
    Row = Target + (LONG_PTR)Placed.top * TargetDelta + (LONG_PTR)Placed.left * (LONG_PTR)sizeof(ULONG);
    for (y = Rect->top; y < Rect->bottom; y++, Row += Down)
    {
        Pixel = (const ULONG *)(Source + (LONG_PTR)y * SourceDelta) + Rect->left;
        Place = Row;
        for (x = Rect->left; x < Rect->right; x++, Place += Right)
            *(ULONG *)Place = *Pixel++;
    }
}
