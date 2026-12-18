/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bound planar bitmap strips and batches on the RDP bitmap path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

/* Tile starts are four-pixel aligned. Very narrow strips can exhaust the
 * planar encoder's RLE scratch space. Keep short edge tiles at full width. */
static inline void
BitmapStrip(int tileX, int width, int left, int right, int *start, int *span)
{
    int end = (right + 3) / 4 * 4;
    int minimum = width < 16 ? width : 16;

    *start = left / 4 * 4;
    if (end > tileX + width)
        end = tileX + width;
    if (end - *start < minimum)
    {
        end = *start + minimum;
        if (end > tileX + width)
        {
            end = tileX + width;
            *start = end - minimum;
        }
    }
    *span = end - *start;
}

/* The update header takes four bytes. Each compressed rectangle carries
 * 18 bytes of bitmap metadata and up to eight bytes of compression data. */
static inline unsigned int
BitmapBudget(unsigned int limit, unsigned int capacity)
{
    if (limit <= 4)
        return 0;
    return limit - 4 < capacity ? limit - 4 : capacity;
}

static inline int
BitmapFits(unsigned int used, unsigned int count, unsigned int length, unsigned int budget)
{
    return used + length + 26 * (count + 1) <= budget;
}
