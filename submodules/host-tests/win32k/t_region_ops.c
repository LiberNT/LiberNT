/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Region operations cover exactly the pixels of their operands, in the canonical banded form
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/region.c"
#include <hostrt.h>
#include <stdio.h>

#define GRID 24

typedef UCHAR BITMAP_GRID[GRID][GRID];

static ULONG Seed = 0x2468ACE1;
static ULONG DeletedType = MAXULONG;

BOOLEAN NTAPI W32kDeleteGdiHandle(HANDLE Handle, W32K_GDI_TYPE Type)
{
    (VOID)Handle;
    DeletedType = (ULONG)Type;
    return TRUE;
}

static ULONG Next(ULONG Range)
{
    Seed = Seed * 1103515245 + 12345;
    return (Seed >> 8) % Range;
}

static VOID Paint(const W32K_RGN *Rgn, BITMAP_GRID Grid)
{
    const RECT *Rects = W32kRgnRects(Rgn);
    ULONG Index;
    LONG X, Y;

    RtlZeroMemory(Grid, sizeof(BITMAP_GRID));
    for (Index = 0; Index < Rgn->Count; Index++)
    {
        for (Y = Rects[Index].top; Y < Rects[Index].bottom; Y++)
            for (X = Rects[Index].left; X < Rects[Index].right; X++)
            {
                HOST_CHECK_MSG(X >= 0 && X < GRID && Y >= 0 && Y < GRID, "pixel %ld,%ld outside the grid", (long)X,
                               (long)Y);
                if (X >= 0 && X < GRID && Y >= 0 && Y < GRID)
                {
                    HOST_CHECK_MSG(!Grid[Y][X], "pixel %ld,%ld is covered by two rectangles", (long)X, (long)Y);
                    Grid[Y][X] = 1;
                }
            }
    }
}

/* The banded form is the only one Windows reports: bands change only where a row changes, intervals are maximal */
static VOID CheckCanonical(const W32K_RGN *Rgn, const char *What)
{
    const RECT *Rects = W32kRgnRects(Rgn);
    RECT Extents = { 0, 0, 0, 0 };
    ULONG Index, Start, End, PrevStart = 0, PrevEnd = 0, K;
    BOOLEAN HavePrev = FALSE;

    for (Index = 0; Index < Rgn->Count; Index++)
    {
        HOST_CHECK_MSG(Rects[Index].left < Rects[Index].right && Rects[Index].top < Rects[Index].bottom,
                       "%s: rectangle %u is empty", What, (unsigned)Index);
        if (Index == 0)
            Extents = Rects[0];
        if (Rects[Index].left < Extents.left)
            Extents.left = Rects[Index].left;
        if (Rects[Index].right > Extents.right)
            Extents.right = Rects[Index].right;
        Extents.bottom = Rects[Index].bottom;
    }
    HOST_CHECK_MSG(RtlEqualMemory(&Extents, &Rgn->Extents, sizeof(RECT)), "%s: extents are not the bounds", What);

    for (Start = 0; Start < Rgn->Count; Start = End)
    {
        for (End = Start + 1; End < Rgn->Count && Rects[End].top == Rects[Start].top; End++)
        {
            HOST_CHECK_MSG(Rects[End].bottom == Rects[Start].bottom, "%s: a band has two bottoms", What);
            HOST_CHECK_MSG(Rects[End].left > Rects[End - 1].right, "%s: two rectangles of a band touch or overlap",
                           What);
        }
        if (HavePrev)
        {
            HOST_CHECK_MSG(Rects[Start].top >= Rects[PrevStart].bottom, "%s: bands overlap", What);
            if (Rects[Start].top == Rects[PrevStart].bottom && End - Start == PrevEnd - PrevStart)
            {
                for (K = 0; K < End - Start; K++)
                {
                    if (Rects[Start + K].left != Rects[PrevStart + K].left ||
                        Rects[Start + K].right != Rects[PrevStart + K].right)
                        break;
                }
                HOST_CHECK_MSG(K != End - Start, "%s: two touching bands have the same intervals", What);
            }
        }
        HavePrev = TRUE;
        PrevStart = Start;
        PrevEnd = End;
    }
}

