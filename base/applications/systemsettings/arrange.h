/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display arrangement picture: drawing to scale, hit testing and where a dragged display lands
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#include "gdi/eng/multilayout.h"

#define ARRANGE_MAX_DISPLAYS MULTI_LAYOUT_MAX_DISPLAYS
#define ARRANGE_PICTURE_WIDTH 560
#define ARRANGE_PICTURE_HEIGHT 200
#define ARRANGE_PICTURE_MARGIN 16
#define ARRANGE_SNAP 12

typedef struct _ARRANGE_FIT
{
    LONG Num;
    LONG Den;
    POINTL Origin;
    POINTL Offset;
} ARRANGE_FIT;

/* A chosen path has the monitor of this one, or the monitor shows another source now */
static __inline BOOL
ArrangeTargetTaken(const DISPLAYCONFIG_PATH_INFO *Path, const DISPLAYCONFIG_PATH_INFO *All, UINT32 AllCount,
                   const DISPLAYCONFIG_PATH_INFO *Chosen, UINT32 ChosenCount)
{
    UINT32 i;

    for (i = 0; i < AllCount + ChosenCount; i++)
    {
        const DISPLAYCONFIG_PATH_INFO *Other = i < AllCount ? &All[i] : &Chosen[i - AllCount];

        if (i < AllCount && ((Path->flags & DISPLAYCONFIG_PATH_ACTIVE) || !(Other->flags & DISPLAYCONFIG_PATH_ACTIVE)))
            continue;
        if (Other->targetInfo.adapterId.LowPart == Path->targetInfo.adapterId.LowPart &&
            Other->targetInfo.adapterId.HighPart == Path->targetInfo.adapterId.HighPart &&
            Other->targetInfo.id == Path->targetInfo.id)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static __inline LONG
ArrangeScale(LONG Value, LONG Num, LONG Den)
{
    LONGLONG Product = (LONGLONG)Value * Num;

    return (LONG)((Product >= 0 ? Product + Den / 2 : Product - Den / 2) / Den);
}

/* One scale for every display, so the picture keeps their proportions, centred in Width x Height inside Margin */
static __inline VOID
ArrangeFit(const RECTL *Displays, ULONG Count, LONG Width, LONG Height, LONG Margin, ARRANGE_FIT *Fit)
{
    RECTL Bounds = { 0, 0, 1, 1 };
    LONG RoomX = max(Width - 2 * Margin, 1), RoomY = max(Height - 2 * Margin, 1), BoundsX, BoundsY;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (i == 0)
        {
            Bounds = Displays[0];
            continue;
        }
        Bounds.left = min(Bounds.left, Displays[i].left);
        Bounds.top = min(Bounds.top, Displays[i].top);
        Bounds.right = max(Bounds.right, Displays[i].right);
        Bounds.bottom = max(Bounds.bottom, Displays[i].bottom);
    }
    BoundsX = max(Bounds.right - Bounds.left, 1);
    BoundsY = max(Bounds.bottom - Bounds.top, 1);
    if ((LONGLONG)RoomX * BoundsY <= (LONGLONG)RoomY * BoundsX)
    {
        Fit->Num = RoomX;
        Fit->Den = BoundsX;
    }
    else
    {
        Fit->Num = RoomY;
        Fit->Den = BoundsY;
    }
    Fit->Origin.x = Bounds.left;
    Fit->Origin.y = Bounds.top;
    Fit->Offset.x = (Width - ArrangeScale(BoundsX, Fit->Num, Fit->Den)) / 2;
    Fit->Offset.y = (Height - ArrangeScale(BoundsY, Fit->Num, Fit->Den)) / 2;
}

static __inline VOID
ArrangeToPicture(const ARRANGE_FIT *Fit, const RECTL *Desktop, RECTL *Picture)
{
    Picture->left = Fit->Offset.x + ArrangeScale(Desktop->left - Fit->Origin.x, Fit->Num, Fit->Den);
    Picture->top = Fit->Offset.y + ArrangeScale(Desktop->top - Fit->Origin.y, Fit->Num, Fit->Den);
    Picture->right = Fit->Offset.x + ArrangeScale(Desktop->right - Fit->Origin.x, Fit->Num, Fit->Den);
    Picture->bottom = Fit->Offset.y + ArrangeScale(Desktop->bottom - Fit->Origin.y, Fit->Num, Fit->Den);
}

static __inline LONG
ArrangeToDesktop(const ARRANGE_FIT *Fit, LONG Length)
{
    return ArrangeScale(Length, Fit->Den, Fit->Num);
}

/* The display drawn under a point of the picture, the selected one first where tiles meet, or -1 */
static __inline LONG
ArrangeHitTest(const ARRANGE_FIT *Fit, const RECTL *Displays, ULONG Count, LONG Selected, LONG x, LONG y)
{
    RECTL Tile;
    ULONG i;

    for (i = 0; i <= Count; i++)
    {
        LONG Index = i == 0 ? Selected : (LONG)i - 1;

        if (Index < 0 || (ULONG)Index >= Count || (i != 0 && Index == Selected))
            continue;
        ArrangeToPicture(Fit, &Displays[Index], &Tile);
        if (x >= Tile.left && x < Tile.right && y >= Tile.top && y < Tile.bottom)
            return Index;
    }
    return -1;
}

static __inline BOOL
ArrangeOverlaps(const RECTL *Displays, ULONG Count, ULONG Skip, const RECTL *Rect)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (i != Skip && MultiLayoutOverlap(Rect->left, Rect->right, Displays[i].left, Displays[i].right) > 0 &&
            MultiLayoutOverlap(Rect->top, Rect->bottom, Displays[i].top, Displays[i].bottom) > 0)
        {
            return TRUE;
        }
    }
    return FALSE;
}

