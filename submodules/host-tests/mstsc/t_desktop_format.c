/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remote Desktop client: the backing store follows the desktop size and colour depth of the server
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "session.h"

extern int g_width, g_height, g_server_depth;

static void fill_desktop(unsigned int width, unsigned int height, unsigned int depth, int colour)
{
    int x, y, wrong = 0;

    start_session(width, height, depth);
    begin_orders(2);
    put_rect(0, 0, width, height, colour, NULL);
    put_rect(width - 1, height - 1, 1, 1, 3, NULL);
    end_update();
    run_session();
    CHECK(session_result == 1);
    CHECK(session_windows == 1);
    CHECK(!session_ended);
    for (y = 0; y < (int)height; y++)
        for (x = 0; x < (int)width; x++)
            wrong += bs_get_pixel(x, y) != (x == (int)width - 1 && y == (int)height - 1 ? 3 : colour);
    CHECK(wrong == 0);
}

static void fill8(void) { fill_desktop(640, 480, 8, 0x12); }
static void fill15(void) { fill_desktop(640, 480, 15, 0x1234); }
static void fill16(void) { fill_desktop(640, 480, 16, 0x1234); }
static void fill24(void) { fill_desktop(1920, 1080, 24, 0x123456); }
static void fill32(void) { fill_desktop(1920, 1080, 32, 0x123456); }

static void pixels24(void)
{
    start_session(16, 2, 24);
    begin_orders(2);
    put_rect(0, 0, 16, 2, 0x112233, NULL);
    put_order(RDP_ORDER_DESTBLT, 0x1f, 1, NULL);
    put16(15);
    put16(1);
    put16(1);
    put16(1);
    put8(0x55);
    end_update();
    run_session();
    CHECK(bs_get_pixel(14, 1) == 0x112233);
    CHECK((bs_get_pixel(15, 1) & 0xffffff) == (~0x112233 & 0xffffff));
}

static void pointer24(void)
{
    start_session(64, 48, 24);
    begin_pdu(RDP_PDU_DATA);
    put32(1);
    put8(0);
    put8(1);
    put16(0);
    put8(RDP_DATA_PDU_POINTER);
    put8(0);
    put16(0);
    put16(RDP_POINTER_COLOR);
    put16(0);
    put16(1);
    put16(0);
    put16(0);
    put16(32);
    put16(32);
    put16(128);
    put16(32 * 32 * 3);
    put_fill(0, 32 * 32 * 3 - 3);
    put_fill(0xff, 3);
    put_fill(0, 128);
    end_pdu();
    run_session();
    CHECK(session_cursors == 1);
    CHECK(session_painted == 1);
}

static void refuse(unsigned int width, unsigned int height, unsigned int depth)
{
    start_session(width, height, depth);
    begin_orders(1);
    put_rect(0, 0, 100, 100, 1, NULL);
    end_update();
    run_session();
    CHECK(session_result == 0);
    CHECK(session_windows == 0);
}

static void depth0(void) { refuse(640, 480, 0); }
static void depth4(void) { refuse(640, 480, 4); }
static void depth40(void) { refuse(640, 480, 40); }
static void depth_largest(void) { refuse(640, 480, 65535); }
static void no_width(void) { refuse(0, 480, 32); }
static void no_height(void) { refuse(640, 0, 32); }
static void size_wraps(void) { refuse(32768, 32768, 32); }
static void size_largest(void) { refuse(65535, 65535, 32); }

static void large_repaint(void)
{
    start_session(8192, 8192, 8);
    begin_orders(1);
    put_rect(8191, 8191, 1, 1, 2, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(8191, 8191) == 2);
}

static void no_memory(void) { refuse(8192, 8192, 32); }

static void change(unsigned int width, unsigned int height, unsigned int depth, int accepted)
{
    int colour = depth >= 24 ? 0x123456 : 2;

    start_session(64, 48, 8);
    begin_orders(1);
    put_rect(0, 0, 64, 48, 1, NULL);
    end_update();
    send_demand_active(width, height, depth);
    begin_orders(1);
    put_rect(0, 0, 400, 300, colour, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(session_ended == !accepted);
    if (accepted)
    {
        CHECK(g_width == (int)width && g_height == (int)height && g_server_depth == (int)depth);
        CHECK(bs_get_pixel(width - 1, height - 1) == colour);
        CHECK(session_painted != 0);
    }
}

static void change_depth(void) { change(64, 48, 32, 1); }
static void change_larger(void) { change(400, 300, 8, 1); }
static void change_smaller(void) { change(20, 10, 8, 1); }
static void change_all(void) { change(400, 300, 24, 1); }
static void change_nothing(void) { change(64, 48, 8, 1); }
static void change_refused(void) { change(64, 48, 200, 0); }

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    run_case("8 bpp", fill8);
    run_case("15 bpp", fill15);
    run_case("16 bpp", fill16);
    run_case("24 bpp", fill24);
    run_case("32 bpp", fill32);
    run_case("24 bpp pixels", pixels24);
    run_case("24 bpp pointer", pointer24);
    run_case("no colour depth", depth0);
    run_case("4 bpp", depth4);
    run_case("40 bpp", depth40);
    run_case("65535 bpp", depth_largest);
    run_case("no width", no_width);
    run_case("no height", no_height);
    run_case("32768 x 32768", size_wraps);
    run_case("65535 x 65535", size_largest);
    run_case("repaint too large for memory", large_repaint);
    run_case("desktop too large for memory", no_memory);
    run_case("new colour depth", change_depth);
    run_case("larger desktop", change_larger);
    run_case("smaller desktop", change_smaller);
    run_case("new size and depth", change_all);
    run_case("same capabilities again", change_nothing);
    run_case("change to an unknown depth", change_refused);
    return finish("mstsc.desktop_format");
}
