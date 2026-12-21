/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test how the RDP console server checks and applies moves of desktop areas
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include "framemove.h"

#define WIDTH  97
#define HEIGHT 61
#define STRIDE (WIDTH * 4 + 12)

static BYTE Pixels[STRIDE * HEIGHT];
static BYTE Expected[STRIDE * HEIGHT];
static BYTE Original[STRIDE * HEIGHT];

static void Fill(BYTE *pixels)
{
    UINT32 x, y;
    for (y = 0; y < HEIGHT; ++y)
        for (x = 0; x < WIDTH; ++x)
            *(UINT32 *)(pixels + y * STRIDE + x * 4) = 0xFF000000u | (y << 12) | (x << 2) | ((x * y) & 3);
}

static FRAME_MOVE Move(LONG sourceLeft, LONG sourceTop, LONG left, LONG top, LONG right, LONG bottom)
{
    FRAME_MOVE move;
    move.SourceLeft = sourceLeft;
    move.SourceTop = sourceTop;
    SetRect(&move.Dest, left, top, right, bottom);
    return move;
}

static void TestClip(FRAME_MOVE move, BOOL kept, LONG sourceLeft, LONG sourceTop, LONG left, LONG top, LONG right,
                     LONG bottom, const char *name)
{
    BOOL result = FrameMoveClip(&move, WIDTH, HEIGHT);
    ok(result == kept, "%s: clip returned %d\n", name, result);
    if (!result || !kept) return;
    ok(move.SourceLeft == sourceLeft && move.SourceTop == sourceTop && move.Dest.left == left &&
       move.Dest.top == top && move.Dest.right == right && move.Dest.bottom == bottom,
       "%s: (%ld,%ld) to (%ld,%ld)-(%ld,%ld)\n", name, move.SourceLeft, move.SourceTop, move.Dest.left,
       move.Dest.top, move.Dest.right, move.Dest.bottom);
}

static void TestApply(LONG dx, LONG dy, const char *name)
{
    FRAME_MOVE move = Move(20, 15, 20 + dx, 15 + dy, 20 + dx + 50, 15 + dy + 30);
    LONG x, y;
    Fill(Original);
    memcpy(Pixels, Original, sizeof(Pixels));
    memcpy(Expected, Original, sizeof(Expected));
    for (y = 0; y < 30; ++y)
        for (x = 0; x < 50; ++x)
            *(UINT32 *)(Expected + (15 + dy + y) * STRIDE + (20 + dx + x) * 4) =
                *(const UINT32 *)(Original + (15 + y) * STRIDE + (20 + x) * 4);
    ok(FrameMoveMatches(Original, Expected, STRIDE, &move), "%s: the moved frame does not match\n", name);
    FrameMoveApply(Pixels, STRIDE, &move);
    ok(!memcmp(Pixels, Expected, sizeof(Pixels)), "%s: the moved pixels differ\n", name);
    ok(!FrameMoveMatches(Original, Original, STRIDE, &move), "%s: an unmoved frame matches\n", name);
}

/* The content of a rectangle moves by dy rows; the rows it uncovers are repainted */
static void TestScroll(LONG dy, BOOL blankRows, BOOL framed, const char *name)
{
    RECT dirty = {5, 4, 90, 58}, content = dirty;
    FRAME_MOVE move;
    LONG row, x, height, slack = blankRows ? 1 : 0;
    BOOL found;

    if (framed)
        SetRect(&content, 12, 6, 84, 56);
    height = content.bottom - content.top;
    Fill(Original);
    if (blankRows)
        for (row = content.top; row < content.bottom; row += 3)
            for (x = content.left; x < content.right; ++x)
                *(UINT32 *)(Original + row * STRIDE + x * 4) = 0xFF102030u;
    memcpy(Expected, Original, sizeof(Expected));
    for (row = 0; row < height; ++row)
    {
        LONG source = row + dy;
        if (source >= 0 && source < height)
            memcpy(Expected + (content.top + row) * STRIDE + content.left * 4,
                   Original + (content.top + source) * STRIDE + content.left * 4, (content.right - content.left) * 4);
        else
            memset(Expected + (content.top + row) * STRIDE + content.left * 4, 0x55 + (int)row,
                   (content.right - content.left) * 4);
    }
    found = FrameMoveFindScroll(Original, Expected, STRIDE, &dirty, &move);
    ok(found, "%s: no scroll was found\n", name);
    if (!found)
        return;
    ok(move.SourceLeft == move.Dest.left && move.Dest.left == content.left && move.Dest.right == content.right,
       "%s: columns %ld-%ld from %ld\n", name, move.Dest.left, move.Dest.right, move.SourceLeft);
    ok(move.SourceTop - move.Dest.top == dy, "%s: moved by %ld rows, not %ld\n", name, move.SourceTop - move.Dest.top, dy);
    ok(move.Dest.top >= content.top + max(0, -dy) && move.Dest.top <= content.top + max(0, -dy) + slack &&
       move.Dest.bottom <= content.bottom - max(0, dy) && move.Dest.bottom >= content.bottom - max(0, dy) - slack,
       "%s: rows %ld-%ld\n", name, move.Dest.top, move.Dest.bottom);
    ok(FrameMoveMatches(Original, Expected, STRIDE, &move), "%s: the found move does not match\n", name);
}