/* Where along another display's edge a display of Length lands: as dropped, lined up with a matching edge within Snap,
 * and sharing at least Snap of the edge so the pointer can cross */
static __inline LONG
ArrangeSlide(LONG Position, LONG Length, LONG Start, LONG End, LONG Snap)
{
    LONG Share = max(min(Snap, min(Length, End - Start)), 1);
    LONG ToStart = Position > Start ? Position - Start : Start - Position;
    LONG ToEnd = Position + Length > End ? Position + Length - End : End - Position - Length;

    if (ToStart <= Snap && (ToStart <= ToEnd || ToEnd > Snap))
        Position = Start;
    else if (ToEnd <= Snap)
        Position = End - Length;
    return min(max(Position, Start - Length + Share), End - Share);
}

/* The places where Moving touches Other along an edge: right of it, below, left of it and above */
static __inline VOID
ArrangeBeside(const RECTL *Other, LONG Left, LONG Top, LONG Width, LONG Height, LONG Snap, ULONG Side, RECTL *Place)
{
    switch (Side)
    {
        case 0:
            Place->left = Other->right;
            Place->top = ArrangeSlide(Top, Height, Other->top, Other->bottom, Snap);
            break;
        case 1:
            Place->left = ArrangeSlide(Left, Width, Other->left, Other->right, Snap);
            Place->top = Other->bottom;
            break;
        case 2:
            Place->left = Other->left - Width;
            Place->top = ArrangeSlide(Top, Height, Other->top, Other->bottom, Snap);
            break;
        default:
            Place->left = ArrangeSlide(Left, Width, Other->left, Other->right, Snap);
            Place->top = Other->top - Height;
            break;
    }
    Place->right = Place->left + Width;
    Place->bottom = Place->top + Height;
}

/* A display dropped with its top-left at Left,Top lands at the nearest place beside another display that overlaps none */
static __inline BOOL
ArrangeDrop(RECTL *Displays, ULONG Count, ULONG Index, LONG Left, LONG Top, LONG Snap)
{
    LONG Width = Displays[Index].right - Displays[Index].left, Height = Displays[Index].bottom - Displays[Index].top;
    LONGLONG Best = -1, Distance;
    RECTL Place, Landing = Displays[Index];
    ULONG i, Side;

    for (i = 0; i < Count; i++)
    {
        if (i == Index)
            continue;
        for (Side = 0; Side < 4; Side++)
        {
            ArrangeBeside(&Displays[i], Left, Top, Width, Height, Snap, Side, &Place);
            if (ArrangeOverlaps(Displays, Count, Index, &Place))
                continue;
            Distance = (LONGLONG)(Place.left - Left) * (Place.left - Left) + (LONGLONG)(Place.top - Top) * (Place.top - Top);
            if (Best < 0 || Distance < Best)
            {
                Best = Distance;
                Landing = Place;
            }
        }
    }
    Displays[Index] = Landing;
    return Best >= 0;
}

