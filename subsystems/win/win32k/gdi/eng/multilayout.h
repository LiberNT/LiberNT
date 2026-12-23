/*
 * PROJECT:     LiberNT Win32k subsystem
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Keeps the displays of the desktop touching, without gaps or overlaps, with the primary at the origin
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#define MULTI_LAYOUT_MAX_DISPLAYS 16

static __inline LONG
MultiLayoutOverlap(LONG a0, LONG a1, LONG b0, LONG b1)
{
    return min(a1, b1) - max(a0, b0);
}

static __inline LONGLONG
MultiLayoutDistance(const RECTL *Display)
{
    return (Display->left < 0 ? -(LONGLONG)Display->left : Display->left) +
           (Display->top < 0 ? -(LONGLONG)Display->top : Display->top);
}

static __inline BOOL
MultiLayoutSame(const RECTL *a, const RECTL *b)
{
    return a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}

/* Duplicated displays share one rect; they count as one display of the layout. Two corners that meet are enough. */
static __inline BOOL
MultiLayoutTouch(const RECTL *a, const RECTL *b)
{
    return MultiLayoutSame(a, b) ||
           ((a->right == b->left || b->right == a->left) && MultiLayoutOverlap(a->top, a->bottom, b->top, b->bottom) >= 0) ||
           ((a->bottom == b->top || b->bottom == a->top) && MultiLayoutOverlap(a->left, a->right, b->left, b->right) >= 0);
}

static __inline BOOL
MultiLayoutIntersect(const RECTL *a, const RECTL *b)
{
    return MultiLayoutOverlap(a->left, a->right, b->left, b->right) > 0 && MultiLayoutOverlap(a->top, a->bottom, b->top, b->bottom) > 0;
}

static __inline BOOL
MultiLayoutValid(const RECTL *Displays, ULONG Count)
{
    BOOL Reached[MULTI_LAYOUT_MAX_DISPLAYS] = { FALSE };
    BOOL Origin = FALSE, Grew = TRUE;
    ULONG i, j;

    if (Count == 0 || Count > MULTI_LAYOUT_MAX_DISPLAYS)
        return TRUE;
    for (i = 0; i < Count; i++)
    {
        if (Displays[i].left == 0 && Displays[i].top == 0)
        {
            Origin = TRUE;
            Reached[i] = TRUE;
        }
        for (j = i + 1; j < Count; j++)
        {
            if (!MultiLayoutSame(&Displays[i], &Displays[j]) && MultiLayoutIntersect(&Displays[i], &Displays[j]))
                return FALSE;
        }
    }
    if (!Origin)
        return FALSE;
    while (Grew)
    {
        Grew = FALSE;
        for (i = 0; i < Count; i++)
        {
            for (j = 0; !Reached[i] && j < Count; j++)
            {
                if (Reached[j] && MultiLayoutTouch(&Displays[i], &Displays[j]))
                {
                    Reached[i] = TRUE;
                    Grew = TRUE;
                }
            }
        }
    }
    for (i = 0; i < Count; i++)
    {
        if (!Reached[i])
            return FALSE;
    }
    return TRUE;
}

/* The displays that show a point of the desktop, one bit each; a negative x is no point */
static __inline ULONG
MultiLayoutDisplaysAt(const RECTL *Displays, ULONG Count, LONG x, LONG y)
{
    ULONG i, Mask = 0;

    for (i = 0; x >= 0 && i < Count && i < sizeof(Mask) * 8; i++)
    {
        if (x >= Displays[i].left && x < Displays[i].right && y >= Displays[i].top && y < Displays[i].bottom)
            Mask |= 1UL << i;
    }
    return Mask;
}

typedef struct _MULTI_LAYOUT_MODE
{
    LONG Width;
    LONG Height;
    ULONG BitsPerPel;
    ULONG Frequency;
    BOOL Interlaced;
} MULTI_LAYOUT_MODE;

#define MULTI_LAYOUT_BEST_CLONE 3

/* A mode that duplicates the main display: its size and depth, progressive before interlaced, its refresh rate first */
static __inline BOOL
MultiLayoutBetterCloneMode(const MULTI_LAYOUT_MODE *Mode, const MULTI_LAYOUT_MODE *Main, ULONG *BestScore)
{
    ULONG Score;

    if (Mode->Width != Main->Width || Mode->Height != Main->Height || Mode->BitsPerPel != Main->BitsPerPel)
        return FALSE;
    Score = Mode->Interlaced ? 1 : (Mode->Frequency == Main->Frequency ? MULTI_LAYOUT_BEST_CLONE : 2);
    if (Score <= *BestScore)
        return FALSE;
    *BestScore = Score;
    return TRUE;
}

/* A display joining the desktop goes to the right of the others. With bDuplicate it duplicates the display at the origin when it shows the same size. */
static __inline BOOL
MultiLayoutPlaceNew(const RECTL *Displays, ULONG Count, LONG Width, LONG Height, BOOL bDuplicate, POINTL *Position)
{
    LONG Right = 0;
    BOOL Duplicate = FALSE;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        Right = max(Right, Displays[i].right);
        if (bDuplicate && Displays[i].left == 0 && Displays[i].top == 0 && Displays[i].right == Width && Displays[i].bottom == Height)
            Duplicate = TRUE;
    }
    Position->x = Duplicate ? 0 : Right;
    Position->y = 0;
    return Duplicate;
}

