/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test which tiles the graphics pipeline server caches and how it encodes them
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdlib.h>
#include <winpr/wtsapi.h>
#include <freerdp/server/rdpgfx.h>
#include <freerdp/codec/zgfx.h>
#include "gfx.h"

#define CAPS_ADVERTISE_BYTES 22
#define FRAME_ACK_BYTES 20
#define TILE 64
#define COLUMNS 4
#define WIDTH (TILE * COLUMNS)
#define MAX_RECORDS 64

typedef struct RECORD
{
    UINT16 Command, Left, Top, Slot, Codec;
    UINT32 Length;
} RECORD;

static BYTE ChannelObject[4096];
static HANDLE ChannelEvent;
static BYTE Incoming[64];
static UINT32 IncomingSize;
static ZGFX_CONTEXT *Decompressor;
static RECORD Records[MAX_RECORDS];
static UINT32 RecordCount, LastFrameId;
static UINT16 SlotLeft[256], SlotTop[256];
static UINT32 Pixels[WIDTH * TILE];

static BOOL WINAPI FakeQuerySessionInformationA(HANDLE server, DWORD session, WTS_INFO_CLASS infoClass, LPSTR *buffer,
                                                DWORD *returned)
{
    ULONG *id = malloc(sizeof(*id));
    if (!id) return FALSE;
    *id = 1;
    *buffer = (LPSTR)id;
    *returned = sizeof(*id);
    return TRUE;
}

static HANDLE WINAPI FakeVirtualChannelOpenEx(DWORD session, LPSTR name, DWORD flags)
{
    return ChannelObject;
}

static BOOL WINAPI FakeVirtualChannelClose(HANDLE channel)
{
    return channel == ChannelObject;
}

static BOOL WINAPI FakeVirtualChannelQuery(HANDLE channel, WTS_VIRTUAL_CLASS virtualClass, PVOID *buffer, DWORD *returned)
{
    if (channel != ChannelObject) return FALSE;
    if (virtualClass == WTSVirtualEventHandle)
    {
        HANDLE *event = malloc(sizeof(*event));
        if (!event) return FALSE;
        *event = ChannelEvent;
        *buffer = event;
        *returned = sizeof(*event);
        return TRUE;
    }
    if (virtualClass == WTSVirtualChannelReady)
    {
        BOOL *ready = malloc(sizeof(*ready));
        if (!ready) return FALSE;
        *ready = TRUE;
        *buffer = ready;
        *returned = sizeof(*ready);
        return TRUE;
    }
    return FALSE;
}

static BOOL WINAPI FakeVirtualChannelRead(HANDLE channel, ULONG timeout, PCHAR buffer, ULONG length, PULONG read)
{
    if (channel != ChannelObject) return FALSE;
    if (!buffer)
    {
        *read = IncomingSize;
        return TRUE;
    }
    if (length < IncomingSize) return FALSE;
    memcpy(buffer, Incoming, IncomingSize);
    *read = IncomingSize;
    IncomingSize = 0;
    return TRUE;
}

static UINT16 GetUInt16(const BYTE *p)
{
    return (UINT16)(p[0] | p[1] << 8);
}

static UINT32 GetUInt32(const BYTE *p)
{
    return GetUInt16(p) | (UINT32)GetUInt16(p + 2) << 16;
}

static void Record(const BYTE *pdu, UINT32 length)
{
    RECORD *record;
    UINT16 command = GetUInt16(pdu);
    if (command == RDPGFX_CMDID_STARTFRAME && length >= 16) LastFrameId = GetUInt32(pdu + 12);
    if (command != RDPGFX_CMDID_WIRETOSURFACE_1 && command != RDPGFX_CMDID_WIRETOSURFACE_2 &&
        command != RDPGFX_CMDID_SURFACETOCACHE && command != RDPGFX_CMDID_EVICTCACHEENTRY &&
        command != RDPGFX_CMDID_CACHETOSURFACE && command != RDPGFX_CMDID_SOLIDFILL)
        return;
    if (RecordCount >= MAX_RECORDS) return;
    record = &Records[RecordCount++];
    memset(record, 0, sizeof(*record));
    record->Command = command;
    record->Length = length;
    if ((command == RDPGFX_CMDID_WIRETOSURFACE_1 || command == RDPGFX_CMDID_WIRETOSURFACE_2) && length >= 12)
        record->Codec = GetUInt16(pdu + 10);
    if (command == RDPGFX_CMDID_WIRETOSURFACE_1 && length >= 17)
    {
        record->Left = GetUInt16(pdu + 13);
        record->Top = GetUInt16(pdu + 15);
    }
    else if (command == RDPGFX_CMDID_SURFACETOCACHE && length >= 28)
    {
        record->Slot = GetUInt16(pdu + 18);
        record->Left = GetUInt16(pdu + 20);
        record->Top = GetUInt16(pdu + 22);
        if (record->Slot < ARRAYSIZE(SlotLeft))
        {
            SlotLeft[record->Slot] = record->Left;
            SlotTop[record->Slot] = record->Top;
        }
    }
    else if (command == RDPGFX_CMDID_CACHETOSURFACE && length >= 18)
    {
        record->Slot = GetUInt16(pdu + 8);
        record->Left = GetUInt16(pdu + 14);
        record->Top = GetUInt16(pdu + 16);
    }
}

