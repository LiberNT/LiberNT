/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Layout rules for windows as small as a 640x480 screen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define TM_FRAME_MIN_WIDTH   640
#define TM_FRAME_MIN_HEIGHT  400

static inline int TmFrameSize(int wanted, int available)
{
    return (available > 0 && wanted > available) ? available : wanted;
}

static inline int TmRailItemPitch(int available, int count, int pitch)
{
    int fitted = count > 0 ? available / count : pitch;
    if (fitted > pitch) fitted = pitch;
    return fitted < 1 ? 1 : fitted;
}

static inline void TmRailItemSpan(int index, int count, int top, int bottom, int pitch, int gap,
                                  int *itemTop, int *itemBottom)
{
    int fitted = TmRailItemPitch(bottom - top, count, pitch);
    if (gap > fitted / 8) gap = fitted / 8;
    *itemTop = top + index * fitted;
    *itemBottom = *itemTop + fitted - gap;
}

static inline int TmRailGlyphHalf(int itemHeight, int half)
{
    return itemHeight / 2 < half ? itemHeight / 2 : half;
}

static inline int TmScrollRange(int content, int viewport)
{
    return content > viewport ? content - viewport : 0;
}

static inline int TmClampScroll(int scroll, int content, int viewport)
{
    int range = TmScrollRange(content, viewport);
    if (scroll > range) scroll = range;
    return scroll < 0 ? 0 : scroll;
}

static inline int TmStatsHeight(int left, int right, int gap, int stacked)
{
    if (stacked)
        return left + gap + right;
    return left > right ? left : right;
}

static inline int TmCardRows(int rows, int available, int fixed, int cardHeight, int gap)
{
    int fit = (available - fixed + gap) / (cardHeight + gap);
    if (fit < 1) fit = 1;
    return rows < fit ? rows : fit;
}

static inline int TmFitColumns(const int *widths, const int *minimums, int count,
                               int available, int *fitted)
{
    int i, total = 0, slack = 0, excess, used = 0, reduced = 0;

    for (i = 0; i < count; i++)
    {
        total += widths[i];
        if (widths[i] > minimums[i])
            slack += widths[i] - minimums[i];
    }
    excess = total - available;
    if (excess > slack) excess = slack;
    if (excess < 0) excess = 0;
    for (i = 0; i < count; i++)
    {
        int cut;
        if (widths[i] > minimums[i])
            used += widths[i] - minimums[i];
        cut = slack ? MulDiv(used, excess, slack) - reduced : 0;
        reduced += cut;
        fitted[i] = widths[i] - cut;
    }
    return total - reduced;
}