/* The display nearest the origin moves to it and the others keep their place around it */
static __inline VOID
MultiLayoutToOrigin(RECTL *Displays, ULONG Count)
{
    ULONGLONG Distance, Nearest = ~0ULL;
    LONG dx = 0, dy = 0;
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Displays[i].left == 0 && Displays[i].top == 0)
            return;
        Distance = (ULONGLONG)((LONGLONG)Displays[i].left * Displays[i].left) + (ULONGLONG)((LONGLONG)Displays[i].top * Displays[i].top);
        if (Distance < Nearest)
        {
            Nearest = Distance;
            dx = -Displays[i].left;
            dy = -Displays[i].top;
        }
    }
    for (i = 0; i < Count; i++)
    {
        Displays[i].left += dx;
        Displays[i].right += dx;
        Displays[i].top += dy;
        Displays[i].bottom += dy;
    }
}

static __inline BOOL
MultiLayoutBlocked(const RECTL *Displays, ULONG Count, const BOOL *Placed, const RECTL *Display)
{
    ULONG i;

    for (i = 0; i < Count; i++)
    {
        if (Placed[i] && MultiLayoutIntersect(Display, &Displays[i]))
            return TRUE;
    }
    return FALSE;
}

static __inline VOID
MultiLayoutMoveTo(RECTL *Display, LONG x, LONG y)
{
    Display->right += x - Display->left;
    Display->bottom += y - Display->top;
    Display->left = x;
    Display->top = y;
}

/* The place beside another display on one of its four sides, as near as that side allows */
static __inline VOID
MultiLayoutBeside(const RECTL *Other, ULONG Side, RECTL *Display)
{
    LONG Width = Display->right - Display->left, Height = Display->bottom - Display->top;
    LONG x = max(Other->left - Width, min(Other->right, Display->left));
    LONG y = max(Other->top - Height, min(Other->bottom, Display->top));

    if (Side < 2)
        x = Side == 0 ? Other->right : Other->left - Width;
    else
        y = Side == 2 ? Other->bottom : Other->top - Height;
    MultiLayoutMoveTo(Display, x, y);
}

/* A display that meets the others only at a corner slides along one axis until it shares an edge, when there is one to reach */
static __inline VOID
MultiLayoutSlide(const RECTL *Displays, ULONG Count, const BOOL *Placed, RECTL *Display)
{
    RECTL Moved, Slid = *Display;
    LONG Distance, Best = -1;
    ULONG i, Side;

    for (i = 0; i < Count; i++)
    {
        if (Placed[i] && MultiLayoutTouch(Display, &Displays[i]) &&
            (MultiLayoutOverlap(Display->left, Display->right, Displays[i].left, Displays[i].right) > 0 ||
             MultiLayoutOverlap(Display->top, Display->bottom, Displays[i].top, Displays[i].bottom) > 0))
        {
            return;
        }
    }
    for (i = 0; i < Count; i++)
    {
        for (Side = 0; Placed[i] && Side < 4; Side++)
        {
            Moved = *Display;
            MultiLayoutBeside(&Displays[i], Side, &Moved);
            if ((Side < 2 ? Moved.top != Display->top || MultiLayoutOverlap(Moved.top, Moved.bottom, Displays[i].top, Displays[i].bottom) <= 0
                          : Moved.left != Display->left || MultiLayoutOverlap(Moved.left, Moved.right, Displays[i].left, Displays[i].right) <= 0) ||
                MultiLayoutBlocked(Displays, Count, Placed, &Moved))
            {
                continue;
            }
            Distance = max(Moved.left, Display->left) - min(Moved.left, Display->left) + max(Moved.top, Display->top) - min(Moved.top, Display->top);
            if (Best < 0 || Distance < Best)
            {
                Best = Distance;
                Slid = Moved;
            }
        }
    }
    *Display = Slid;
}

/* Where a display goes to touch the displays that are placed: along one axis when that is enough, and the nearest place
   in thousandths of the main display, which is the distance returned */
static __inline LONGLONG
MultiLayoutNearest(const RECTL *Displays, ULONG Count, const BOOL *Placed, const RECTL *Main, const RECTL *Display, RECTL *Nearest)
{
    LONGLONG Distance, Best = -1;
    BOOL Touches = FALSE;
    ULONG i, Side, Axes;
    RECTL Moved;

    for (i = 0; i < Count; i++)
        Touches |= Placed[i] && MultiLayoutTouch(Display, &Displays[i]);
    *Nearest = *Display;
    if (Touches && !MultiLayoutBlocked(Displays, Count, Placed, Display))
        return 0;
    for (Axes = 1; Best < 0 && Axes <= 2; Axes++)
    {
        for (i = 0; i < Count; i++)
        {
            for (Side = 0; Placed[i] && Side < 4; Side++)
            {
                Moved = *Display;
                MultiLayoutBeside(&Displays[i], Side, &Moved);
                if ((Axes == 1 && Moved.left != Display->left && Moved.top != Display->top) ||
                    MultiLayoutBlocked(Displays, Count, Placed, &Moved))
                {
                    continue;
                }
                if (Axes == 2)
                    MultiLayoutSlide(Displays, Count, Placed, &Moved);
                Distance = (LONGLONG)(max(Moved.left, Display->left) - min(Moved.left, Display->left)) * 1000 / Main->right +
                           (LONGLONG)(max(Moved.top, Display->top) - min(Moved.top, Display->top)) * 1000 / Main->bottom;
                if (Best < 0 || Distance < Best)
                {
                    Best = Distance;
                    *Nearest = Moved;
                }
            }
        }
    }
    return Best;
}

