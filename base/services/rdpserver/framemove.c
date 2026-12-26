/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Moves of desktop areas reported by the remote display
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <assert.h>
#include <string.h>
#include <stdlib.h>
#include "framemove.h"

BOOL FrameMoveClip(FRAME_MOVE *move, LONG width, LONG height)
{
    LONGLONG dx = (LONGLONG)move->SourceLeft - move->Dest.left, dy = (LONGLONG)move->SourceTop - move->Dest.top;
    LONGLONG left = max((LONGLONG)move->Dest.left, max(0, -dx)), top = max((LONGLONG)move->Dest.top, max(0, -dy));
    LONGLONG right = min((LONGLONG)move->Dest.right, min((LONGLONG)width, width - dx));
    LONGLONG bottom = min((LONGLONG)move->Dest.bottom, min((LONGLONG)height, height - dy));
    if (left >= right || top >= bottom || (dx == 0 && dy == 0)) return FALSE;
    move->Dest.left = (LONG)left; move->Dest.top = (LONG)top;
    move->Dest.right = (LONG)right; move->Dest.bottom = (LONG)bottom;
    move->SourceLeft = (LONG)(left + dx); move->SourceTop = (LONG)(top + dy);
    assert(move->SourceLeft >= 0 && move->SourceLeft + (move->Dest.right - move->Dest.left) <= width);
    assert(move->SourceTop >= 0 && move->SourceTop + (move->Dest.bottom - move->Dest.top) <= height);
    return TRUE;
}

/* A missed change falls back to dirty tiles. Skip one tile of border on each side. */
static BOOL MoveChangesInterior(const BYTE *previous, const BYTE *current, UINT32 stride, const RECT *dest)
{
    const LONG margin = 64, rowStep = 16;
    LONG width = dest->right - dest->left, height = dest->bottom - dest->top;
    LONG row;
    size_t bytes;

    if (width < 4 * margin || height < 4 * margin) return TRUE;
    bytes = (size_t)(width - 2 * margin) * 4;
    for (row = dest->top + margin; row < dest->bottom - margin; row += rowStep)
    {
        size_t offset = (size_t)row * stride + (size_t)(dest->left + margin) * 4;
        if (memcmp(previous + offset, current + offset, bytes) != 0) return TRUE;
    }
    return FALSE;
}

BOOL FrameMoveMatches(const BYTE *previous, const BYTE *current, UINT32 stride, const FRAME_MOVE *move)
{
    LONG row, height = move->Dest.bottom - move->Dest.top, matching = 0;
    size_t bytes = (size_t)(move->Dest.right - move->Dest.left) * 4;
    if (!MoveChangesInterior(previous, current, stride, &move->Dest)) return FALSE;
    for (row = 0; row < height; ++row)
        if (!memcmp(previous + (size_t)(move->SourceTop + row) * stride + (size_t)move->SourceLeft * 4,
                    current + (size_t)(move->Dest.top + row) * stride + (size_t)move->Dest.left * 4, bytes))
            ++matching;
    return matching * 2 >= height;
}

void FrameMoveApply(BYTE *pixels, UINT32 stride, const FRAME_MOVE *move)
{
    LONG row, height = move->Dest.bottom - move->Dest.top;
    size_t bytes = (size_t)(move->Dest.right - move->Dest.left) * 4;
    BOOL down = move->Dest.top > move->SourceTop;
    for (row = 0; row < height; ++row)
    {
        LONG index = down ? height - 1 - row : row;
        memmove(pixels + (size_t)(move->Dest.top + index) * stride + (size_t)move->Dest.left * 4,
                pixels + (size_t)(move->SourceTop + index) * stride + (size_t)move->SourceLeft * 4, bytes);
    }
}

typedef struct ROW_HASH
{
    UINT64 Hash;
    LONG Row;
} ROW_HASH;

static int CompareRows(const void *a, const void *b)
{
    const ROW_HASH *x = a, *y = b;
    if (x->Hash != y->Hash) return x->Hash < y->Hash ? -1 : 1;
    return x->Row < y->Row ? -1 : x->Row > y->Row;
}

