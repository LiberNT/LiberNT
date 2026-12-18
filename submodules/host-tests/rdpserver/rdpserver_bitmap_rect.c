/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check rdpserver.bitmap_rect boundary cases
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "bitmaprect.h"

int main(void)
{
    int x, span;
    BitmapStrip(64, 64, 124, 125, &x, &span);
    if (x != 112 || span != 16)
        return 1;
    BitmapStrip(64, 64, 69, 93, &x, &span);
    if (x != 68 || span != 28)
        return 2;
    for (int width = 1; width <= 64; ++width)
        for (int left = 64; left < 64 + width; ++left)
            for (int right = left + 1; right <= 64 + width; ++right)
            {
                BitmapStrip(64, width, left, right, &x, &span);
                if (x < 64 || x > left || x + span < right || x + span > 64 + width)
                    return 3;
                if (span < (width < 16 ? width : 16))
                    return 4;
            }
    if (BitmapBudget(0, 65536) != 0 || BitmapBudget(4, 65536) != 0 ||
        BitmapBudget(16383, 65536) != 16379 || BitmapBudget(100000, 65536) != 65536)
        return 5;
    if (!BitmapFits(100, 1, 200, 352) || BitmapFits(100, 1, 200, 351) ||
        BitmapFits(0, 0, 16386, 16379))
        return 6;
    return 0;
}
