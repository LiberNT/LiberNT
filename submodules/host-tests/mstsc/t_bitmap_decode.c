/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remote Desktop client: bitmap data is decoded within its input and output
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "session.h"

static RD_BOOL decode(int width, int height, int bytes, const void *data, int size, uint8 **pixels)
{
    uint8 *input = malloc(size ? size : 1);
    RD_BOOL result;

    memcpy(input, data, size);
    *pixels = calloc(1, width * height * bytes);
    result = bitmap_decompress(*pixels, width, height, input, size, bytes);
    free(input);
    return result;
}

static void planes(void)
{
    static const uint8 data[] =
    {
        0x10,
        0x13, 0, 0x13, 0,
        0x13, 0x11, 0x40, 2, 4, 1, 3,
        0x40, 0x21, 0x22, 0x22, 0x22, 0x13, 0,
        0x40, 0x31, 0x32, 0x33, 0x34, 0x40, 0, 0, 0, 0,
    };
    static const uint8 longest[] = { 0x10, 0xf2, 0xf2, 0xf2, 0xf2 };
    static const uint8 expected[] =
    {
        0x31, 0x21, 0x12, 0, 0x32, 0x22, 0x13, 0, 0x33, 0x22, 0x10, 0, 0x34, 0x22, 0x0f, 0,
        0x31, 0x21, 0x11, 0, 0x32, 0x22, 0x11, 0, 0x33, 0x22, 0x11, 0, 0x34, 0x22, 0x11, 0,
    };
    uint8 *pixels;

    CHECK(decode(4, 2, 4, data, sizeof(data), &pixels));
    CHECK(!memcmp(pixels, expected, sizeof(expected)));
    CHECK(decode(47, 1, 4, longest, sizeof(longest), &pixels));
}

static void plane_long_run(void)
{
    static const uint8 data[] = { 0x10, 0x4f, 1, 2, 3, 4, 0x4f, 1, 2, 3, 4, 0x4f, 1, 2, 3, 4, 0x4f, 1, 2, 3, 4 };
    static const uint8 longest[] = { 0x10, 0xf2, 0xf2, 0xf2, 0xf2 };
    static const uint8 expected[] = { 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4 };
    uint8 *pixels;

    CHECK(decode(4, 1, 4, data, sizeof(data), &pixels));
    CHECK(!memcmp(pixels, expected, sizeof(expected)));
    CHECK(decode(1, 1, 4, longest, sizeof(longest), &pixels));
}