static BOOL WINAPI FakeVirtualChannelWrite(HANDLE channel, PCHAR buffer, ULONG length, PULONG written)
{
    BYTE *data = NULL;
    UINT32 size = 0, offset = 0, pduLength;
    if (channel != ChannelObject) return FALSE;
    if (zgfx_decompress(Decompressor, (const BYTE *)buffer, length, &data, &size, 0) < 0) return FALSE;
    while (offset + 8 <= size)
    {
        pduLength = GetUInt32(data + offset + 4);
        if (pduLength < 8 || pduLength > size - offset) break;
        Record(data + offset, pduLength);
        offset += pduLength;
    }
    free(data);
    *written = length;
    return TRUE;
}

static VOID WINAPI FakeFreeMemory(PVOID memory)
{
    free(memory);
}

static void Log(const char *format, ...)
{
}

static void PutUInt16(BYTE *p, UINT16 value)
{
    p[0] = (BYTE)value;
    p[1] = (BYTE)(value >> 8);
}

static void PutUInt32(BYTE *p, UINT32 value)
{
    PutUInt16(p, (UINT16)value);
    PutUInt16(p + 2, (UINT16)(value >> 16));
}

static void Paint(UINT32 column, UINT32 seed)
{
    UINT32 x, y, random = seed * 2654435761u + 1;
    for (y = 0; y < TILE; ++y)
        for (x = 0; x < TILE; ++x)
        {
            random = random * 1103515245u + 12345u;
            Pixels[y * WIDTH + column * TILE + x] = (random >> 16) & 1 ? 0x00000000 : 0x00FFFFFF;
        }
}

static void PaintText(UINT32 column, UINT32 shift)
{
    UINT32 x, y;
    for (y = 0; y < TILE; ++y)
        for (x = 0; x < TILE; ++x)
        {
            UINT32 glyph = (x / 8 + shift) & 1, level = glyph * 128 + (y % 16) * 8 + x % 8;
            Pixels[y * WIDTH + column * TILE + x] = (level << 16) | (level << 8) | (0x80 - level / 2);
        }
}

static BOOL SendRow(RDP_GFX *gfx, const UINT32 *columns, UINT32 count, UINT16 height)
{
    GFX_TILE tiles[COLUMNS];
    RECT refresh;
    UINT32 i;
    BOOL sent;
    for (i = 0; i < count; ++i)
    {
        tiles[i].Left = (UINT16)(columns[i] * TILE);
        tiles[i].Top = 0;
        tiles[i].Width = TILE;
        tiles[i].Height = height;
    }
    RecordCount = 0;
    sent = GfxSendFrame(gfx, (const BYTE *)Pixels, WIDTH * 4, NULL, 0, tiles, count, &refresh);
    PutUInt16(Incoming, RDPGFX_CMDID_FRAMEACKNOWLEDGE);
    PutUInt16(Incoming + 2, 0);
    PutUInt32(Incoming + 4, FRAME_ACK_BYTES);
    PutUInt32(Incoming + 8, 0);
    PutUInt32(Incoming + 12, LastFrameId);
    PutUInt32(Incoming + 16, LastFrameId);
    IncomingSize = FRAME_ACK_BYTES;
    return sent && GfxHandleMessages(gfx);
}

static BOOL SendFrame(RDP_GFX *gfx, const UINT32 *columns, UINT32 count)
{
    return SendRow(gfx, columns, count, TILE);
}

static UINT32 Count(UINT16 command, INT32 column)
{
    UINT32 i, n = 0;
    for (i = 0; i < RecordCount; ++i)
        if (Records[i].Command == command && (column < 0 || Records[i].Left == column * TILE)) ++n;
    return n;
}

static BOOL CopiedFrom(UINT32 column, UINT32 source)
{
    UINT32 i;
    for (i = 0; i < RecordCount; ++i)
        if (Records[i].Command == RDPGFX_CMDID_CACHETOSURFACE && Records[i].Left == column * TILE &&
            Records[i].Slot < ARRAYSIZE(SlotLeft) && SlotLeft[Records[i].Slot] == source * TILE)
            return TRUE;
    return FALSE;
}

