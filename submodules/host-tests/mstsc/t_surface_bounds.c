/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remote Desktop client: drawing stays within the backing store
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "session.h"

static const CLIP wide = { -32768, -32768, 32767, 32767 };
static const CLIP inner = { 10, 12, 19, 21 };

static void fill_wide(unsigned int depth)
{
    start_session(64, 48, depth);
    begin_orders(3);
    put_rect(0, 0, 64, 48, 1, NULL);
    put_rect(63, 47, 32000, 32000, 2, &wide);
    put_rect(-100, 3, 32000, 1, 3, &wide);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(63, 47) == 2);
    CHECK(bs_get_pixel(62, 47) == 1);
    CHECK(bs_get_pixel(63, 46) == 1);
    CHECK(bs_get_pixel(0, 3) == 3);
    CHECK(bs_get_pixel(63, 3) == 3);
    CHECK(bs_get_pixel(0, 4) == 1);
}

static void fill_wide8(void) { fill_wide(8); }
static void fill_wide16(void) { fill_wide(16); }
static void fill_wide32(void) { fill_wide(32); }

static void fill_inside_clip(void)
{
    int x, y, wrong = 0;

    start_session(64, 48, 32);
    begin_orders(2);
    put_rect(0, 0, 64, 48, 1, NULL);
    put_rect(5, 5, 50, 40, 2, &inner);
    end_update();
    run_session();
    for (y = 0; y < 48; y++)
        for (x = 0; x < 64; x++)
            wrong += bs_get_pixel(x, y) != (x >= 10 && x <= 19 && y >= 12 && y <= 21 ? 2 : 1);
    CHECK(wrong == 0);
}

static int pattern(int x, int y)
{
    return y * 32 + x + 1;
}

static void copy_screen(int x, int y, int cx, int cy, int srcx, int srcy, const CLIP *clip)
{
    int i, j, wrong = 0;

    start_session(32, 24, 32);
    begin_update(RDP_UPDATE_BITMAP);
    put16(1);
    put_bitmap(0, 0, 32, 24, 32, 0, 32 * 24 * 4);
    for (i = 23; i >= 0; i--)
        for (j = 0; j < 32; j++)
            put32(pattern(j, i));
    end_update();
    begin_orders(1);
    put_screenblt(x, y, cx, cy, srcx, srcy, clip);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    for (i = 0; i < 24; i++)
    {
        for (j = 0; j < 32; j++)
        {
            int fromx = j - x + srcx, fromy = i - y + srcy, expected = pattern(j, i);

            if (j >= x && j < x + cx && i >= y && i < y + cy && fromx >= 0 && fromx < 32 && fromy >= 0 && fromy < 24)
                expected = pattern(fromx, fromy);
            wrong += bs_get_pixel(j, i) != expected;
        }
    }
    CHECK(wrong == 0);
}

static void copy_down(void) { copy_screen(4, 6, 20, 10, 2, 3, NULL); }
static void copy_up(void) { copy_screen(4, 3, 20, 10, 6, 7, NULL); }
static void copy_right(void) { copy_screen(5, 3, 20, 10, 2, 3, NULL); }
static void copy_left(void) { copy_screen(2, 3, 20, 10, 5, 3, NULL); }
static void copy_from_right_edge(void) { copy_screen(0, 0, 30000, 5, 31, 10, &wide); }
static void copy_from_last_row(void) { copy_screen(0, 0, 32, 30000, 0, 23, &wide); }
static void copy_from_outside(void) { copy_screen(0, 0, 32, 24, -5, -7, &wide); }
static void copy_to_right_edge(void) { copy_screen(31, 23, 30000, 30000, 0, 0, &wide); }
static void copy_to_outside(void) { copy_screen(-3, -4, 100, 100, 2, 1, &wide); }

static void copy_bitmap(int x, int y, int cx, int cy, int srcx, int srcy, const CLIP *clip)
{
    int i, j, wrong = 0;

    start_session(32, 24, 32);
    begin_orders(2);
    put_cached_bitmap(5, 8, 6, 4, 100);
    put_memblt(5, x, y, cx, cy, srcx, srcy, clip);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    for (i = 0; i < 24; i++)
    {
        for (j = 0; j < 32; j++)
        {
            int fromx = j - x + srcx, fromy = i - y + srcy, expected = 0;

            if (j >= x && j < x + cx && i >= y && i < y + cy && fromx >= 0 && fromx < 8 && fromy >= 0 && fromy < 6 &&
                (!clip || (j >= clip->left && j <= clip->right && i >= clip->top && i <= clip->bottom)))
                expected = 100 + fromy * 8 + fromx;
            wrong += bs_get_pixel(j, i) != expected;
        }
    }
    CHECK(wrong == 0);
}