/* A row of one colour matches every row of that colour, so it says nothing about where content went */
static BOOL HashRow(const BYTE *row, LONG width, UINT64 *hash)
{
    const UINT32 *pixels = (const UINT32 *)row;
    UINT64 value = 1469598103934665603ULL;
    LONG x;
    BOOL plain = TRUE;
    for (x = 0; x < width; ++x)
    {
        value = (value ^ pixels[x]) * 1099511628211ULL;
        plain = plain && pixels[x] == pixels[0];
    }
    *hash = value;
    return !plain;
}

/* Window edges and the desktop around the scrolled content stay put, and their pixels differ from row to row */
static BOOL ChangedBounds(const BYTE *previous, const BYTE *current, UINT32 stride, const RECT *rect, RECT *changed)
{
    LONG y;
    SetRectEmpty(changed);
    for (y = rect->top; y < rect->bottom; ++y)
    {
        const UINT32 *before = (const UINT32 *)(previous + (size_t)y * stride), *after = (const UINT32 *)(current + (size_t)y * stride);
        LONG left = rect->left, right = rect->right;
        while (left < right && before[left] == after[left]) ++left;
        if (left == right) continue;
        while (before[right - 1] == after[right - 1]) --right;
        if (IsRectEmpty(changed)) SetRect(changed, left, y, right, y + 1);
        else
        {
            changed->left = min(changed->left, left);
            changed->right = max(changed->right, right);
            changed->bottom = y + 1;
        }
    }
    return !IsRectEmpty(changed);
}

BOOL FrameMoveFindScroll(const BYTE *previous, const BYTE *current, UINT32 stride, const RECT *dirty, FRAME_MOVE *move)
{
    LONG width, height, row, best = 0, dy;
    RECT bounds, *rect = &bounds;
    ROW_HASH *before;
    UINT32 *votes, count = 0, top = 0;
    UINT64 hash;
    if (!ChangedBounds(previous, current, stride, dirty, &bounds)) return FALSE;
    width = rect->right - rect->left;
    height = rect->bottom - rect->top;
    if (width < FRAME_SCROLL_MIN_WIDTH || height < FRAME_SCROLL_MIN_HEIGHT) return FALSE;
    before = malloc((size_t)height * sizeof(*before));
    votes = calloc((size_t)height * 2, sizeof(*votes));
    if (!before || !votes)
    {
        free(before);
        free(votes);
        return FALSE;
    }
    for (row = 0; row < height; ++row)
        if (HashRow(previous + (size_t)(rect->top + row) * stride + (size_t)rect->left * 4, width, &hash))
        {
            before[count].Hash = hash;
            before[count++].Row = row;
        }
    qsort(before, count, sizeof(*before), CompareRows);
    for (row = 0; count && row < height; ++row)
    {
        UINT32 low = 0, high = count, seen;
        if (!HashRow(current + (size_t)(rect->top + row) * stride + (size_t)rect->left * 4, width, &hash)) continue;
        while (low < high)
        {
            UINT32 middle = (low + high) / 2;
            if (before[middle].Hash < hash) low = middle + 1; else high = middle;
        }
        for (seen = 0; low < count && before[low].Hash == hash && seen < FRAME_SCROLL_MATCHES; ++low, ++seen)
        {
            dy = before[low].Row - row;
            if (dy) ++votes[dy + height];
        }
    }
    for (dy = 1 - height; dy < height; ++dy)
        if (votes[dy + height] > top)
        {
            top = votes[dy + height];
            best = dy;
        }
    free(before);
    free(votes);
    if (top < FRAME_SCROLL_MIN_ROWS) return FALSE;
    move->Dest.left = rect->left;
    move->Dest.right = rect->right;
    move->Dest.top = rect->top + max(0, -best);
    move->Dest.bottom = rect->bottom - max(0, best);
    move->SourceLeft = rect->left;
    move->SourceTop = move->Dest.top + best;
    assert(move->Dest.top < move->Dest.bottom && move->SourceTop >= rect->top &&
           move->SourceTop + (move->Dest.bottom - move->Dest.top) <= rect->bottom);
    return TRUE;
}
