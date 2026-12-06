/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test the color the graphics pipeline sends for a tile of one color
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <stdlib.h>
#include <winpr/wtsapi.h>
#include <freerdp/server/rdpgfx.h>
#include <freerdp/codec/zgfx.h>
#include "gfx.h"

#define CAPS_ADVERTISE_BYTES 22
#define FRAME_ACKNOWLEDGE_BYTES 20
#define TILE 64
#define CAPACITY_BATCH 32
#define CAPACITY_WIDTH (CAPACITY_BATCH * TILE)
#define NORMAL_CACHE_TILES (100u * 1024 * 1024 / (TILE * TILE * sizeof(UINT32)))

static BYTE ChannelObject[4096];
static HANDLE ChannelEvent;
static BYTE Incoming[64];
static UINT32 IncomingSize;
static ZGFX_CONTEXT *Decompressor;
static BYTE FillPixel[4];
static UINT32 Fills;
static UINT32 CacheWrites, CacheReads, ProgressiveWrites;
static UINT32 CacheEvictions, CacheEvent, StoreEvent, EvictionEvent;
static UINT16 FirstStoredSlots[2], StoredSlot, ReadSlot, EvictedSlot;

static UINT16 GetUInt16(const BYTE *p)
{
    return p[0] | p[1] << 8;
}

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

