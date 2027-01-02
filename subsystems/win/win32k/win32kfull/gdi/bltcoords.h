/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private declarations of the source and destination rectangles of a blit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "draw.h"

typedef struct _W32K_BLT_COORDS
{
    INT x;
    INT y;
    INT width;
    INT height;
    RECT visrect;
} W32K_BLT_COORDS, *PW32K_BLT_COORDS;

void W32kBltBoundingRect(RECT *rect, int x, int y, int width, int height);
BOOL W32kBltIntersectVisRectangles(W32K_BLT_COORDS *dst, W32K_BLT_COORDS *src);
BOOL W32kBltDibSource(W32K_BLT_COORDS *dst, W32K_BLT_COORDS *src, const BITMAPINFOHEADER *info, DWORD rop, INT *lines);
