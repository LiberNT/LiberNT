/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Remote Desktop client: lengths and counts are checked against the end of the packet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "session.h"

static void complete_orders(void)
{
    start_session(64, 48, 32);
    begin_orders(2);
    put_rect(0, 0, 64, 48, 0x102030, NULL);
    put_rect(5, 6, 2, 1, 0x405060, NULL);
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(!session_unread && !session_ended);
    CHECK(bs_get_pixel(4, 6) == 0x102030);
    CHECK(bs_get_pixel(5, 6) == 0x405060);
    CHECK(bs_get_pixel(6, 6) == 0x405060);
    CHECK(bs_get_pixel(7, 6) == 0x102030);
    CHECK(bs_get_pixel(63, 47) == 0x102030);
}

static void missing_orders(void)
{
    start_session(64, 48, 32);
    begin_orders(200);
    put_rect(0, 0, 64, 48, 0x102030, NULL);
    end_update();
    run_session();
    CHECK(bs_get_pixel(63, 47) == 0x102030);
}

static void short_order(void)
{
    start_session(64, 48, 32);
    begin_orders(1);
    put8(RDP_ORDER_STANDARD | RDP_ORDER_CHANGE);
    put8(RDP_ORDER_RECT);
    put8(0x7f);
    put8(1);
    end_update();
    run_session();
    CHECK(session_windows == 1);
}

static void short_fast_path(void)
{
    start_session(64, 48, 32);
    put8(0);
    put16(0x4000);
    put16(3);
    put8(RDP_ORDER_STANDARD | RDP_ORDER_CHANGE);
    send_packet(0);
    run_session();
    CHECK(session_windows == 1);
}

static void put_text(unsigned int flags, const uint8 *text, unsigned int length)
{
    unsigned int i;

    put_order(RDP_ORDER_TEXT2, 0x3fffff, 3, NULL);
    put8(1);
    put8(flags);
    put8(0x0d);
    put8(MIX_TRANSPARENT);
    put8(0x33);
    put8(0x22);
    put8(0x11);
    put_fill(0, 3);
    put16(0);
    put16(0);
    put16(64);
    put16(48);
    put_fill(0, 8);
    put_fill(0, 11);
    put16(10);
    put16(20);
    put8(length);
    for (i = 0; i < length; i++) put8(text[i]);
}

static void put_glyph(unsigned int character, unsigned int width, unsigned int height)
{
    begin_secondary(RDP_ORDER_FONTCACHE, 0);
    put8(1);
    put8(1);
    put16(character);
    put16(0);
    put16(0);
    put16(width);
    put16(height);
}

static void complete_text(void)
{
    static const uint8 store[] = { 7, 0, 7, 4, 0xff, 3, 4 };
    static const uint8 replay[] = { 0xfe, 3, 8 };

    start_session(64, 48, 32);
    begin_orders(3);
    put_glyph(7, 8, 2);
    put8(0x80);
    put8(0x01);
    put16(0);
    end_secondary();
    put_text(0, store, sizeof(store));
    put_text(0, replay, sizeof(replay));
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(bs_get_pixel(10, 20) == 0x112233);
    CHECK(bs_get_pixel(17, 21) == 0x112233);
    CHECK(bs_get_pixel(14, 20) == 0x112233);
    CHECK(bs_get_pixel(18, 20) == 0x112233);
    CHECK(bs_get_pixel(22, 20) == 0x112233);
    CHECK(bs_get_pixel(11, 20) == 0);
}

static void large_glyph(void)
{
    start_session(64, 48, 32);
    begin_orders(1);
    put_glyph(7, 0xffff, 0xffff);
    end_secondary();
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(cache_get_font(1, 7) == NULL);
}

static void short_glyph(void)
{
    start_session(64, 48, 32);
    begin_orders(1);
    put_glyph(7, 64, 64);
    put_fill(0xff, 16);
    end_secondary();
    end_update();
    run_session();
    CHECK(cache_get_font(1, 7) == NULL);
}

static void text_ends_in_replay(void)
{
    static const uint8 text[] = { 7, 0, 0xfe };

    start_session(64, 48, 32);
    begin_orders(1);
    put_text(0, text, sizeof(text));
    end_update();
    run_session();
    CHECK(session_windows == 1);
}

static void text_replays_unset_entry(void)
{
    static const uint8 text[] = { 0xfe, 9, 0 };

    start_session(64, 48, 32);
    begin_orders(1);
    put_text(0, text, sizeof(text));
    end_update();
    run_session();
    CHECK(session_windows == 1);
}