static void TestMoveInterior(void)
{
    static UINT32 previous[264][272], current[264][272];
    FRAME_MOVE move = Move(0, 0, 8, 4, 264, 260);
    const BYTE *before = (const BYTE *)previous, *after = (const BYTE *)current;
    UINT32 stride = sizeof(previous[0]);

    memset(previous, 0, sizeof(previous));
    memset(current, 0, sizeof(current));
    ok(!FrameMoveMatches(before, after, stride, &move), "copied a flat interior\n");
    current[4][8] = 1;
    current[69][80] = 2;
    ok(!FrameMoveMatches(before, after, stride, &move), "copied for an edge and an unsampled row\n");

    previous[64][64] = current[68][72] = 3;
    ok(FrameMoveMatches(before, after, stride, &move), "missed the first interior sample\n");
    previous[64][64] = current[68][72] = 0;
    previous[176][191] = current[180][199] = 4;
    ok(FrameMoveMatches(before, after, stride, &move), "missed the last interior sample\n");

    memset(previous, 0, sizeof(previous));
    memset(current, 0, sizeof(current));
    move.Dest.right--;
    ok(FrameMoveMatches(before, after, stride, &move), "filtered a narrow move\n");
    move.Dest.right++;
    move.Dest.bottom--;
    ok(FrameMoveMatches(before, after, stride, &move), "filtered a short move\n");
    move.Dest.bottom++;
    memset(current, 0xff, sizeof(current));
    ok(!FrameMoveMatches(before, after, stride, &move), "accepted a repaint as a move\n");
}

START_TEST(FrameMove)
{
    FRAME_MOVE move;
    LONG row;

    TestClip(Move(10, 10, 20, 30, 40, 50), TRUE, 10, 10, 20, 30, 40, 50, "inside");
    TestClip(Move(-5, 10, 5, 10, 25, 20), TRUE, 0, 10, 10, 10, 25, 20, "source left of the frame");
    TestClip(Move(80, 0, 90, 5, 120, 15), TRUE, 80, 0, 90, 5, 97, 15, "destination right of the frame");
    TestClip(Move(60, 50, 0, 0, 40, 30), TRUE, 60, 50, 0, 0, 37, 11, "source past the right and bottom");
    TestClip(Move(0, 0, -10, -20, 30, 30), TRUE, 10, 20, 0, 0, 30, 30, "destination above and left of the frame");
    TestClip(Move(10, 10, 10, 10, 30, 30), FALSE, 0, 0, 0, 0, 0, 0, "no offset");
    TestClip(Move(0, 0, 100, 0, 120, 10), FALSE, 0, 0, 0, 0, 0, 0, "destination outside");
    TestClip(Move(0, 70, 0, 0, 10, 10), FALSE, 0, 0, 0, 0, 0, 0, "source outside");
    TestClip(Move(0, 0, 10, 10, 10, 20), FALSE, 0, 0, 0, 0, 0, 0, "empty");
    TestClip(Move(-2000000000, 0, 2000000000, 0, 2000000010, 10), FALSE, 0, 0, 0, 0, 0, 0, "extreme offset");

    TestMoveInterior();
    TestApply(7, 0, "right");
    TestApply(-7, 0, "left");
    TestApply(0, 9, "down");
    TestApply(0, -9, "up");
    TestApply(5, 6, "down right");
    TestApply(-5, -6, "up left");
    TestApply(3, -11, "up right");
    TestApply(-15, 16, "down left");

    Fill(Original);
    memcpy(Expected, Original, sizeof(Expected));
    move = Move(20, 10, 30, 10, 70, 30);
    for (row = 0; row < 20; ++row)
        memcpy(Expected + (10 + row) * STRIDE + 30 * 4, Original + (10 + row) * STRIDE + 20 * 4, 40 * 4);
    for (row = 0; row < 11; ++row)
        memset(Expected + (10 + row) * STRIDE + 30 * 4, 0x55, 40 * 4);
    ok(!FrameMoveMatches(Original, Expected, STRIDE, &move), "a move with most rows repainted matches\n");
    for (row = 0; row < 20; ++row)
        memcpy(Expected + (10 + row) * STRIDE + 30 * 4, Original + (10 + row) * STRIDE + 20 * 4, 40 * 4);
    for (row = 0; row < 10; ++row)
        memset(Expected + (10 + row) * STRIDE + 30 * 4, 0x55, 40 * 4);
    ok(FrameMoveMatches(Original, Expected, STRIDE, &move), "a move with half of its rows repainted does not match\n");

    TestScroll(9, FALSE, FALSE, "scroll up");
    TestScroll(-7, FALSE, FALSE, "scroll down");
    TestScroll(18, TRUE, FALSE, "scroll up between blank rows");
    TestScroll(1, FALSE, FALSE, "scroll up by one row");
    TestScroll(16, FALSE, TRUE, "scroll inside a still frame");
    TestScroll(-5, TRUE, TRUE, "scroll down inside a still frame between blank rows");
    {
        RECT rect = {5, 4, 90, 58}, narrow = {5, 4, 60, 58};
        Fill(Original);
        for (row = 0; row < HEIGHT; ++row)
            memset(Expected + row * STRIDE, 0x30 + (int)row, STRIDE);
        ok(!FrameMoveFindScroll(Original, Expected, STRIDE, &rect, &move), "a repainted rectangle is taken as a scroll\n");
        memset(Original, 0x40, sizeof(Original));
        memset(Expected, 0x40, sizeof(Expected));
        ok(!FrameMoveFindScroll(Original, Expected, STRIDE, &rect, &move), "a plain rectangle is taken as a scroll\n");
        Fill(Original);
        memcpy(Expected, Original, sizeof(Expected));
        ok(!FrameMoveFindScroll(Original, Expected, STRIDE, &narrow, &move), "a narrow rectangle is searched\n");
        ok(!FrameMoveFindScroll(Original, Expected, STRIDE, &rect, &move), "an unchanged rectangle is taken as a scroll\n");
    }
}
