/*
 * PROJECT:     LiberNT Task Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Layout rules for windows as small as a 640x480 screen
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define TM_FRAME_MIN_WIDTH   640
#define TM_FRAME_MIN_HEIGHT  400
#define TM_PAGE_MIN_WIDTH    240

static inline int TmFrameSize(int wanted, int available)
{
    return (available > 0 && wanted > available) ? available : wanted;
}

static inline void TmFitSpan(LONG *start, LONG *end, int minimum, int low, int high)
{
    int size = *end - *start;
    if (size < minimum) size = minimum;
    if (size > high - low) size = high - low;
    if (*start > high - size) *start = high - size;
    if (*start < low) *start = low;
    *end = *start + size;
}

/* Index -1 is the menu button and index count is Settings, pinned to the bottom */
static inline void TmRailItemSpan(int index, int count, int height, int dpi, int *top, int *bottom)
{
    int pages = MulDiv(46, dpi, 96), pitch = MulDiv(40, dpi, 96), gap = MulDiv(4, dpi, 96);
    int settings = height - MulDiv(8, dpi, 96) - MulDiv(36, dpi, 96);
    int fitted = (settings - pages) / count;

    if (fitted < MulDiv(28, dpi, 96))
    {
        fitted = height / (count + 2);
        *top = (index + 1) * fitted;
    }
    else
    {
        if (fitted > pitch) fitted = pitch;
        *top = pages + index * fitted;
        if (index < 0 || index == count)
        {
            fitted = pitch;
            *top = index < 0 ? gap : settings;
        }
    }
    if (gap > fitted / 8) gap = fitted / 8;
    *bottom = *top + fitted - gap;
}

static inline int TmRailWidth(int expanded, int width, int dpi)
{
    int rail = MulDiv(width < MulDiv(704, dpi, 96) ? 170 : 210, dpi, 96);

    if (!expanded || width - rail < MulDiv(TM_PAGE_MIN_WIDTH, dpi, 96))
        return MulDiv(48, dpi, 96);
    return rail;
}

static inline void TmHeaderSpan(int expanded, int width, int dpi, LONG *left, LONG *right)
{
    *left = TmRailWidth(expanded, width, dpi);
    *right = width;
}

static inline void TmPageSpan(int expanded, int width, int dpi, LONG *left, LONG *right)
{
    *left = TmRailWidth(expanded, width, dpi);
    *right = width - MulDiv(4, dpi, 96);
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