/* The display at the origin stays, and the others move as little as it takes to close gaps and overlaps. What touches a display moves with it. */
static __inline VOID
MultiLayoutClose(RECTL *Displays, ULONG Count)
{
    BOOL Placed[MULTI_LAYOUT_MAX_DISPLAYS] = { FALSE }, Moves[MULTI_LAYOUT_MAX_DISPLAYS], Grew;
    RECTL Nearest = { 0 }, Main, Place, From;
    LONGLONG Distance, Best;
    ULONG Duplicates[MULTI_LAYOUT_MAX_DISPLAYS];
    ULONG i, j, Next;

    if (Count == 0 || Count > MULTI_LAYOUT_MAX_DISPLAYS)
        return;
    for (i = 0; i < Count; i++)
    {
        for (j = 0; !MultiLayoutSame(&Displays[i], &Displays[j]); j++)
            ;
        Duplicates[i] = j;
    }
    MultiLayoutToOrigin(Displays, Count);
    for (i = 0; Displays[i].left != 0 || Displays[i].top != 0; i++)
        ;
    Main = Displays[i];
    for (Next = i; Next < Count;)
    {
        for (i = 0; i < Count; i++)
            Placed[i] |= Duplicates[i] == Duplicates[Next];
        Next = Count;
        Best = 0;
        for (i = 0; i < Count; i++)
        {
            if (Placed[i])
                continue;
            Distance = MultiLayoutNearest(Displays, Count, Placed, &Main, &Displays[i], &Place);
            if (Next == Count || Distance < Best)
            {
                Next = i;
                Best = Distance;
                Nearest = Place;
            }
        }
        if (Next == Count)
            break;
        for (i = 0; i < Count; i++)
            Moves[i] = Duplicates[i] == Duplicates[Next];
        for (Grew = !MultiLayoutSame(&Nearest, &Displays[Next]); Grew;)
        {
            Grew = FALSE;
            for (i = 0; i < Count; i++)
            {
                for (j = 0; !Placed[i] && !Moves[i] && j < Count; j++)
                {
                    if (Moves[j] && MultiLayoutTouch(&Displays[i], &Displays[j]))
                        Moves[i] = Grew = TRUE;
                }
            }
        }
        From = Displays[Next];
        for (i = 0; i < Count; i++)
        {
            if (!Moves[i])
                continue;
            Displays[i].left += Nearest.left - From.left;
            Displays[i].right += Nearest.left - From.left;
            Displays[i].top += Nearest.top - From.top;
            Displays[i].bottom += Nearest.top - From.top;
        }
    }
}

/* When a device goes and no other display has a monitor, the present display nearest the origin keeps the desktop */
static __inline VOID
MultiLayoutKeepPresent(const RECTL *Displays, ULONG Count, const BOOL *Removed, BOOL *Leaving)
{
    ULONG i, Keep = Count;
    BOOL bRemoved = FALSE;

    for (i = 0; i < Count; i++)
    {
        if (!Leaving[i])
            return;
        if (Removed[i])
            bRemoved = TRUE;
        else if (Keep == Count || MultiLayoutDistance(&Displays[i]) < MultiLayoutDistance(&Displays[Keep]))
            Keep = i;
    }
    if (bRemoved && Keep != Count)
        Leaving[Keep] = FALSE;
}

/* Displays whose monitor went away leave the desktop; the others keep or get a valid layout. Returns how many stay. */
static __inline ULONG
MultiLayoutWithout(RECTL *Displays, ULONG Count, const BOOL *Leaving)
{
    RECTL Remaining[MULTI_LAYOUT_MAX_DISPLAYS];
    ULONG Index[MULTI_LAYOUT_MAX_DISPLAYS];
    ULONG i, Stay = 0;

    if (Count > MULTI_LAYOUT_MAX_DISPLAYS)
        return Count;
    for (i = 0; i < Count; i++)
    {
        if (Leaving[i])
            continue;
        Index[Stay] = i;
        Remaining[Stay++] = Displays[i];
    }
    if (Stay == 0 || Stay == Count)
        return Stay;
    MultiLayoutToOrigin(Remaining, Stay);
    if (Stay > 1 && !MultiLayoutValid(Remaining, Stay))
        MultiLayoutClose(Remaining, Stay);
    for (i = 0; i < Stay; i++)
        Displays[Index[i]] = Remaining[i];
    return Stay;
}