static void plane_long_colours(void)
{
    static const uint8 data[] = { 0x10, 0xf0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    uint8 *pixels;

    CHECK(!decode(4, 1, 4, data, sizeof(data), &pixels));
}

static void plane_long_second_row(void)
{
    static const uint8 data[] = { 0x10, 0x40, 1, 2, 3, 4, 0x4f, 0, 0, 0, 0 };
    uint8 *pixels;

    CHECK(!decode(4, 2, 4, data, sizeof(data), &pixels));
}

static void plane_cut_short(void)
{
    static const uint8 data[] = { 0x10, 0x40, 1, 2, 3, 4, 0x40, 1, 2 };
    uint8 *pixels;
    int size;

    for (size = 0; size <= (int)sizeof(data); size++)
        CHECK(!decode(4, 1, 4, data, size, &pixels));
}

static void copy_run(int bytes)
{
    uint8 data[1 + 4 * 3];
    uint8 *pixels;
    int i, size;

    data[0] = 0x84;
    for (i = 1; i < (int)sizeof(data); i++) data[i] = i;
    CHECK(decode(4, 1, bytes, data, 1 + 4 * bytes, &pixels));
    CHECK(!memcmp(pixels, data + 1, 4 * bytes));
    for (size = 1; size < 1 + 4 * bytes; size++)
        CHECK(!decode(4, 1, bytes, data, size, &pixels));
}

static void copy1(void) { copy_run(1); }
static void copy2(void) { copy_run(2); }
static void copy3(void) { copy_run(3); }

static void count_cut_short(void)
{
    static const uint8 longer[] = { 0xf4 }, fill[] = { 0x00 }, colour[] = { 0x64 }, mask[] = { 0x41 };
    uint8 *pixels;
    int bytes;

    for (bytes = 1; bytes <= 3; bytes++)
    {
        CHECK(!decode(64, 2, bytes, longer, 1, &pixels));
        CHECK(!decode(64, 2, bytes, fill, 1, &pixels));
        CHECK(!decode(64, 2, bytes, colour, 1, &pixels));
        CHECK(!decode(64, 2, bytes, mask, 1, &pixels));
    }
}

static void session_update(unsigned int width, unsigned int height, unsigned int depth, unsigned int flags)
{
    start_session(64, 48, 32);
    begin_update(RDP_UPDATE_BITMAP);
    put16(1);
    put_bitmap(0, 0, width, height, depth, flags, 32);
    put8(0x10);
    put_fill(0, 31);
    end_update();
    begin_orders(1);
    put_rect(0, 0, 64, 48, 6, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(63, 47) == 6);
}

static void compressed_wraps(void) { session_update(32768, 32768, 32, 0x401); }
static void compressed_negative(void) { session_update(32768, 20000, 32, 0x401); }
static void compressed_largest(void) { session_update(65535, 65535, 24, 0x401); }
static void compressed_empty(void) { session_update(0, 0, 32, 0x401); }
static void compressed_depth(void) { session_update(16, 16, 65535, 0x401); }
static void compressed_no_memory(void) { session_update(8192, 8192, 32, 0x401); }
static void plain_wraps(void) { session_update(32768, 32768, 32, 0); }
static void plain_cut_short(void) { session_update(64, 48, 32, 0); }

static void compressed_header(void)
{
    static const uint8 data[] = { 0x10, 0x10, 0, 0x10, 0, 0x10, 0, 0x10, 0x55 };
    unsigned int i;

    start_session(64, 48, 32);
    begin_update(RDP_UPDATE_BITMAP);
    put16(1);
    put_bitmap(3, 4, 1, 1, 32, 1, sizeof(data) + 8);
    put16(0);
    put16(sizeof(data));
    put32(0);
    for (i = 0; i < sizeof(data); i++) put8(data[i]);
    end_update();
    run_session();
    CHECK(bs_get_pixel(3, 4) == 0x55);
}

static void cached_cut_short(unsigned int type)
{
    start_session(64, 48, 32);
    begin_orders(1);
    begin_secondary(type, 6 << MODE_SHIFT);
    if (type == RDP_ORDER_RAW_BMPCACHE2 || type == RDP_ORDER_BMPCACHE2)
    {
        put8(64);
        put8(64);
        put8(0x3f);
        put8(0xff);
        put8(5);
    }
    else
    {
        put8(0);
        put8(0);
        put8(64);
        put8(64);
        put8(32);
        put16(0xffff);
        put16(5);
    }
    put8(0x10);
    end_secondary();
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(cache_get_bitmap(0, 5) == NULL);
}

static void cached_raw(void) { cached_cut_short(RDP_ORDER_RAW_BMPCACHE); }
static void cached_compressed(void) { cached_cut_short(RDP_ORDER_BMPCACHE); }
static void cached_raw2(void) { cached_cut_short(RDP_ORDER_RAW_BMPCACHE2); }
static void cached_compressed2(void) { cached_cut_short(RDP_ORDER_BMPCACHE2); }

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    run_case("four planes", planes);
    run_case("plane run longer than the row", plane_long_run);
    run_case("plane colours longer than the row", plane_long_colours);
    run_case("second row longer than the row", plane_long_second_row);
    run_case("plane cut short", plane_cut_short);
    run_case("8 bpp copy", copy1);
    run_case("16 bpp copy", copy2);
    run_case("24 bpp copy", copy3);
    run_case("run header cut short", count_cut_short);
    run_case("compressed size wraps", compressed_wraps);
    run_case("compressed size is negative", compressed_negative);
    run_case("compressed size is the largest", compressed_largest);
    run_case("compressed size is zero", compressed_empty);
    run_case("compressed depth is the largest", compressed_depth);
    run_case("compressed size too large for memory", compressed_no_memory);
    run_case("plain size wraps", plain_wraps);
    run_case("plain bitmap cut short", plain_cut_short);
    run_case("compressed with its header", compressed_header);
    run_case("cached plain bitmap cut short", cached_raw);
    run_case("cached compressed bitmap cut short", cached_compressed);
    run_case("cached plain bitmap 2 cut short", cached_raw2);
    run_case("cached compressed bitmap 2 cut short", cached_compressed2);
    return finish("mstsc.bitmap_decode");
}