static __inline VOID
ArrangeReach(const RECTL *Displays, ULONG Count, ULONG Start, const BOOL *Among, BOOL *Reached)
{
    BOOL Grew = TRUE;
    ULONG i, j;

    for (i = 0; i < Count; i++)
        Reached[i] = i == Start;
    while (Grew)
    {
        Grew = FALSE;
        for (i = 0; i < Count; i++)
        {
            for (j = 0; !Reached[i] && Among[i] && j < Count; j++)
            {
                if (Reached[j] && MultiLayoutTouch(&Displays[i], &Displays[j]))
                {
                    Reached[i] = TRUE;
                    Grew = TRUE;
                }
            }
        }
    }
}

/* Each group of displays the move cut off from the dragged one slides the shortest way until it touches again */
static __inline VOID
ArrangeCloseGaps(RECTL *Displays, ULONG Count, ULONG Index, LONG Snap)
{
    BOOL Fixed[ARRANGE_MAX_DISPLAYS], Group[ARRANGE_MAX_DISPLAYS], Loose[ARRANGE_MAX_DISPLAYS], All[ARRANGE_MAX_DISPLAYS];
    RECTL Moved[ARRANGE_MAX_DISPLAYS], Place;
    LONGLONG Best, Distance;
    LONG BestX, BestY, x, y;
    ULONG i, j, k, Side, First;

    for (i = 0; i < Count; i++)
        All[i] = TRUE;
    for (;;)
    {
        ArrangeReach(Displays, Count, Index, All, Fixed);
        for (First = 0; First < Count && Fixed[First]; First++)
            ;
        if (First == Count)
            return;
        for (i = 0; i < Count; i++)
            Loose[i] = !Fixed[i];
        ArrangeReach(Displays, Count, First, Loose, Group);
        Best = -1;
        BestX = BestY = 0;
        for (i = 0; i < Count; i++)
        {
            for (j = 0; Group[i] && j < Count; j++)
            {
                for (Side = 0; Fixed[j] && Side < 4; Side++)
                {
                    ArrangeBeside(&Displays[j], Displays[i].left, Displays[i].top, Displays[i].right - Displays[i].left,
                                  Displays[i].bottom - Displays[i].top, Snap, Side, &Place);
                    x = Place.left - Displays[i].left;
                    y = Place.top - Displays[i].top;
                    for (k = 0; k < Count; k++)
                    {
                        Moved[k] = Displays[k];
                        if (Group[k])
                        {
                            Moved[k].left += x;
                            Moved[k].right += x;
                            Moved[k].top += y;
                            Moved[k].bottom += y;
                        }
                    }
                    for (k = 0; k < Count; k++)
                    {
                        if (Group[k] && ArrangeOverlaps(Moved, Count, k, &Moved[k]))
                            break;
                    }
                    Distance = (LONGLONG)x * x + (LONGLONG)y * y;
                    if (k == Count && (Best < 0 || Distance < Best))
                    {
                        Best = Distance;
                        BestX = x;
                        BestY = y;
                    }
                }
            }
        }
        if (Best < 0)
            return;
        for (k = 0; k < Count; k++)
        {
            if (Group[k])
            {
                Displays[k].left += BestX;
                Displays[k].right += BestX;
                Displays[k].top += BestY;
                Displays[k].bottom += BestY;
            }
        }
    }
}

/* The main display's top-left is desktop (0,0) */
static __inline VOID
ArrangeNormalize(RECTL *Displays, ULONG Count, ULONG Main)
{
    LONG x = Displays[Main].left, y = Displays[Main].top;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        Displays[i].left -= x;
        Displays[i].right -= x;
        Displays[i].top -= y;
        Displays[i].bottom -= y;
    }
}

static __inline BOOL
ArrangeDuplicated(const RECTL *Displays, ULONG Count, ULONG Index)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (i != Index && MultiLayoutSame(&Displays[i], &Displays[Index]))
            return TRUE;
    }
    return FALSE;
}