static void text_stores_too_much(void)
{
    static const uint8 store[] = { 0xff, 3, 255 };

    start_session(64, 48, 32);
    begin_orders(1);
    put_text(0, store, sizeof(store));
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(cache_get_text(3)->size == 0);
}

static void text_entry_ends_in_offset(void)
{
    static const uint8 store[] = { 7, 0x80, 0xff, 3, 2 };
    static const uint8 replay[] = { 0xfe, 3, 0 };

    start_session(64, 48, 32);
    begin_orders(2);
    put_text(TEXT2_IMPLICIT_X, store, sizeof(store));
    put_text(0, replay, sizeof(replay));
    end_update();
    run_session();
    CHECK(session_windows == 1);
    CHECK(cache_get_text(3)->size == 2);
}

static void short_brush(void)
{
    start_session(64, 48, 32);
    begin_orders(1);
    begin_secondary(RDP_ORDER_BRUSHCACHE, 0);
    put8(1);
    put8(6);
    put8(8);
    put8(8);
    put8(0x81);
    put8(32);
    put8(0);
    end_secondary();
    end_update();
    run_session();
    CHECK(session_windows == 1);
}

static void secondary_length_goes_back(void)
{
    start_session(64, 48, 32);
    begin_orders(3);
    put8(RDP_ORDER_STANDARD | RDP_ORDER_SECONDARY);
    put16(0x8000);
    put16(0);
    put8(0x55);
    end_update();
    run_session();
    CHECK(session_windows == 1);
}

static void put_pointer(unsigned int mask, unsigned int data)
{
    begin_pdu(RDP_PDU_DATA);
    put32(1);
    put8(0);
    put8(1);
    put16(0);
    put8(RDP_DATA_PDU_POINTER);
    put8(0);
    put16(0);
    put16(RDP_POINTER_NEW);
    put16(0);
    put16(32);
    put16(1);
    put16(5);
    put16(6);
    put16(32);
    put16(32);
    put16(mask);
    put16(data);
}

static void complete_pointer(void)
{
    start_session(64, 48, 32);
    put_pointer(128, 4096);
    put_fill(0xff, 4096 + 128);
    end_pdu();
    run_session();
    CHECK(session_cursors == 1);
    CHECK(session_painted == 256 * 255);
}

static void short_pointer(void)
{
    start_session(64, 48, 32);
    put_pointer(128, 4096);
    put_fill(0xff, 16);
    end_pdu();
    put_pointer(4, 8);
    put_fill(0xff, 12);
    end_pdu();
    run_session();
    CHECK(session_windows == 1);
    CHECK(session_cursors == 0);
}

static void put_compressed(unsigned int flags, unsigned int length)
{
    begin_pdu(RDP_PDU_DATA);
    put32(1);
    put8(0);
    put8(1);
    put16(100);
    put8(RDP_DATA_PDU_UPDATE);
    put8(RDP_MPPC_COMPRESSED | flags);
    put16(length);
}

static void compressed_update(void)
{
    static const uint8 plain[] = { 3, 0, 0, 0 };
    unsigned int i;

    start_session(64, 48, 32);
    put_compressed(RDP_MPPC_FLUSH, 18 + sizeof(plain));
    for (i = 0; i < sizeof(plain); i++) put8(plain[i]);
    end_pdu();
    begin_orders(1);
    put_rect(0, 0, 64, 48, 0x102030, NULL);
    end_update();
    run_session();
    CHECK(!session_ended);
    CHECK(bs_get_pixel(63, 47) == 0x102030);
}

static void compressed_length_past_end(void)
{
    start_session(64, 48, 32);
    put_compressed(RDP_MPPC_FLUSH, 0x7000);
    put8(3);
    end_pdu();
    run_session();
    CHECK(session_windows == 1);
}

static void compressed_length_below_header(void)
{
    start_session(64, 48, 32);
    put_compressed(RDP_MPPC_FLUSH, 2);
    put8(3);
    end_pdu();
    run_session();
    CHECK(session_windows == 1);
}

static void history_matches(void)
{
    static uint8 repeat[] = { 0x41, 0xf8, 0x20 };
    static uint8 past_end[] = { 0x00, 0xf8, 0x5f, 0xfe, 0x00, 0x00 };
    const unsigned int flags = RDP_MPPC_COMPRESSED | RDP_MPPC_BIG | RDP_MPPC_FLUSH;
    uint32 offset = 9, length = 0;

    CHECK(mppc_expand(repeat, sizeof(repeat), flags, &offset, &length) == 0);
    CHECK(offset == 0 && length == 4);
    CHECK(mppc_expand(past_end, sizeof(past_end), flags, &offset, &length) == -1);
}

