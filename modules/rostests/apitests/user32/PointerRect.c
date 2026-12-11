/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A software pointer draws only on the part of its surface it covers
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include "../../../../subsystems/win/win32k/gdi/eng/pointerrect.h"

typedef struct _POINTER_CASE
{
    PCSTR Name;
    LONG x, y;
    POINTL HotSpot;
    BOOL Covers;
    RECTL Surface;
    POINTL Pointer;
} POINTER_CASE;

START_TEST(PointerRect)
{
    static const POINTER_CASE Cases[] =
    {
        { "inside", 100, 200, { 0, 0 }, TRUE, { 100, 200, 132, 232 }, { 0, 0 } },
        { "hot spot inside", 100, 200, { 10, 4 }, TRUE, { 90, 196, 122, 228 }, { 0, 0 } },
        { "over the right edge", 1270, 10, { 0, 0 }, TRUE, { 1270, 10, 1280, 42 }, { 0, 0 } },
        { "over the bottom edge", 10, 790, { 0, 0 }, TRUE, { 10, 790, 42, 800 }, { 0, 0 } },
        { "over the top left corner", 5, 5, { 10, 10 }, TRUE, { 0, 0, 27, 27 }, { 5, 5 } },
        { "right of the surface", 2000, 400, { 0, 0 }, FALSE },
        { "just right of the surface", 1280, 400, { 0, 0 }, FALSE },
        { "below the surface", 100, 1700, { 0, 0 }, FALSE },
        { "left of the surface", -100, 10, { 0, 0 }, FALSE },
        { "above the surface", 10, -100, { 0, 0 }, FALSE },
        { "hot spot past the corner", 1300, 900, { 16, 16 }, FALSE },
    };
    const SIZEL Surface = { 1280, 800 }, Size = { 32, 32 };
    RECTL Rect;
    POINTL Pointer;
    ULONG Index;
    BOOL Covers;

    for (Index = 0; Index < ARRAYSIZE(Cases); Index++)
    {
        const POINTER_CASE *Case = &Cases[Index];

        memset(&Rect, 0xcc, sizeof(Rect));
        memset(&Pointer, 0xcc, sizeof(Pointer));
        Covers = MousePointerSurfaceRect(Case->x, Case->y, &Case->HotSpot, &Size, &Surface, &Rect, &Pointer);
        ok(Covers == Case->Covers, "%s: a pointer at (%ld,%ld) covers (%ld,%ld)-(%ld,%ld) of a %ldx%ld surface, expected %s\n",
           Case->Name, Case->x, Case->y, Rect.left, Rect.top, Rect.right, Rect.bottom, Surface.cx, Surface.cy,
           Case->Covers ? "a part" : "none");
        if (!Covers)
            continue;
        ok(Rect.left >= 0 && Rect.top >= 0 && Rect.left < Rect.right && Rect.top < Rect.bottom &&
           Rect.right <= Surface.cx && Rect.bottom <= Surface.cy,
           "%s: (%ld,%ld)-(%ld,%ld) is not a part of the %ldx%ld surface\n", Case->Name, Rect.left, Rect.top, Rect.right,
           Rect.bottom, Surface.cx, Surface.cy);
        ok(Pointer.x >= 0 && Pointer.y >= 0 && Pointer.x + Rect.right - Rect.left <= Size.cx &&
           Pointer.y + Rect.bottom - Rect.top <= Size.cy,
           "%s: (%ld,%ld) and the covered part leave the %ldx%ld pointer\n", Case->Name, Pointer.x, Pointer.y, Size.cx, Size.cy);
        if (!Case->Covers)
            continue;
        ok(Rect.left == Case->Surface.left && Rect.top == Case->Surface.top && Rect.right == Case->Surface.right &&
           Rect.bottom == Case->Surface.bottom && Pointer.x == Case->Pointer.x && Pointer.y == Case->Pointer.y,
           "%s: covers (%ld,%ld)-(%ld,%ld) from pointer (%ld,%ld), expected (%ld,%ld)-(%ld,%ld) from (%ld,%ld)\n", Case->Name,
           Rect.left, Rect.top, Rect.right, Rect.bottom, Pointer.x, Pointer.y, Case->Surface.left, Case->Surface.top,
           Case->Surface.right, Case->Surface.bottom, Case->Pointer.x, Case->Pointer.y);
    }
}