static VOID RandomRegion(PW32K_RGN Rgn, BITMAP_GRID Grid)
{
    RECT Rects[6];
    ULONG Count = 1 + Next(RTL_NUMBER_OF(Rects));
    ULONG Index;
    LONG X, Y;

    RtlZeroMemory(Grid, sizeof(BITMAP_GRID));
    for (Index = 0; Index < Count; Index++)
    {
        Rects[Index].left = (LONG)Next(GRID);
        Rects[Index].top = (LONG)Next(GRID);
        Rects[Index].right = Rects[Index].left + (LONG)Next(GRID - Rects[Index].left + 1);
        Rects[Index].bottom = Rects[Index].top + (LONG)Next(GRID - Rects[Index].top + 1);
        for (Y = Rects[Index].top; Y < Rects[Index].bottom; Y++)
            for (X = Rects[Index].left; X < Rects[Index].right; X++)
                Grid[Y][X] = 1;
    }
    HOST_CHECK(W32kRgnSetRects(Rgn, Rects, Count));
}

static BOOLEAN Keep(INT Mode, UCHAR A, UCHAR B)
{
    switch (Mode)
    {
    case RGN_AND: return A && B;
    case RGN_OR: return A || B;
    case RGN_XOR: return A != B;
    default: return A && !B;
    }
}

static VOID CheckSame(const W32K_RGN *Rgn, BITMAP_GRID Expected, const char *What)
{
    BITMAP_GRID Got;
    LONG X, Y;
    ULONG Wrong = 0;

    Paint(Rgn, Got);
    CheckCanonical(Rgn, What);
    for (Y = 0; Y < GRID; Y++)
        for (X = 0; X < GRID; X++)
        {
            if (Got[Y][X] != Expected[Y][X])
                Wrong++;
            if (W32kRgnPtIn(Rgn, X, Y) != (Expected[Y][X] != 0))
                Wrong++;
        }
    HOST_CHECK_MSG(Wrong == 0, "%s: %u pixels differ from the oracle", What, (unsigned)Wrong);
}

static VOID TestCombine(VOID)
{
    static const INT Modes[] = { RGN_AND, RGN_OR, RGN_XOR, RGN_DIFF };
    BITMAP_GRID GridA, GridB, Expected;
    W32K_RGN A, B, D;
    ULONG Round, M;
    LONG X, Y;
    char What[64];

    W32kRgnInitialize(&A);
    W32kRgnInitialize(&B);
    W32kRgnInitialize(&D);
    for (Round = 0; Round < 300; Round++)
    {
        RandomRegion(&A, GridA);
        RandomRegion(&B, GridB);
        snprintf(What, sizeof(What), "round %u union of rectangles", (unsigned)Round);
        CheckSame(&A, GridA, What);
        for (M = 0; M < RTL_NUMBER_OF(Modes); M++)
        {
            for (Y = 0; Y < GRID; Y++)
                for (X = 0; X < GRID; X++)
                    Expected[Y][X] = Keep(Modes[M], GridA[Y][X], GridB[Y][X]);
            HOST_CHECK(W32kRgnCombine(&D, &A, &B, Modes[M]));
            snprintf(What, sizeof(What), "round %u mode %d", (unsigned)Round, Modes[M]);
            CheckSame(&D, Expected, What);
        }

        /* The destination may be one of the sources */
        for (Y = 0; Y < GRID; Y++)
            for (X = 0; X < GRID; X++)
                Expected[Y][X] = GridA[Y][X] != GridB[Y][X];
        HOST_CHECK(W32kRgnCombine(&A, &A, &B, RGN_XOR));
        snprintf(What, sizeof(What), "round %u xor into the first source", (unsigned)Round);
        CheckSame(&A, Expected, What);
        HOST_CHECK(W32kRgnCombine(&B, &A, &B, RGN_COPY));
        HOST_CHECK(W32kRgnEqual(&A, &B));
    }
    W32kRgnFree(&A);
    W32kRgnFree(&B);
    W32kRgnFree(&D);
}