static RDP_GFX *StartSession(UINT32 flags)
{
    static WtsApiFunctionTable table;
    RDP_GFX *gfx;
    table.pQuerySessionInformationA = FakeQuerySessionInformationA;
    table.pVirtualChannelOpenEx = FakeVirtualChannelOpenEx;
    table.pVirtualChannelClose = FakeVirtualChannelClose;
    table.pVirtualChannelQuery = FakeVirtualChannelQuery;
    table.pVirtualChannelRead = FakeVirtualChannelRead;
    table.pVirtualChannelWrite = FakeVirtualChannelWrite;
    table.pFreeMemory = FakeFreeMemory;
    if (!ChannelEvent) ChannelEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    zgfx_context_free(Decompressor);
    Decompressor = zgfx_context_new(FALSE);
    ok(ChannelEvent && Decompressor, "setup failed\n");
    ok(WTSRegisterWtsApiFunctionTable(&table), "WTSRegisterWtsApiFunctionTable failed\n");
    if (!ChannelEvent || !Decompressor) return NULL;
    gfx = GfxCreate((HANDLE)ChannelObject, NULL, Log, FALSE);
    ok(gfx != NULL, "GfxCreate failed\n");
    if (!gfx) return NULL;
    ok(GfxOpen(gfx), "GfxOpen failed\n");
    PutUInt16(Incoming, RDPGFX_CMDID_CAPSADVERTISE);
    PutUInt16(Incoming + 2, 0);
    PutUInt32(Incoming + 4, CAPS_ADVERTISE_BYTES);
    PutUInt16(Incoming + 8, 1);
    PutUInt32(Incoming + 10, RDPGFX_CAPVERSION_107);
    PutUInt32(Incoming + 14, 4);
    PutUInt32(Incoming + 18, flags);
    IncomingSize = CAPS_ADVERTISE_BYTES;
    ok(GfxHandleMessages(gfx), "GfxHandleMessages failed\n");
    ok(GfxActive(gfx), "the pipeline is not active\n");
    ok(GfxResetSurface(gfx, WIDTH, TILE), "GfxResetSurface failed\n");
    memset(SlotLeft, 0, sizeof(SlotLeft));
    memset(SlotTop, 0, sizeof(SlotTop));
    return gfx;
}

static void EndSession(RDP_GFX *gfx)
{
    GfxFree(gfx);
    zgfx_context_free(Decompressor);
    Decompressor = NULL;
}

/* Windows 11 sends a new tile at once and stores it in the cache only when the next frame leaves it unchanged */
START_TEST(GfxCachePolicy)
{
    static const UINT32 first[] = { 0 }, second[] = { 1 }, both[] = { 0, 1 }, pair[] = { 2, 3 };
    RDP_GFX *gfx = StartSession(0);
    if (!gfx) return;

    Paint(0, 1);
    ok(SendFrame(gfx, first, ARRAYSIZE(first)), "frame 1 failed\n");
    ok(Count(RDPGFX_CMDID_WIRETOSURFACE_1, 0) == 1, "a new tile went out in %lu surface commands\n",
       (ULONG)Count(RDPGFX_CMDID_WIRETOSURFACE_1, 0));
    ok(Count(RDPGFX_CMDID_SURFACETOCACHE, -1) == 0, "a new tile was cached in the frame that drew it\n");

    Paint(1, 2);
    ok(SendFrame(gfx, second, ARRAYSIZE(second)), "frame 2 failed\n");
    ok(Count(RDPGFX_CMDID_SURFACETOCACHE, 0) == 1, "a tile left unchanged by the next frame was cached %lu times\n",
       (ULONG)Count(RDPGFX_CMDID_SURFACETOCACHE, 0));
    ok(Count(RDPGFX_CMDID_SURFACETOCACHE, 1) == 0, "a new tile was cached in the frame that drew it\n");

    Paint(0, 3);
    ok(SendFrame(gfx, first, ARRAYSIZE(first)), "frame 3 failed\n");
    ok(Count(RDPGFX_CMDID_SURFACETOCACHE, 1) == 1, "a tile left unchanged by the next frame was cached %lu times\n",
       (ULONG)Count(RDPGFX_CMDID_SURFACETOCACHE, 1));
    ok(Count(RDPGFX_CMDID_SURFACETOCACHE, 0) == 0, "a new tile was cached in the frame that drew it\n");

    Paint(0, 4);
    Paint(1, 5);
    ok(SendFrame(gfx, both, ARRAYSIZE(both)), "frame 4 failed\n");
    ok(Count(RDPGFX_CMDID_SURFACETOCACHE, -1) == 0, "%lu tiles changed by the next frame were cached\n",
       (ULONG)Count(RDPGFX_CMDID_SURFACETOCACHE, -1));

    Paint(0, 1);
    Paint(1, 2);
    ok(SendFrame(gfx, both, ARRAYSIZE(both)), "frame 5 failed\n");
    ok(Count(RDPGFX_CMDID_CACHETOSURFACE, 0) == 1 && Count(RDPGFX_CMDID_CACHETOSURFACE, 1) == 1,
       "cached tiles that came back were not copied from the cache\n");
    ok(Count(RDPGFX_CMDID_WIRETOSURFACE_1, -1) == 0, "cached tiles that came back were encoded again\n");

    Paint(2, 6);
    Paint(3, 6);
    ok(SendFrame(gfx, pair, ARRAYSIZE(pair)), "frame 6 failed\n");
    ok(Count(RDPGFX_CMDID_WIRETOSURFACE_1, -1) == 1, "a tile drawn twice in one frame was encoded %lu times\n",
       (ULONG)Count(RDPGFX_CMDID_WIRETOSURFACE_1, -1));
    ok(Count(RDPGFX_CMDID_SURFACETOCACHE, 2) == 1 && CopiedFrom(3, 2),
       "the second copy of a tile in one frame was not copied from the cached first one\n");

    EndSession(gfx);
}

