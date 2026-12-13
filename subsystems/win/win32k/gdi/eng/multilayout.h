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

/* Duplicated displays share one rect; they count as one display of the layout. */
static __inline BOOL
MultiLayoutTouch(const RECTL *a, const RECTL *b)
{
    return MultiLayoutSame(a, b) ||
           ((a->right == b->left || b->right == a->left) && MultiLayoutOverlap(a->top, a->bottom, b->top, b->bottom) > 0) ||
           ((a->bottom == b->top || b->bottom == a->top) && MultiLayoutOverlap(a->left, a->right, b->left, b->right) > 0);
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
            if (!MultiLayoutSame(&Displays[i], &Displays[j]) &&
                MultiLayoutOverlap(Displays[i].left, Displays[i].right, Displays[j].left, Displays[j].right) > 0 &&
                MultiLayoutOverlap(Displays[i].top, Displays[i].bottom, Displays[j].top, Displays[j].bottom) > 0)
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

/* The primary stays first at the origin; the others keep their left-to-right order in one row beside it. */
static __inline VOID
MultiLayoutRow(RECTL *Displays, ULONG Count)
{
    ULONG Order[MULTI_LAYOUT_MAX_DISPLAYS], Clone[MULTI_LAYOUT_MAX_DISPLAYS];
    ULONG Primary = 0, i, j, Placed = 0;
    LONG Left, Right, Width, Height, Base;

    if (Count == 0 || Count > MULTI_LAYOUT_MAX_DISPLAYS)
        return;
    for (i = 1; i < Count; i++)
    {
        if (MultiLayoutDistance(&Displays[i]) < MultiLayoutDistance(&Displays[Primary]))
            Primary = i;
    }
    for (i = 0; i < Count; i++)
    {
        Order[i] = i;
        for (Clone[i] = 0; !MultiLayoutSame(&Displays[Clone[i]], &Displays[i]); Clone[i]++)
            ;
        if (MultiLayoutSame(&Displays[i], &Displays[Primary]))
            Clone[i] = Primary;
    }
    for (i = 1; i < Count; i++)
    {
        for (j = i; j > 0 && Displays[Order[j - 1]].left > Displays[Order[j]].left; j--)
        {
            ULONG Swap = Order[j];
            Order[j] = Order[j - 1];
            Order[j - 1] = Swap;
        }
    }
    for (i = 0; Order[i] != Primary; i++)
        ;
    Placed = i;
    Base = Displays[Primary].left;
    Width = Displays[Primary].right - Base;
    Height = Displays[Primary].bottom - Displays[Primary].top;
    Displays[Primary].left = 0;
    Displays[Primary].top = 0;
    Displays[Primary].right = Width;
    Displays[Primary].bottom = Height;
    Left = 0;
    for (j = Placed; j-- > 0;)
    {
        RECTL *Display = &Displays[Order[j]];

        if (Clone[Order[j]] != Order[j])
            continue;
        Width = Display->right - Display->left;
        Height = Display->bottom - Display->top;
        Left -= Width;
        Display->left = Left;
        Display->top = 0;
        Display->right = Left + Width;
        Display->bottom = Height;
    }
    Right = Displays[Primary].right;
    for (j = Placed + 1; j < Count; j++)
    {
        RECTL *Display = &Displays[Order[j]];

        if (Clone[Order[j]] != Order[j])
            continue;
        Width = Display->right - Display->left;
        Height = Display->bottom - Display->top;
        Display->left = Right;
        Display->top = 0;
        Display->right = Right + Width;
        Display->bottom = Height;
        Right += Width;
    }
    for (i = 0; i < Count; i++)
        Displays[i] = Displays[Clone[i]];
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
        MultiLayoutRow(Remaining, Stay);
    for (i = 0; i < Stay; i++)
        Displays[Index[i]] = Remaining[i];
    return Stay;
}