static __inline BOOL
ArrangeMove(RECTL *Displays, ULONG Count, ULONG Index, LONG Left, LONG Top, LONG Snap)
{
    if (!ArrangeDrop(Displays, Count, Index, Left, Top, Snap))
        return FALSE;
    ArrangeCloseGaps(Displays, Count, Index, Snap);
    return TRUE;
}

/* Drops a display, closes the gaps it left and puts the main display back at (0,0); a duplicated display does not move */
static __inline BOOL
ArrangePlace(RECTL *Displays, ULONG Count, ULONG Index, ULONG Main, LONG Left, LONG Top, LONG Snap)
{
    RECTL Before[ARRANGE_MAX_DISPLAYS];
    ULONG i;

    if (Count < 2 || Count > ARRANGE_MAX_DISPLAYS || Index >= Count || Main >= Count ||
        ArrangeDuplicated(Displays, Count, Index))
    {
        return FALSE;
    }
    for (i = 0; i < Count; i++)
        Before[i] = Displays[i];
    if (ArrangeMove(Displays, Count, Index, Left, Top, Snap))
    {
        ArrangeNormalize(Displays, Count, Main);
        if (MultiLayoutValid(Displays, Count))
            return TRUE;
    }
    for (i = 0; i < Count; i++)
        Displays[i] = Before[i];
    return FALSE;
}

/* Takes a display out: the others close the gap, and when the main one leaves, the display that showed its picture or else the first becomes main */
static __inline BOOL
ArrangeRemove(RECTL *Displays, ULONG *Count, ULONG Index, ULONG *Main, LONG Snap)
{
    RECTL Left[ARRANGE_MAX_DISPLAYS];
    ULONG i, Kept = 0, NewMain = 0;

    if (*Count < 2 || *Count > ARRANGE_MAX_DISPLAYS || Index >= *Count || *Main >= *Count)
        return FALSE;
    for (i = 0; i < *Count; i++)
    {
        if (i == Index)
            continue;
        if (i == *Main || (Index == *Main && NewMain == 0 && MultiLayoutSame(&Displays[i], &Displays[Index])))
            NewMain = Kept;
        Left[Kept++] = Displays[i];
    }
    ArrangeCloseGaps(Left, Kept, NewMain, Snap);
    ArrangeNormalize(Left, Kept, NewMain);
    if (!MultiLayoutValid(Left, Kept))
        return FALSE;
    for (i = 0; i < Kept; i++)
        Displays[i] = Left[i];
    *Count = Kept;
    *Main = NewMain;
    return TRUE;
}

/* A move waiting for Apply holds while every display keeps its size */
static __inline BOOL
ArrangeMoveHolds(const RECTL *Moved, const RECTL *Current, ULONG Count)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Moved[i].right - Moved[i].left != Current[i].right - Current[i].left ||
            Moved[i].bottom - Moved[i].top != Current[i].bottom - Current[i].top)
        {
            return FALSE;
        }
    }
    return TRUE;
}

/* An arrow key moves a display two snap distances that way; past the end of an edge it goes round the corner */
static __inline BOOL
ArrangeNudge(RECTL *Displays, ULONG Count, ULONG Index, ULONG Main, LONG StepX, LONG StepY, LONG Snap)
{
    RECTL Moved[ARRANGE_MAX_DISPLAYS];
    LONG Step = 2 * max(Snap, 1);
    ULONG i;

    if (Count < 2 || Count > ARRANGE_MAX_DISPLAYS || Index >= Count || Main >= Count || (StepX == 0) == (StepY == 0) ||
        ArrangeDuplicated(Displays, Count, Index))
    {
        return FALSE;
    }
    for (i = 0; i < Count; i++)
        Moved[i] = Displays[i];
    if (!ArrangeMove(Moved, Count, Index, Displays[Index].left + StepX * Step, Displays[Index].top + StepY * Step, Snap) ||
        (StepX * (Moved[Index].left - Displays[Index].left) <= 0 && StepY * (Moved[Index].top - Displays[Index].top) <= 0))
    {
        return FALSE;
    }
    ArrangeNormalize(Moved, Count, Main);
    if (!MultiLayoutValid(Moved, Count))
        return FALSE;
    for (i = 0; i < Count; i++)
        Displays[i] = Moved[i];
    return TRUE;
}