static void CheckBudget(UINT32 flags, UINT32 capacity, UINT16 height)
{
    static const UINT32 pair[] = { 0, 1 };
    UINT32 i, x, y;
    RDP_GFX *gfx = StartSession(flags);
    if (!gfx) return;
    if (height != TILE)
    {
        BOOL reset = GfxResetSurface(gfx, WIDTH, height);
        ok(reset, "failed to set partial row height %u\n", height);
        if (!reset)
        {
            EndSession(gfx);
            return;
        }
    }

    /* Two identical non-solid tiles force one store and one cache hit in the same frame. */
    for (i = 0; i <= capacity; ++i)
    {
        for (y = 0; y < height; ++y)
            for (x = 0; x < 2 * TILE; ++x)
                Pixels[y * WIDTH + x] = x % TILE ? i + 1 : 0;

        if (!SendRow(gfx, pair, ARRAYSIZE(pair), height) ||
            Count(RDPGFX_CMDID_SURFACETOCACHE, -1) != 1 ||
            Count(RDPGFX_CMDID_CACHETOSURFACE, -1) != 1)
        {
            ok(FALSE, "failed to cache tile %u at height %u\n", i + 1, height);
            break;
        }
        if (Count(RDPGFX_CMDID_EVICTCACHEENTRY, -1) != (i == capacity))
        {
            ok(FALSE, "wrong eviction count at tile %u, height %u, budget %u tiles\n", i + 1, height, capacity);
            break;
        }
    }
    EndSession(gfx);
}

START_TEST(GfxCacheBudget)
{
    CheckBudget(0, 6400, 34);
    CheckBudget(RDPGFX_CAPS_FLAG_SMALL_CACHE, 1024, 34);
    CheckBudget(RDPGFX_CAPS_FLAG_SMALL_CACHE, 1024, TILE);
}

/* Windows 11 sends console text with the ClearCodec bands layer; a lossy codec blurs it */
START_TEST(GfxClearBands)
{
    static const UINT32 first[] = { 0 }, second[] = { 1 };
    UINT32 i, firstLength = 0;
    RDP_GFX *gfx = StartSession(0);
    if (!gfx) return;

    PaintText(0, 0);
    ok(SendFrame(gfx, first, ARRAYSIZE(first)), "frame 1 failed\n");
    ok(Count(RDPGFX_CMDID_WIRETOSURFACE_2, -1) == 0, "a text tile went out with a progressive codec\n");
    for (i = 0; i < RecordCount; ++i)
        if (Records[i].Command == RDPGFX_CMDID_WIRETOSURFACE_1)
        {
            ok(Records[i].Codec == RDPGFX_CODECID_CLEARCODEC, "a text tile went out with codec %u\n", Records[i].Codec);
            firstLength = Records[i].Length;
        }
    ok(firstLength && firstLength < TILE * TILE, "a text tile of repeated glyphs took %lu bytes\n", (ULONG)firstLength);

    PaintText(1, 1);
    ok(SendFrame(gfx, second, ARRAYSIZE(second)), "frame 2 failed\n");
    ok(Count(RDPGFX_CMDID_WIRETOSURFACE_1, 1) == 1, "a text tile of known glyphs went out in %lu surface commands\n",
       (ULONG)Count(RDPGFX_CMDID_WIRETOSURFACE_1, 1));
    for (i = 0; i < RecordCount; ++i)
        if (Records[i].Command == RDPGFX_CMDID_WIRETOSURFACE_1 && Records[i].Left == TILE)
            ok(Records[i].Codec == RDPGFX_CODECID_CLEARCODEC && Records[i].Length < firstLength / 2,
               "the same glyph columns again took %lu bytes with codec %u, the first time %lu\n", (ULONG)Records[i].Length,
               Records[i].Codec, (ULONG)firstLength);

    EndSession(gfx);
}