static void empty_share_header(void)
{
    start_session(64, 48, 32);
    put16(0);
    put16(0x10 | RDP_PDU_DATA);
    put_fill(0, 32);
    send_packet(3);
    run_session();
    CHECK(session_ended);
}

static void licence_token_length(void)
{
    put32(SEC_LICENSE_PKT);
    put8(LICENCE_TAG_PLATFORM_CHALLANGE);
    put_fill(0, 3 + 6);
    put16(3);
    put_fill(0, 3);
    send_packet(3);
    start_session(64, 48, 32);
    run_session();
    CHECK(session_windows == 1);
}

static void licence_request_short(void)
{
    put32(SEC_LICENSE_PKT);
    put8(LICENCE_TAG_REQUEST);
    put_fill(0, 3 + 8);
    send_packet(3);
    start_session(64, 48, 32);
    run_session();
    CHECK(session_windows == 1);
}

static void redirect_header_short(void)
{
    session_encryption = True;
    send_licence();
    put32(SEC_REDIRECTION_PKT);
    put_fill(0, 8);
    put8(0);
    put8(4);
    send_packet(3);
    run_session();
    CHECK(session_result == 0);
}

static STREAM connect_response(void)
{
    static struct stream s;

    s.data = s.p = malloc(22 + 4 + 8 + 8 + 32 + 4 + 4 + 4 + 2);
    memset(s.p, 0, 22);
    s.p[21] = 60;
    s.p += 22;
    s.end = s.p;
    return &s;
}

static void certificate_length_past_end(void)
{
    STREAM s = connect_response();
    uint8 *start = s->p;

    out_uint16_le(s, SEC_TAG_SRV_CRYPT);
    out_uint16_le(s, 62);
    out_uint32_le(s, 2);
    out_uint32_le(s, 2);
    out_uint32_le(s, 32);
    out_uint32_le(s, 14);
    out_uint8s(s, 32);
    out_uint32_le(s, 2);
    out_uint32_le(s, 2);
    out_uint32_le(s, 0x10000);
    out_uint16_le(s, 0);
    s_mark_end(s);
    CHECK(s->end - start == 4 + 8 + 8 + 32 + 4 + 4 + 4 + 2);
    s->p = s->data;
    sec_process_mcs_data(s);
}

static void header_length(void)
{
    uint8 *data = malloc(8);
    struct stream s = { 0 };
    int length = 99;

    memcpy(data, "\x04\x84\xff\xff\xff\xf0\x00\x00", 8);
    s.data = s.p = data;
    s.end = data + 8;
    CHECK(!ber_parse_header(&s, BER_TAG_OCTET_STRING, &length));
    CHECK(length == 0);

    memcpy(data, "\x04\x82\x00\x04\x01\x02\x03\x04", 8);
    s.p = data;
    CHECK(ber_parse_header(&s, BER_TAG_OCTET_STRING, &length));
    CHECK(length == 4 && s.p == data + 4);

    s.p = data;
    length = 99;
    CHECK(!ber_parse_header(&s, BER_TAG_INTEGER, &length));
    CHECK(length == 0);
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    run_case("complete orders", complete_orders);
    run_case("orders missing from the packet", missing_orders);
    run_case("order cut short", short_order);
    run_case("fast-path update cut short", short_fast_path);
    run_case("complete text", complete_text);
    run_case("glyph larger than the packet", large_glyph);
    run_case("glyph cut short", short_glyph);
    run_case("text ends in a replay command", text_ends_in_replay);
    run_case("text replays an unset entry", text_replays_unset_entry);
    run_case("text stores more than it has", text_stores_too_much);
    run_case("stored text ends in an offset", text_entry_ends_in_offset);
    run_case("brush cut short", short_brush);
    run_case("secondary order length goes back", secondary_length_goes_back);
    run_case("complete pointer", complete_pointer);
    run_case("pointer cut short", short_pointer);
    run_case("compressed update", compressed_update);
    run_case("compressed length past the end", compressed_length_past_end);
    run_case("compressed length below the header", compressed_length_below_header);
    run_case("history matches", history_matches);
    run_case("empty share header", empty_share_header);
    run_case("licence token length", licence_token_length);
    run_case("licence request cut short", licence_request_short);
    run_case("redirection header cut short", redirect_header_short);
    run_case("certificate length past the end", certificate_length_past_end);
    run_case("connect response header length", header_length);
    return finish("mstsc.packet_bounds");
}
