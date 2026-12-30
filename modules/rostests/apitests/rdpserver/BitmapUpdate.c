/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test the bitmap updates the RDP server writes with FreeRDP
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <freerdp/freerdp.h>
#include <freerdp/peer.h>
#include <freerdp/transport_io.h>
#include <apitest.h>

#define FASTPATH_PDU_HEADER_BYTES 3
#define FASTPATH_UPDATE_HEADER_BYTES 3
#define UPDATE_BITMAP_HEADER_BYTES 4
#define BITMAP_DATA_HEADER_BYTES 18
#define CD_HEADER_BYTES 8
#define UPDATETYPE_BITMAP 0x0001
#define BITMAP_COMPRESSION 0x0001
#define NO_BITMAP_COMPRESSION_HDR 0x0400

static BYTE Written[4096];
static size_t WrittenLength;

static int WritePdu(rdpTransport *transport, wStream *s)
{
    size_t length = Stream_GetPosition(s);
    (void)transport;
    if (length > sizeof(Written)) return -1;
    memcpy(Written, Stream_Buffer(s), length);
    WrittenLength = length;
    return (int)length;
}

static UINT16 Read16(size_t offset)
{
    return Written[offset] | (Written[offset + 1] << 8);
}

static SOCKET ConnectedSocket(void)
{
    SOCKADDR_IN address = { 0 };
    int length = sizeof(address);
    SOCKET listener, client, server = INVALID_SOCKET;

    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener == INVALID_SOCKET) return INVALID_SOCKET;
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (client != INVALID_SOCKET &&
        bind(listener, (SOCKADDR *)&address, sizeof(address)) == 0 &&
        listen(listener, 1) == 0 &&
        getsockname(listener, (SOCKADDR *)&address, &length) == 0 &&
        connect(client, (SOCKADDR *)&address, sizeof(address)) == 0)
        server = accept(listener, NULL, NULL);
    closesocket(listener);
    if (client != INVALID_SOCKET) closesocket(client);
    return server;
}

static void TestBitmap(BOOL noHeader)
{
    static BYTE body[5] = { 0x10, 0x20, 0x30, 0x40, 0x50 };
    freerdp_peer *peer;
    rdpTransportIo io;
    BITMAP_DATA rectangle = { 0 };
    BITMAP_UPDATE update = { 0 };
    SOCKET s = ConnectedSocket();
    size_t offset = FASTPATH_PDU_HEADER_BYTES + FASTPATH_UPDATE_HEADER_BYTES;
    UINT16 flags, length, size;

    ok(s != INVALID_SOCKET, "No loopback socket, error %d\n", WSAGetLastError());
    if (s == INVALID_SOCKET) return;
    peer = freerdp_peer_new((int)s);
    ok(peer != NULL, "freerdp_peer_new failed\n");
    if (!peer) return;
    ok(freerdp_peer_context_new(peer), "freerdp_peer_context_new failed\n");
    if (!peer->context) goto done;
    io = *freerdp_get_io_callbacks(peer->context);
    io.WritePdu = WritePdu;
    ok(freerdp_set_io_callbacks(peer->context, &io), "freerdp_set_io_callbacks failed\n");
    ok(freerdp_settings_set_bool(peer->context->settings, FreeRDP_FastPathOutput, TRUE) &&
       freerdp_settings_set_bool(peer->context->settings, FreeRDP_CompressionEnabled, FALSE) &&
       freerdp_settings_set_uint32(peer->context->settings, FreeRDP_MultifragMaxRequestSize, 0x10000) &&
       freerdp_settings_set_bool(peer->context->settings, FreeRDP_NoBitmapCompressionHeader, noHeader),
       "Setting up the peer failed\n");

    rectangle.destRight = 3; rectangle.destBottom = 0;
    rectangle.width = 4; rectangle.height = 1;
    rectangle.bitsPerPixel = 32; rectangle.compressed = TRUE;
    rectangle.bitmapDataStream = body; rectangle.bitmapLength = sizeof(body);
    rectangle.cbScanWidth = 16; rectangle.cbUncompressedSize = 16;
    rectangle.cbCompMainBodySize = sizeof(body);
    update.number = 1; update.rectangles = &rectangle; update.skipCompression = TRUE;
    WrittenLength = 0;
    ok(peer->context->update->BitmapUpdate(peer->context, &update), "BitmapUpdate failed\n");
    ok(WrittenLength > offset + UPDATE_BITMAP_HEADER_BYTES + BITMAP_DATA_HEADER_BYTES,
       "Only %Iu bytes written\n", WrittenLength);
    if (WrittenLength <= offset + UPDATE_BITMAP_HEADER_BYTES + BITMAP_DATA_HEADER_BYTES) goto done;

    size = Read16(offset - 2);
    ok(Read16(offset) == UPDATETYPE_BITMAP, "updateType %u\n", Read16(offset));
    ok(Read16(offset + 2) == 1, "numberRectangles %u\n", Read16(offset + 2));
    offset += UPDATE_BITMAP_HEADER_BYTES;
    flags = Read16(offset + 14);
    length = Read16(offset + 16);
    if (noHeader)
    {
        ok(flags == (BITMAP_COMPRESSION | NO_BITMAP_COMPRESSION_HDR), "flags 0x%x\n", flags);
        ok(length == sizeof(body), "bitmapLength %u, expected %u\n", length, (unsigned)sizeof(body));
    }
    else
    {
        ok(flags == BITMAP_COMPRESSION, "flags 0x%x\n", flags);
        ok(length == CD_HEADER_BYTES + sizeof(body), "bitmapLength %u, expected %u\n",
           length, (unsigned)(CD_HEADER_BYTES + sizeof(body)));
        ok(Read16(offset + BITMAP_DATA_HEADER_BYTES) == 0, "cbCompFirstRowSize %u\n",
           Read16(offset + BITMAP_DATA_HEADER_BYTES));
        ok(Read16(offset + BITMAP_DATA_HEADER_BYTES + 2) == sizeof(body), "cbCompMainBodySize %u\n",
           Read16(offset + BITMAP_DATA_HEADER_BYTES + 2));
    }
    ok(size == UPDATE_BITMAP_HEADER_BYTES + BITMAP_DATA_HEADER_BYTES + length,
       "Update size %u, bitmapLength %u\n", size, length);
    ok(WrittenLength == FASTPATH_PDU_HEADER_BYTES + FASTPATH_UPDATE_HEADER_BYTES + size,
       "PDU length %Iu, update size %u\n", WrittenLength, size);
    ok(memcmp(Written + WrittenLength - sizeof(body), body, sizeof(body)) == 0,
       "The bitmap data does not end the update\n");

done:
    freerdp_peer_context_free(peer);
    freerdp_peer_free(peer);
}

START_TEST(BitmapUpdate)
{
    WSADATA data;
    ok(WSAStartup(MAKEWORD(2, 2), &data) == 0, "WSAStartup failed\n");
    TestBitmap(FALSE);
    TestBitmap(TRUE);
    WSACleanup();
}