static VOID TestSetRect(VOID)
{
    W32K_RGN Rgn;
    RECT Rect;

    W32kRgnInitialize(&Rgn);
    W32kRgnSetRect(&Rgn, 10, 20, 2, 4);
    HOST_CHECK(Rgn.Count == 1 && W32kRgnComplexity(&Rgn) == SIMPLEREGION);
    HOST_CHECK(Rgn.Extents.left == 2 && Rgn.Extents.top == 4 && Rgn.Extents.right == 10 && Rgn.Extents.bottom == 20);
    W32kRgnSetRect(&Rgn, 5, 5, 5, 9);
    HOST_CHECK_MSG(Rgn.Count == 0 && W32kRgnComplexity(&Rgn) == NULLREGION, "a zero-width rectangle is not empty");
    HOST_CHECK(Rgn.Extents.left == 0 && Rgn.Extents.right == 0 && Rgn.Extents.top == 0 && Rgn.Extents.bottom == 0);

    W32kRgnSetRect(&Rgn, 0, 0, 10, 10);
    W32kRgnOffset(&Rgn, -3, 7);
    HOST_CHECK(Rgn.Extents.left == -3 && Rgn.Extents.top == 7 && Rgn.Extents.right == 7 && Rgn.Extents.bottom == 17);
    HOST_CHECK(W32kRgnPtIn(&Rgn, -3, 7) && !W32kRgnPtIn(&Rgn, 7, 7) && !W32kRgnPtIn(&Rgn, -3, 17));

    /* RectInRegion orders the rectangle and tests the open interiors */
    Rect.left = 8;
    Rect.top = 20;
    Rect.right = 6;
    Rect.bottom = 10;
    HOST_CHECK(W32kRgnRectIn(&Rgn, &Rect));
    Rect.left = 7;
    Rect.top = 7;
    Rect.right = 9;
    Rect.bottom = 9;
    HOST_CHECK(!W32kRgnRectIn(&Rgn, &Rect));
    W32kRgnFree(&Rgn);
}

static VOID TestLimits(VOID)
{
    W32K_RGN_BUILDER Builder;

    RtlZeroMemory(&Builder, sizeof(Builder));
    Builder.Count = W32K_RGN_MAX_RECTS - 1;
    HOST_CHECK_MSG(!W32kBuilderReserve(&Builder, 2) && Builder.Failed,
                   "a rectangle count past the limit is accepted");
    HOST_CHECK_MSG((ULONGLONG)W32K_RGN_MAX_RECTS * sizeof(RECT) + FIELD_OFFSET(RGNDATA, Buffer) <= MAXULONG,
                   "the region data of the largest region does not fit 32 bits");
}

static VOID TestRoundRect(VOID)
{
    W32K_RGN_BUILDER Builder;
    LONG Insets[6];
    ULONG Index;

    W32kEllipseInsets(10, 10, RTL_NUMBER_OF(Insets), Insets);
    HOST_CHECK_MSG(Insets[0] > Insets[4], "the top row of a circle is not narrower than its middle");
    for (Index = 1; Index <= 5; Index++)
        HOST_CHECK_MSG(Insets[Index] <= Insets[Index - 1], "ellipse rows widen and narrow again");
    HOST_CHECK_MSG(Insets[5] == 0, "the middle row of a circle does not reach its box");

    RtlZeroMemory(&Builder, sizeof(Builder));
    W32kBuilderAbandon(&Builder);
}

static VOID TestDeleteInvalidType(VOID)
{
    static const ULONG Types[] = { 0x00, 0x02, 0x03, 0x06, 0x0F, 0x7F };
    ULONG Index;
    BOOL Result;

    for (Index = 0; Index < RTL_NUMBER_OF(Types); Index++)
    {
        DeletedType = MAXULONG;
        Result = NtGdiDeleteObjectApp((HANDLE)(ULONG_PTR)((Types[Index] << 16) | 0x0123));
        HOST_CHECK_MSG(!Result, "type 0x%lx: deleting a handle of no GDI type succeeds", (unsigned long)Types[Index]);
        HOST_CHECK_MSG(DeletedType == MAXULONG, "type 0x%lx: a handle of no GDI type reaches the handle table",
                       (unsigned long)Types[Index]);
    }

    DeletedType = MAXULONG;
    Result = NtGdiDeleteObjectApp((HANDLE)(ULONG_PTR)((W32kGdiTypeBrush << 16) | 0x0123));
    HOST_CHECK_MSG(Result && DeletedType == W32kGdiTypeBrush, "a brush handle is not deleted as a brush");
}

/* An edge that does not start at column 0 keeps its column through every row */
static VOID TestPolygon(VOID)
{
    static const POINT Square[4] = { { 2, 0 }, { 12, 0 }, { 12, 10 }, { 2, 10 } };
    static const POINT Slanted[4] = { { 0, 0 }, { 10, 5 }, { 10, 15 }, { 0, 10 } };
    static const ULONG Counts[1] = { 4 };
    static const RECT SquareBox = { 2, 0, 12, 10 };
    static const RECT SlantedBox = { 0, 1, 10, 15 };
    W32K_RGN Rgn;

    W32kRgnInitialize(&Rgn);
    HOST_CHECK(W32kRgnSetPolyPolygon(&Rgn, Counts, 1, Square, 4, WINDING));
    HOST_CHECK_MSG(W32kRgnComplexity(&Rgn) == SIMPLEREGION && RtlEqualMemory(&Rgn.Extents, &SquareBox, sizeof(RECT)),
                   "square polygon: %lu rectangles, box %ld,%ld,%ld,%ld", (unsigned long)Rgn.Count,
                   (long)Rgn.Extents.left, (long)Rgn.Extents.top, (long)Rgn.Extents.right, (long)Rgn.Extents.bottom);
    HOST_CHECK(W32kRgnSetPolyPolygon(&Rgn, Counts, 1, Slanted, 4, ALTERNATE));
    HOST_CHECK_MSG(W32kRgnComplexity(&Rgn) == COMPLEXREGION && RtlEqualMemory(&Rgn.Extents, &SlantedBox, sizeof(RECT)),
                   "slanted polygon: %lu rectangles, box %ld,%ld,%ld,%ld", (unsigned long)Rgn.Count,
                   (long)Rgn.Extents.left, (long)Rgn.Extents.top, (long)Rgn.Extents.right, (long)Rgn.Extents.bottom);
    CheckCanonical(&Rgn, "slanted polygon");
    W32kRgnFree(&Rgn);
}