static BOOL WINAPI FakeVirtualChannelWrite(HANDLE channel, PCHAR buffer, ULONG length, PULONG written)
{
    BYTE *data = NULL;
    UINT32 size = 0, offset = 0, pduLength;
    if (channel != ChannelObject) return FALSE;
    if (zgfx_decompress(Decompressor, (const BYTE *)buffer, length, &data, &size, 0) < 0) return FALSE;
    while (offset + 8 <= size)
    {
        UINT16 command = GetUInt16(data + offset);
        pduLength = data[offset + 4] | data[offset + 5] << 8 | data[offset + 6] << 16 | (UINT32)data[offset + 7] << 24;
        if (pduLength < 8 || pduLength > size - offset) break;
        if (command == RDPGFX_CMDID_SOLIDFILL && pduLength >= 14)
        {
            memcpy(FillPixel, data + offset + 10, sizeof(FillPixel));
            ++Fills;
        }
        if (command == RDPGFX_CMDID_SURFACETOCACHE && pduLength >= 28)
        {
            StoredSlot = GetUInt16(data + offset + 18);
            if (CacheWrites < ARRAYSIZE(FirstStoredSlots)) FirstStoredSlots[CacheWrites] = StoredSlot;
            ++CacheWrites;
            StoreEvent = ++CacheEvent;
        }
        if (command == RDPGFX_CMDID_CACHETOSURFACE && pduLength >= 14)
        {
            ReadSlot = GetUInt16(data + offset + 8);
            ++CacheReads;
        }
        if (command == RDPGFX_CMDID_EVICTCACHEENTRY && pduLength >= 10)
        {
            EvictedSlot = GetUInt16(data + offset + 8);
            ++CacheEvictions;
            EvictionEvent = ++CacheEvent;
        }
        if (command == RDPGFX_CMDID_WIRETOSURFACE_2) ++ProgressiveWrites;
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

static RDP_GFX *OpenGraphicsPipeline(UINT32 width, UINT32 height)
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
    ChannelEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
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
    PutUInt32(Incoming + 18, 0);
    IncomingSize = CAPS_ADVERTISE_BYTES;
    ok(GfxHandleMessages(gfx), "GfxHandleMessages failed\n");
    ok(GfxActive(gfx), "the pipeline is not active\n");
    ok(GfxResetSurface(gfx, width, height), "GfxResetSurface failed\n");
    return gfx;
}

static void CloseGraphicsPipeline(RDP_GFX *gfx)
{
    if (gfx) GfxFree(gfx);
    if (Decompressor) zgfx_context_free(Decompressor);
    if (ChannelEvent) CloseHandle(ChannelEvent);
}

/* A client that blends the fill color, as mstsc does, draws a fill with a zero XA byte black */
START_TEST(GfxSolidFill)
{
    static UINT32 Pixels[TILE * TILE];
    GFX_TILE tile = { 0, 0, TILE, TILE };
    RDP_GFX *gfx = OpenGraphicsPipeline(TILE, TILE);
    RECT refresh;
    UINT32 i;

    if (!gfx)
    {
        CloseGraphicsPipeline(gfx);
        return;
    }

    for (i = 0; i < ARRAYSIZE(Pixels); ++i)
        Pixels[i] = 0x00123456;
    Fills = 0;
    ok(GfxSendFrame(gfx, (const BYTE *)Pixels, TILE * 4, NULL, 0, &tile, 1, &refresh), "GfxSendFrame failed\n");
    ok(Fills == 1, "%lu solid fills for a tile of one color\n", (ULONG)Fills);
    ok(FillPixel[0] == 0x56 && FillPixel[1] == 0x34 && FillPixel[2] == 0x12, "fill color %02x %02x %02x\n",
       FillPixel[2], FillPixel[1], FillPixel[0]);
    ok(FillPixel[3] == 0xFF, "the XA byte of the fill color is 0x%02x\n", FillPixel[3]);

    CloseGraphicsPipeline(gfx);
}

START_TEST(GfxCacheReuse)
{
    static UINT32 Pixels[TILE * 3 * TILE];
    const GFX_TILE tiles[] = {{0, 0, TILE, TILE}, {TILE, 0, TILE, TILE}, {TILE * 2, 0, TILE, TILE}};
    RDP_GFX *gfx = OpenGraphicsPipeline(TILE * 3, TILE);
    UINT32 random = 0x13579BDF;
    UINT32 x, y;
    RECT refresh;

    if (!gfx)
    {
        CloseGraphicsPipeline(gfx);
        return;
    }

    for (y = 0; y < TILE; ++y)
    {
        UINT32 *row = Pixels + y * TILE * 3;
        for (x = 0; x < TILE; ++x)
        {
            random = random * 1664525u + 1013904223u;
            row[x] = row[x + TILE] = random & 0x00FFFFFF;
            row[x + TILE * 2] = row[x] ^ 0x00FFFFFF;
        }
    }

    CacheWrites = CacheReads = ProgressiveWrites = 0;
    ok(GfxSendFrame(gfx, (const BYTE *)Pixels, TILE * 3 * 4, NULL, 0, tiles, ARRAYSIZE(tiles), &refresh),
       "GfxSendFrame failed for the initial frame\n");
    ok(ProgressiveWrites == 1, "%lu progressive messages in the initial frame\n", (ULONG)ProgressiveWrites);
    ok(CacheWrites == 2, "%lu cache stores for two distinct tiles\n", (ULONG)CacheWrites);
    ok(CacheReads == 0, "%lu cache reads in the initial frame\n", (ULONG)CacheReads);

    CacheWrites = CacheReads = ProgressiveWrites = 0;
    ok(GfxSendFrame(gfx, (const BYTE *)Pixels, TILE * 3 * 4, NULL, 0, tiles, ARRAYSIZE(tiles), &refresh),
       "GfxSendFrame failed for the repeated frame\n");
    ok(CacheReads == ARRAYSIZE(tiles), "%lu cache reads for a repeated frame\n", (ULONG)CacheReads);
    ok(CacheWrites == 0 && ProgressiveWrites == 0, "%lu cache stores and %lu progressive messages in the repeated frame\n",
       (ULONG)CacheWrites, (ULONG)ProgressiveWrites);

    CloseGraphicsPipeline(gfx);
}

static void FillCacheFrame(UINT32 *pixels, UINT32 first, UINT32 count)
{
    UINT32 tile, x, y;

    for (tile = 0; tile < count; ++tile)
        for (y = 0; y < TILE; ++y)
            for (x = 0; x < TILE; ++x)
                pixels[y * CAPACITY_WIDTH + tile * TILE + x] =
                    x < TILE / 2 ? first + tile : 0x00FFFFFF;
}

static BOOL SendAcknowledgedFrame(RDP_GFX *gfx, const UINT32 *pixels, const GFX_TILE *tiles,
                                  UINT32 count, UINT32 frameId)
{
    RECT refresh;

    if (!GfxSendFrame(gfx, (const BYTE *)pixels, CAPACITY_WIDTH * sizeof(*pixels),
                      NULL, 0, tiles, count, &refresh))
        return FALSE;

    PutUInt16(Incoming, RDPGFX_CMDID_FRAMEACKNOWLEDGE);
    PutUInt16(Incoming + 2, 0);
    PutUInt32(Incoming + 4, FRAME_ACKNOWLEDGE_BYTES);
    PutUInt32(Incoming + 8, 0);
    PutUInt32(Incoming + 12, frameId);
    PutUInt32(Incoming + 16, frameId);
    IncomingSize = FRAME_ACKNOWLEDGE_BYTES;
    return GfxHandleMessages(gfx) && GfxFrameAllowed(gfx);
}

START_TEST(GfxCacheCapacity)
{
    static UINT32 Pixels[CAPACITY_WIDTH * TILE];
    GFX_TILE tiles[CAPACITY_BATCH];
    RDP_GFX *gfx = OpenGraphicsPipeline(CAPACITY_WIDTH, TILE);
    UINT32 first, i, frameId = 0;
    BOOL sent = TRUE;

    if (!gfx)
    {
        CloseGraphicsPipeline(gfx);
        return;
    }

    for (i = 0; i < ARRAYSIZE(tiles); ++i)
        tiles[i] = (GFX_TILE){ (UINT16)(i * TILE), 0, TILE, TILE };

    CacheWrites = CacheReads = CacheEvictions = CacheEvent = 0;
    for (first = 1; first <= NORMAL_CACHE_TILES; first += CAPACITY_BATCH)
    {
        UINT32 count = min(CAPACITY_BATCH, NORMAL_CACHE_TILES - first + 1);
        FillCacheFrame(Pixels, first, count);
        sent = SendAcknowledgedFrame(gfx, Pixels, tiles, count, ++frameId);
        if (!sent) break;
    }
    ok(sent, "Could not send and acknowledge the frame starting at tile %lu\n", (ULONG)first);
    if (!sent)
    {
        CloseGraphicsPipeline(gfx);
        return;
    }

    ok(CacheWrites == NORMAL_CACHE_TILES && CacheReads == 0 && CacheEvictions == 0,
       "At the cache limit, got %lu stores, %lu reads and %lu evictions\n",
       (ULONG)CacheWrites, (ULONG)CacheReads, (ULONG)CacheEvictions);

    FillCacheFrame(Pixels, 1, 1);
    ok(SendAcknowledgedFrame(gfx, Pixels, tiles, 1, ++frameId), "Could not read the first cached tile\n");
    ok(CacheReads == 1 && ReadSlot == FirstStoredSlots[0], "First tile did not reuse its original slot\n");

    FillCacheFrame(Pixels, NORMAL_CACHE_TILES + 1, 1);
    ok(SendAcknowledgedFrame(gfx, Pixels, tiles, 1, ++frameId), "Could not send a new tile at capacity\n");
    ok(CacheWrites == NORMAL_CACHE_TILES + 1 && CacheEvictions == 1,
       "Over the cache limit, got %lu stores and %lu evictions\n", (ULONG)CacheWrites, (ULONG)CacheEvictions);
    ok(EvictedSlot == FirstStoredSlots[1] && StoredSlot == EvictedSlot && EvictionEvent + 1 == StoreEvent,
       "Expected to evict the second slot before storing the new tile there\n");

    FillCacheFrame(Pixels, 1, 1);
    ok(SendAcknowledgedFrame(gfx, Pixels, tiles, 1, ++frameId), "Could not send the recently used tile\n");
    ok(CacheReads == 2 && ReadSlot == FirstStoredSlots[0] && CacheEvictions == 1,
       "The recently used tile was evicted\n");

    CloseGraphicsPipeline(gfx);
}
