/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remote Desktop client: a bitmap is only drawn at the colour depth it was sent in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "session.h"

static void cached(unsigned int depth, unsigned int bytes, int drawn)
{
    start_session(64, 48, depth);
    begin_orders(2);
    put_cached_bitmap(5, 16, 16, bytes, 1);
    put_memblt(5, 0, 0, 16, 16, 0, 0, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(0, 0) == (drawn ? 1 : 0));
    CHECK(bs_get_pixel(15, 0) == (drawn ? 16 : 0));
}

static void cached8(void) { cached(8, 1, 1); }
static void cached16(void) { cached(16, 2, 1); }
static void cached24(void) { cached(24, 3, 1); }
static void cached32(void) { cached(32, 4, 1); }
static void cached8_on32(void) { cached(32, 1, 0); }
static void cached16_on24(void) { cached(24, 2, 0); }
static void cached32_on8(void) { cached(8, 4, 0); }

static void cached_before_change(void)
{
    start_session(64, 48, 8);
    begin_orders(1);
    put_cached_bitmap(5, 16, 16, 1, 1);
    end_update();
    send_demand_active(64, 48, 32);
    begin_orders(1);
    put_memblt(5, 0, 0, 16, 16, 0, 0, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(15, 0) == 0);
}

static void update(unsigned int depth, unsigned int bits, unsigned int bytes, int drawn)
{
    int i;

    start_session(64, 48, depth);
    begin_update(RDP_UPDATE_BITMAP);
    put16(1);
    put_bitmap(0, 0, 32, 32, bits, 0, 32 * 32 * bytes);
    for (i = 0; i < 32 * 32; i++)
    {
        put8(5);
        put_fill(0, bytes - 1);
    }
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(0, 0) == (drawn ? 5 : 0));
    CHECK(bs_get_pixel(31, 31) == (drawn ? 5 : 0));
}

static void update8(void) { update(8, 8, 1, 1); }
static void update15(void) { update(15, 15, 2, 1); }
static void update24(void) { update(24, 24, 3, 1); }
static void update32(void) { update(32, 32, 4, 1); }
static void update8_on32(void) { update(32, 8, 1, 0); }

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    run_case("cached 8 bpp", cached8);
    run_case("cached 16 bpp", cached16);
    run_case("cached 24 bpp", cached24);
    run_case("cached 32 bpp", cached32);
    run_case("cached 8 bpp in a 32 bpp session", cached8_on32);
    run_case("cached 16 bpp in a 24 bpp session", cached16_on24);
    run_case("cached 32 bpp in an 8 bpp session", cached32_on8);
    run_case("cached before a depth change", cached_before_change);
    run_case("update at 8 bpp", update8);
    run_case("update at 15 bpp", update15);
    run_case("update at 24 bpp", update24);
    run_case("update at 32 bpp", update32);
    run_case("8 bpp update in a 32 bpp session", update8_on32);
    return finish("mstsc.bitmap_depth");
}