static VOID CheckTransformed(const XFORM *Xform, const RECT *Expected, INT Complexity, const char *What)
{
    static const RECT Source = { 0, 0, 10, 10 };
    W32K_RGN Rgn;
    NTSTATUS Status;

    W32kRgnInitialize(&Rgn);
    Status = W32kRgnSetTransformedRects(&Rgn, Xform, &Source, 1);
    HOST_CHECK_MSG(NT_SUCCESS(Status), "%s: status 0x%lx", What, (unsigned long)Status);
    HOST_CHECK_MSG(W32kRgnComplexity(&Rgn) == Complexity, "%s: complexity %d, %lu rectangles", What,
                   W32kRgnComplexity(&Rgn), (unsigned long)Rgn.Count);
    HOST_CHECK_MSG(RtlEqualMemory(&Rgn.Extents, Expected, sizeof(RECT)), "%s: box %ld,%ld,%ld,%ld", What,
                   (long)Rgn.Extents.left, (long)Rgn.Extents.top, (long)Rgn.Extents.right, (long)Rgn.Extents.bottom);
    CheckCanonical(&Rgn, What);
    W32kRgnFree(&Rgn);
}

/* The region data of ExtCreateRegion goes through its transform corner by corner */
static VOID TestTransformedRects(VOID)
{
    static const XFORM Identity = { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
    static const XFORM Offset = { 1.0f, 0.0f, 0.0f, 1.0f, 10.0f, 10.0f };
    static const XFORM Scale = { 2.5f, 0.0f, 0.0f, 1.5f, 20.0f, 40.0f };
    static const XFORM Shear = { 1.0f, 10.0f, 0.0f, 1.0f, 0.0f, 0.0f };
    static const XFORM Rotate = { 0.0380f, 0.99928f, -0.99928f, 0.0380f, 10.0f, 10.0f };
    static const RECT IdentityBox = { 0, 0, 10, 10 };
    static const RECT OffsetBox = { 10, 10, 20, 20 };
    static const RECT ScaleBox = { 20, 40, 45, 55 };
    static const RECT ShearBox = { 0, 1, 10, 101 };
    static const RECT RotateBox = { 0, 10, 10, 20 };

    CheckTransformed(&Identity, &IdentityBox, SIMPLEREGION, "identity");
    CheckTransformed(&Offset, &OffsetBox, SIMPLEREGION, "offset");
    CheckTransformed(&Scale, &ScaleBox, SIMPLEREGION, "scale and offset");
    CheckTransformed(&Shear, &ShearBox, COMPLEXREGION, "shear");
    CheckTransformed(&Rotate, &RotateBox, SIMPLEREGION, "rotation");
}

static VOID TestMirror(VOID)
{
    BITMAP_GRID Grid, Expected;
    W32K_RGN Rgn;
    ULONG Round;
    LONG X, Y;

    for (Round = 0; Round < 200; Round++)
    {
        W32kRgnInitialize(&Rgn);
        RandomRegion(&Rgn, Grid);
        for (Y = 0; Y < GRID; Y++)
            for (X = 0; X < GRID; X++)
                Expected[Y][X] = Grid[Y][GRID - 1 - X];
        W32kRgnMirror(&Rgn, GRID);
        CheckCanonical(&Rgn, "mirror");
        CheckSame(&Rgn, Expected, "mirror");
        W32kRgnFree(&Rgn);
    }
}

int main(void)
{
    TestDeleteInvalidType();
    TestMirror();
    TestPolygon();
    TestTransformedRects();
    TestSetRect();
    TestCombine();
    TestLimits();
    TestRoundRect();
    return HOST_CHECK_DONE();
}