static void bitmap_whole(void) { copy_bitmap(3, 2, 8, 6, 0, 0, NULL); }
static void bitmap_clipped(void) { copy_bitmap(8, 10, 8, 6, 0, 0, &inner); }
static void bitmap_part(void) { copy_bitmap(3, 2, 4, 3, 2, 1, NULL); }
static void bitmap_left_of_screen(void) { copy_bitmap(-3, -2, 8, 6, 0, 0, NULL); }
static void bitmap_too_wide(void) { copy_bitmap(0, 0, 32, 24, 0, 0, NULL); }
static void bitmap_source_outside(void) { copy_bitmap(0, 0, 8, 6, -4, -3, NULL); }
static void bitmap_source_far(void) { copy_bitmap(0, 0, 8, 6, 30000, 30000, NULL); }
static void bitmap_past_screen(void) { copy_bitmap(30, 22, 30000, 30000, 0, 0, &wide); }

static void unknown_order_keeps_no_clip(void)
{
    start_session(64, 48, 32);
    begin_orders(1);
    put_order(5, 0, 1, &inner);
    end_update();
    begin_orders(1);
    put_rect(0, 0, 64, 48, 7, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(0, 0) == 7);
    CHECK(bs_get_pixel(15, 15) == 7);
    CHECK(bs_get_pixel(63, 47) == 7);
}

static void draw_before_surface(void)
{
    send_licence();
    begin_orders(3);
    put_rect(0, 0, 800, 600, 7, NULL);
    put_screenblt(0, 0, 10, 10, 5, 5, NULL);
    put_order(RDP_ORDER_LINE, 0x3ff, 2, NULL);
    put16(1);
    put16(1);
    put16(1);
    put16(9);
    put16(5);
    put_fill(0, 3);
    put8(0x0d);
    put8(0);
    put8(1);
    put_fill(0x55, 3);
    end_update();
    send_demand_active(64, 48, 32);
    begin_orders(1);
    put_rect(1, 1, 1, 1, 9, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(0, 0) == 0);
    CHECK(bs_get_pixel(1, 1) == 9);
}

static void put_patblt(int x, int y, unsigned int style, unsigned int first)
{
    put_order(RDP_ORDER_PATBLT, 0xfff, 2, NULL);
    put16(x);
    put16(y);
    put16(16);
    put16(16);
    put8(0xf0);
    put8(1);
    put_fill(0, 2);
    put8(2);
    put_fill(0, 2);
    put8(0);
    put8(0);
    put8(style);
    put8(first);
    put_fill(0, 7);
}

static void hatch_brush(void)
{
    start_session(64, 48, 32);
    begin_orders(3);
    put_patblt(0, 0, 2, 0);
    put_patblt(20, 0, 2, 200);
    put_patblt(40, 0, 2, 6);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(5, 3) == 2);
    CHECK(bs_get_pixel(5, 4) == 1);
}

static void brush_left_of_screen(void)
{
    start_session(64, 48, 32);
    begin_orders(1);
    put_patblt(-5, -13, 2, 0);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(5, 1) == 1);
    CHECK(bs_get_pixel(5, 3) == 0);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    run_case("fill past the edges, 8 bpp", fill_wide8);
    run_case("fill past the edges, 16 bpp", fill_wide16);
    run_case("fill past the edges, 32 bpp", fill_wide32);
    run_case("fill inside a clip", fill_inside_clip);
    run_case("screen copy down", copy_down);
    run_case("screen copy up", copy_up);
    run_case("screen copy right", copy_right);
    run_case("screen copy left", copy_left);
    run_case("screen copy from the right edge", copy_from_right_edge);
    run_case("screen copy from the last row", copy_from_last_row);
    run_case("screen copy from outside", copy_from_outside);
    run_case("screen copy to the right edge", copy_to_right_edge);
    run_case("screen copy to outside", copy_to_outside);
    run_case("whole bitmap", bitmap_whole);
    run_case("clipped bitmap", bitmap_clipped);
    run_case("part of a bitmap", bitmap_part);
    run_case("bitmap left of the screen", bitmap_left_of_screen);
    run_case("bitmap smaller than the order", bitmap_too_wide);
    run_case("bitmap source above and left", bitmap_source_outside);
    run_case("bitmap source far outside", bitmap_source_far);
    run_case("bitmap past the edges", bitmap_past_screen);
    run_case("unknown order leaves no clip", unknown_order_keeps_no_clip);
    run_case("drawing before the surface exists", draw_before_surface);
    run_case("hatch brush", hatch_brush);
    run_case("brush left of the screen", brush_left_of_screen);
    return finish("mstsc.surface_bounds");
}
