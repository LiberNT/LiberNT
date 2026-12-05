/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Graphics pipeline (MS-RDPEGFX) output of the remote desktop
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <freerdp/channels/wtsvc.h>
#include <freerdp/codec/color.h>
#include <freerdp/codec/h264.h>
#include <freerdp/codec/progressive.h>
#include <freerdp/codec/region.h>
#include <freerdp/server/rdpgfx.h>
#include "gfx.h"
#include "clearenc.h"
#include "videodetect.h"
#include "tilekey.h"
#include "gfxcaps.h"

#define GFX_SURFACE_ID 0
#define GFX_TILE_SIZE 64
#define GFX_FRAMES_IN_FLIGHT 3
#define GFX_CACHE_BUCKETS 32768
#define GFX_CLEAR_BYTES (GFX_TILE_SIZE * GFX_TILE_SIZE * 4 + 64)
#define GFX_BANDS_BYTES (GFX_TILE_SIZE * GFX_TILE_SIZE * 8)
#define GFX_CACHE_SLOTS 25600
#define GFX_SMALL_CACHE_SLOTS 4096
#define GFX_CACHE_BYTES (100u * 1024 * 1024)
#define GFX_SMALL_CACHE_BYTES (16u * 1024 * 1024)
#define GFX_VIDEO_QP 25

typedef struct GFX_CACHE_ENTRY
{
    UINT64 Key;
    UINT32 Bytes;
    UINT16 HashNext, Newer, Older;
    BOOL Used;
} GFX_CACHE_ENTRY;

typedef struct GFX_TILE_STATE
{
    UINT64 Key;
    UINT32 Changed, Encoded;
    BOOL Known;
} GFX_TILE_STATE;

struct RDP_GFX
{
    RdpgfxServerContext *Context;
    GFX_LOG Log;
    UINT32 ChannelId;
    BOOL Opened, Active, Declined, SurfaceCreated;
    RDPGFX_CAPSET CapSet;
    UINT32 Width, Height;
    UINT32 NextFrameId, LastAckedFrameId;
    BOOL AckSuspended;
    PROGRESSIVE_CONTEXT *Progressive;
    UINT32 ProgressiveContextId;
    GFX_TILE *Pending;
    UINT32 PendingCapacity;
    GFX_TILE_STATE *Tiles;
    UINT32 Columns, Rows;
    UINT32 *Candidates, CandidateCount;
    UINT32 *FrameEncoded, FrameEncodedCount;
    UINT32 *Duplicates, *DuplicateSources, DuplicateCount;
    BYTE *Encoded, *Clear, *BandsData;
    CLEAR_BANDS *Bands;
    BYTE ClearSequence;
    GFX_CACHE_ENTRY *Cache;
    UINT16 *Buckets, *FreeSlots;
    UINT16 CacheSlots, NextFreeSlot, FreeCount, Newest, Oldest;
    UINT32 CacheBytes, CacheLimit;
    TILE_KEY_SECRET KeySecret;
    BOOL H264Enabled;
    H264_CONTEXT *H264;
    VIDEO_TRACKER Video;
    UINT32 VideoFrames;
    ULONGLONG VideoBytes;
};

static UINT CapsAdvertise(RdpgfxServerContext *context, const RDPGFX_CAPS_ADVERTISE_PDU *pdu)
{
    RDP_GFX *gfx = context->custom;
    RDPGFX_CAPS_CONFIRM_PDU confirm = {0};
    UINT error;
    if (!GfxChooseCaps(pdu->capsSets, pdu->capsSetCount, &gfx->CapSet))
    {
        gfx->Log("Client offered no graphics pipeline version this server knows");
        gfx->Declined = TRUE;
        return CHANNEL_RC_UNSUPPORTED_VERSION;
    }
    confirm.capsSet = &gfx->CapSet;
    error = context->CapsConfirm(context, &confirm);
    if (error != CHANNEL_RC_OK) return error;
    gfx->Active = TRUE;
    gfx->SurfaceCreated = FALSE;
    gfx->ClearSequence = 0;
    ClearBandsReset(gfx->Bands);
    memset(gfx->Cache, 0, (GFX_CACHE_SLOTS + 1) * sizeof(*gfx->Cache));
    memset(gfx->Buckets, 0, GFX_CACHE_BUCKETS * sizeof(*gfx->Buckets));
    gfx->NextFreeSlot = 1;
    gfx->FreeCount = 0;
    gfx->Newest = gfx->Oldest = 0;
    gfx->CacheBytes = 0;
    if ((gfx->CapSet.flags & (RDPGFX_CAPS_FLAG_THINCLIENT | RDPGFX_CAPS_FLAG_SMALL_CACHE)) ||
        gfx->CapSet.version == RDPGFX_CAPVERSION_103)
    {
        gfx->CacheSlots = GFX_SMALL_CACHE_SLOTS;
        gfx->CacheLimit = GFX_SMALL_CACHE_BYTES;
    }
    else
    {
        gfx->CacheSlots = GFX_CACHE_SLOTS;
        gfx->CacheLimit = GFX_CACHE_BYTES;
    }
    gfx->Log("Graphics pipeline version 0x%08lx flags 0x%08lx", (ULONG)gfx->CapSet.version, (ULONG)gfx->CapSet.flags);
    return CHANNEL_RC_OK;
}

static UINT FrameAcknowledge(RdpgfxServerContext *context, const RDPGFX_FRAME_ACKNOWLEDGE_PDU *pdu)
{
    RDP_GFX *gfx = context->custom;
    if (pdu->frameId <= gfx->NextFrameId && pdu->frameId > gfx->LastAckedFrameId) gfx->LastAckedFrameId = pdu->frameId;
    gfx->AckSuspended = pdu->queueDepth == SUSPEND_FRAME_ACKNOWLEDGEMENT;
    return CHANNEL_RC_OK;
}

static BOOL ChannelIdAssigned(RdpgfxServerContext *context, UINT32 channelId)
{
    ((RDP_GFX *)context->custom)->ChannelId = channelId;
    return TRUE;
}

RDP_GFX *GfxCreate(HANDLE vcm, rdpContext *rdp, GFX_LOG log, BOOL h264)
{
    RDP_GFX *gfx = calloc(1, sizeof(*gfx));
    if (!gfx) return NULL;
    gfx->Log = log;
    gfx->H264Enabled = h264;
    gfx->Context = rdpgfx_server_context_new(vcm);
    gfx->Progressive = progressive_context_new(TRUE);
    gfx->Encoded = malloc(GFX_TILE_SIZE * GFX_TILE_SIZE * 4 + 2);
    gfx->Clear = malloc(GFX_CLEAR_BYTES);
    gfx->BandsData = malloc(GFX_BANDS_BYTES);
    gfx->Bands = ClearBandsCreate();
    gfx->Cache = calloc(GFX_CACHE_SLOTS + 1, sizeof(*gfx->Cache));
    gfx->Buckets = calloc(GFX_CACHE_BUCKETS, sizeof(*gfx->Buckets));
    gfx->FreeSlots = calloc(GFX_CACHE_SLOTS, sizeof(*gfx->FreeSlots));
    if (!gfx->Context || !gfx->Progressive || !gfx->Encoded || !gfx->Clear || !gfx->BandsData || !gfx->Bands || !gfx->Cache || !gfx->Buckets || !gfx->FreeSlots ||
        !TileKeySecret(&gfx->KeySecret))
    {
        GfxFree(gfx);
        return NULL;
    }
    gfx->Context->custom = gfx;
    gfx->Context->rdpcontext = rdp;
    gfx->Context->CapsAdvertise = CapsAdvertise;
    gfx->Context->FrameAcknowledge = FrameAcknowledge;
    gfx->Context->ChannelIdAssigned = ChannelIdAssigned;
    if (!gfx->Context->Initialize(gfx->Context, TRUE))
    {
        GfxFree(gfx);
        return NULL;
    }
    return gfx;
}

void GfxFree(RDP_GFX *gfx)
{
    if (!gfx) return;
    if (gfx->Context)
    {
        if (gfx->Opened) (void)gfx->Context->Close(gfx->Context);
        rdpgfx_server_context_free(gfx->Context);
    }
    progressive_context_free(gfx->Progressive);
    h264_context_free(gfx->H264);
    VideoTrackerFree(&gfx->Video);
    free(gfx->Pending);
    free(gfx->Tiles);
    free(gfx->Candidates);
    free(gfx->FrameEncoded);
    free(gfx->Duplicates);
    free(gfx->DuplicateSources);
    free(gfx->Encoded);
    free(gfx->Clear);
    free(gfx->BandsData);
    ClearBandsFree(gfx->Bands);
    free(gfx->Cache);
    free(gfx->Buckets);
    free(gfx->FreeSlots);
    free(gfx);
}

BOOL GfxOpen(RDP_GFX *gfx)
{
    if (gfx->Opened) return TRUE;
    gfx->Opened = gfx->Context->Open(gfx->Context);
    if (!gfx->Opened) gfx->Log("Cannot open the graphics pipeline channel");
    return gfx->Opened;
}

UINT32 GfxChannelId(const RDP_GFX *gfx)
{
    return gfx->ChannelId;
}

BOOL GfxChannelCreated(RDP_GFX *gfx, INT32 status)
{
    if (status >= 0) return TRUE;
    gfx->Log("Client declined the graphics pipeline channel status=%ld", (long)status);
    gfx->Declined = TRUE;
    return TRUE;
}

HANDLE GfxEventHandle(const RDP_GFX *gfx)
{
    return gfx->Opened ? rdpgfx_server_get_event_handle(gfx->Context) : NULL;
}

BOOL GfxHandleMessages(RDP_GFX *gfx)
{
    UINT error;
    if (!gfx->Opened) return TRUE;
    error = rdpgfx_server_handle_messages(gfx->Context);
    if (error == CHANNEL_RC_OK || error == ERROR_NO_DATA) return TRUE;
    gfx->Log("Graphics pipeline channel failed error=%lu", (ULONG)error);
    return FALSE;
}

BOOL GfxActive(const RDP_GFX *gfx)
{
    return gfx && gfx->Active;
}

BOOL GfxNegotiating(const RDP_GFX *gfx)
{
    return gfx && gfx->Opened && !gfx->Active && !gfx->Declined;
}

BOOL GfxSurfaceReady(const RDP_GFX *gfx, UINT32 width, UINT32 height)
{
    return gfx->SurfaceCreated && gfx->Width == width && gfx->Height == height;
}

static BOOL ResetTiles(RDP_GFX *gfx, UINT32 width, UINT32 height)
{
    UINT32 count = ((width + GFX_TILE_SIZE - 1) / GFX_TILE_SIZE) * ((height + GFX_TILE_SIZE - 1) / GFX_TILE_SIZE);
    free(gfx->Tiles);
    free(gfx->Candidates);
    free(gfx->FrameEncoded);
    free(gfx->Duplicates);
    free(gfx->DuplicateSources);
    gfx->Tiles = calloc(count, sizeof(*gfx->Tiles));
    gfx->Candidates = calloc(count, sizeof(*gfx->Candidates));
    gfx->FrameEncoded = calloc(count, sizeof(*gfx->FrameEncoded));
    gfx->Duplicates = calloc(count, sizeof(*gfx->Duplicates));
    gfx->DuplicateSources = calloc(count, sizeof(*gfx->DuplicateSources));
    gfx->CandidateCount = gfx->FrameEncodedCount = gfx->DuplicateCount = 0;
    gfx->Columns = gfx->Rows = 0;
    if (!gfx->Tiles || !gfx->Candidates || !gfx->FrameEncoded || !gfx->Duplicates || !gfx->DuplicateSources) return FALSE;
    gfx->Columns = (width + GFX_TILE_SIZE - 1) / GFX_TILE_SIZE;
    gfx->Rows = (height + GFX_TILE_SIZE - 1) / GFX_TILE_SIZE;
    return TRUE;
}

BOOL GfxResetSurface(RDP_GFX *gfx, UINT32 width, UINT32 height)
{
    RdpgfxServerContext *context = gfx->Context;
    RDPGFX_RESET_GRAPHICS_PDU reset = {0};
    RDPGFX_CREATE_SURFACE_PDU create = {0};
    MONITOR_DEF monitor = {0};
    assert(gfx->Active && width && height && width <= 0xFFFF && height <= 0xFFFF);
    if (gfx->SurfaceCreated)
    {
        RDPGFX_DELETE_SURFACE_PDU remove = {0};
        remove.surfaceId = GFX_SURFACE_ID;
        if (context->DeleteSurface(context, &remove) != CHANNEL_RC_OK) return FALSE;
        gfx->SurfaceCreated = FALSE;
    }
    monitor.right = (INT32)width - 1;
    monitor.bottom = (INT32)height - 1;
    monitor.flags = MONITOR_PRIMARY;
    reset.width = width;
    reset.height = height;
    reset.monitorCount = 1;
    reset.monitorDefArray = &monitor;
    if (context->ResetGraphics(context, &reset) != CHANNEL_RC_OK) return FALSE;
    create.surfaceId = GFX_SURFACE_ID;
    create.width = (UINT16)width;
    create.height = (UINT16)height;
    create.pixelFormat = GFX_PIXEL_FORMAT_XRGB_8888;
    if (context->CreateSurface(context, &create) != CHANNEL_RC_OK) return FALSE;
    if (!ResetTiles(gfx, width, height)) return FALSE;
    if (gfx->CapSet.version >= RDPGFX_CAPVERSION_107 && !(gfx->CapSet.flags & RDPGFX_CAPS_FLAG_SCALEDMAP_DISABLE))
    {
        RDPGFX_MAP_SURFACE_TO_SCALED_OUTPUT_PDU map = {0};
        map.surfaceId = GFX_SURFACE_ID;
        map.targetWidth = width;
        map.targetHeight = height;
        if (context->MapSurfaceToScaledOutput(context, &map) != CHANNEL_RC_OK) return FALSE;
    }
    else
    {
        RDPGFX_MAP_SURFACE_TO_OUTPUT_PDU map = {0};
        map.surfaceId = GFX_SURFACE_ID;
        if (context->MapSurfaceToOutput(context, &map) != CHANNEL_RC_OK) return FALSE;
    }
    gfx->Width = width;
    gfx->Height = height;
    gfx->SurfaceCreated = TRUE;
    h264_context_free(gfx->H264);
    gfx->H264 = NULL;
    VideoTrackerFree(&gfx->Video);
    if (gfx->H264Enabled && !VideoTrackerReset(&gfx->Video, width, height)) gfx->Log("Cannot track video regions");
    gfx->LastAckedFrameId = gfx->NextFrameId;
    return TRUE;
}

BOOL GfxFrameAllowed(const RDP_GFX *gfx)
{
    return gfx->AckSuspended || gfx->NextFrameId - gfx->LastAckedFrameId <= GFX_FRAMES_IN_FLIGHT;
}

static UINT32 FrameTimestamp(void)
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    return ((UINT32)now.wHour << 22) | ((UINT32)now.wMinute << 16) | ((UINT32)now.wSecond << 10) | now.wMilliseconds;
}

static UINT64 TileKey(const RDP_GFX *gfx, const BYTE *pixels, UINT32 stride, const GFX_TILE *tile)
{
    return TileKeyOf(&gfx->KeySecret, pixels, stride, tile->Left, tile->Top, tile->Width, tile->Height);
}

static BOOL TileSolid(const BYTE *pixels, UINT32 stride, const GFX_TILE *tile, UINT32 *color)
{
    UINT32 x, y, first = *(const UINT32 *)(pixels + (size_t)tile->Top * stride + (size_t)tile->Left * 4) & 0x00FFFFFF;
    for (y = 0; y < tile->Height; ++y)
    {
        const UINT32 *row = (const UINT32 *)(pixels + (size_t)(tile->Top + y) * stride + (size_t)tile->Left * 4);
        for (x = 0; x < tile->Width; ++x)
            if ((row[x] & 0x00FFFFFF) != first) return FALSE;
    }
    *color = first;
    return TRUE;
}

static UINT16 *CacheBucket(RDP_GFX *gfx, UINT64 key)
{
    return &gfx->Buckets[(key ^ (key >> 29)) & (GFX_CACHE_BUCKETS - 1)];
}

static void CacheUnlink(RDP_GFX *gfx, UINT16 slot)
{
    GFX_CACHE_ENTRY *entry = &gfx->Cache[slot];
    if (entry->Newer) gfx->Cache[entry->Newer].Older = entry->Older; else gfx->Newest = entry->Older;
    if (entry->Older) gfx->Cache[entry->Older].Newer = entry->Newer; else gfx->Oldest = entry->Newer;
    entry->Newer = entry->Older = 0;
}

static void CacheLinkNewest(RDP_GFX *gfx, UINT16 slot)
{
    GFX_CACHE_ENTRY *entry = &gfx->Cache[slot];
    assert(entry->Used && !entry->Newer && !entry->Older && gfx->Newest != slot && gfx->Oldest != slot);
    entry->Older = gfx->Newest;
    if (gfx->Newest) gfx->Cache[gfx->Newest].Newer = slot;
    gfx->Newest = slot;
    if (!gfx->Oldest) gfx->Oldest = slot;
}

static void CacheTouch(RDP_GFX *gfx, UINT16 slot)
{
    assert(gfx->Cache[slot].Used);
    if (gfx->Newest == slot) return;
    CacheUnlink(gfx, slot);
    CacheLinkNewest(gfx, slot);
}

static UINT16 CacheFind(RDP_GFX *gfx, UINT64 key)
{
    UINT16 slot = *CacheBucket(gfx, key);
    while (slot && gfx->Cache[slot].Key != key) slot = gfx->Cache[slot].HashNext;
    return slot;
}

static BOOL CacheEvict(RDP_GFX *gfx)
{
    RDPGFX_EVICT_CACHE_ENTRY_PDU evict = {0};
    UINT16 slot = gfx->Oldest, *link;
    GFX_CACHE_ENTRY *entry = &gfx->Cache[slot];
    assert(slot && entry->Used);
    for (link = CacheBucket(gfx, entry->Key); *link != slot; link = &gfx->Cache[*link].HashNext) assert(*link);
    *link = entry->HashNext;
    CacheUnlink(gfx, slot);
    gfx->CacheBytes -= entry->Bytes;
    memset(entry, 0, sizeof(*entry));
    assert(gfx->FreeCount < gfx->CacheSlots);
    gfx->FreeSlots[gfx->FreeCount++] = slot;
    evict.cacheSlot = slot;
    return gfx->Context->EvictCacheEntry(gfx->Context, &evict) == CHANNEL_RC_OK;
}

static BOOL CacheStore(RDP_GFX *gfx, UINT64 key, const GFX_TILE *tile)
{
    RDPGFX_SURFACE_TO_CACHE_PDU store = {0};
    UINT32 bytes = (UINT32)tile->Width * tile->Height * 4;
    UINT16 slot, *bucket;
    GFX_CACHE_ENTRY *entry;
    slot = CacheFind(gfx, key);
    if (slot)
    {
        CacheTouch(gfx, slot);
        return TRUE;
    }
    while (gfx->Oldest && (gfx->CacheBytes + bytes > gfx->CacheLimit || (!gfx->FreeCount && gfx->NextFreeSlot > gfx->CacheSlots)))
        if (!CacheEvict(gfx)) return FALSE;
    if (gfx->FreeCount) slot = gfx->FreeSlots[--gfx->FreeCount];
    else slot = gfx->NextFreeSlot++;
    assert(slot && slot <= gfx->CacheSlots && !gfx->Cache[slot].Used && gfx->CacheBytes + bytes <= gfx->CacheLimit);
    entry = &gfx->Cache[slot];
    bucket = CacheBucket(gfx, key);
    entry->Key = key;
    entry->Bytes = bytes;
    entry->Used = TRUE;
    entry->HashNext = *bucket;
    *bucket = slot;
    gfx->CacheBytes += bytes;
    CacheLinkNewest(gfx, slot);
    store.surfaceId = GFX_SURFACE_ID;
    store.cacheKey = key;
    store.cacheSlot = slot;
    store.rectSrc.left = tile->Left;
    store.rectSrc.top = tile->Top;
    store.rectSrc.right = (UINT16)(tile->Left + tile->Width);
    store.rectSrc.bottom = (UINT16)(tile->Top + tile->Height);
    return gfx->Context->SurfaceToCache(gfx->Context, &store) == CHANNEL_RC_OK;
}

static BOOL SendCachedTile(RDP_GFX *gfx, UINT16 slot, const GFX_TILE *tile)
{
    RDPGFX_CACHE_TO_SURFACE_PDU copy = {0};
    RDPGFX_POINT16 point;
    CacheTouch(gfx, slot);
    point.x = tile->Left;
    point.y = tile->Top;
    copy.cacheSlot = slot;
    copy.surfaceId = GFX_SURFACE_ID;
    copy.destPtsCount = 1;
    copy.destPts = &point;
    return gfx->Context->CacheToSurface(gfx->Context, &copy) == CHANNEL_RC_OK;
}

static BOOL SendSolidTile(RDP_GFX *gfx, UINT32 color, const GFX_TILE *tile)
{
    RDPGFX_SOLID_FILL_PDU fill = {0};
    RECTANGLE_16 rect;
    rect.left = tile->Left;
    rect.top = tile->Top;
    rect.right = (UINT16)(tile->Left + tile->Width);
    rect.bottom = (UINT16)(tile->Top + tile->Height);
    fill.surfaceId = GFX_SURFACE_ID;
    fill.fillPixel.B = (BYTE)color;
    fill.fillPixel.G = (BYTE)(color >> 8);
    fill.fillPixel.R = (BYTE)(color >> 16);
    /* MS-RDPEGFX 2.2.1.3 has XA ignored on an XRGB surface, but mstsc draws a fill with XA 0 black */
    fill.fillPixel.XA = 0xFF;
    fill.fillRectCount = 1;
    fill.fillRects = &rect;
    return gfx->Context->SolidFill(gfx->Context, &fill) == CHANNEL_RC_OK;
}

static BOOL SendClearTile(RDP_GFX *gfx, const BYTE *pixels, UINT32 stride, const GFX_TILE *tile, BOOL *sent)
{
    RDPGFX_SURFACE_COMMAND command = {0};
    const BYTE *origin = pixels + (size_t)tile->Top * stride + (size_t)tile->Left * 4;
    UINT32 rlexSize = 0, residualSize = 0, bandsSize = 0, limit = (UINT32)tile->Width * tile->Height * 3 / 2;
    BOOL rlex, residual, bands;
    *sent = FALSE;
    rlex = ClearPaletteSize(origin, stride, tile->Width, tile->Height, CLEAR_MAX_PALETTE) <= CLEAR_MAX_PALETTE &&
           ClearEncode(gfx->ClearSequence, ClearRlex, origin, stride, tile->Width, tile->Height,
                       gfx->Clear, GFX_CLEAR_BYTES, &rlexSize);
    residual = ClearEncode(gfx->ClearSequence, ClearResidual, origin, stride, tile->Width, tile->Height,
                           gfx->Encoded, GFX_TILE_SIZE * GFX_TILE_SIZE * 4 + 2, &residualSize);
    bands = ClearEncodeBands(gfx->Bands, gfx->ClearSequence, origin, stride, tile->Width, tile->Height, tile->Top,
                             gfx->BandsData, GFX_BANDS_BYTES, &bandsSize);
    if (!rlex && residual && residualSize > limit) residual = FALSE;
    if (bands && ((rlex && rlexSize <= bandsSize) || (residual && residualSize <= bandsSize) || (!rlex && bandsSize > limit)))
    {
        ClearBandsRollback(gfx->Bands);
        bands = FALSE;
    }
    if (!rlex && !residual && !bands) return TRUE;
    command.surfaceId = GFX_SURFACE_ID;
    command.codecId = RDPGFX_CODECID_CLEARCODEC;
    command.format = PIXEL_FORMAT_BGRX32;
    command.left = tile->Left;
    command.top = tile->Top;
    command.right = (UINT32)tile->Left + tile->Width;
    command.bottom = (UINT32)tile->Top + tile->Height;
    command.width = tile->Width;
    command.height = tile->Height;
    if (bands) { command.data = gfx->BandsData; command.length = bandsSize; }
    else if (rlex && (!residual || rlexSize <= residualSize)) { command.data = gfx->Clear; command.length = rlexSize; }
    else { command.data = gfx->Encoded; command.length = residualSize; }
    if (bands) ClearBandsCommit(gfx->Bands);
    if (gfx->Context->SurfaceCommand(gfx->Context, &command) != CHANNEL_RC_OK) return FALSE;
    ++gfx->ClearSequence;
    *sent = TRUE;
    return TRUE;
}

static UINT32 TileIndex(const RDP_GFX *gfx, UINT32 left, UINT32 top)
{
    assert(left < gfx->Width && top < gfx->Height);
    return top / GFX_TILE_SIZE * gfx->Columns + left / GFX_TILE_SIZE;
}

static GFX_TILE WholeTile(const RDP_GFX *gfx, UINT32 index)
{
    GFX_TILE whole;
    assert(index < gfx->Columns * gfx->Rows);
    whole.Left = (UINT16)(index % gfx->Columns * GFX_TILE_SIZE);
    whole.Top = (UINT16)(index / gfx->Columns * GFX_TILE_SIZE);
    whole.Width = (UINT16)min(GFX_TILE_SIZE, gfx->Width - whole.Left);
    whole.Height = (UINT16)min(GFX_TILE_SIZE, gfx->Height - whole.Top);
    return whole;
}

static void MarkChanged(RDP_GFX *gfx, const RECT *rect, BOOL lost)
{
    UINT32 x, y;
    assert(rect->left >= 0 && rect->top >= 0 && rect->left < rect->right && rect->top < rect->bottom &&
           (UINT32)rect->right <= gfx->Width && (UINT32)rect->bottom <= gfx->Height);
    for (y = (UINT32)rect->top / GFX_TILE_SIZE; y * GFX_TILE_SIZE < (UINT32)rect->bottom; ++y)
        for (x = (UINT32)rect->left / GFX_TILE_SIZE; x * GFX_TILE_SIZE < (UINT32)rect->right; ++x)
        {
            GFX_TILE_STATE *state = &gfx->Tiles[y * gfx->Columns + x];
            state->Changed = gfx->NextFrameId;
            if (lost) state->Known = FALSE;
        }
}

static BOOL StoreCandidates(RDP_GFX *gfx)
{
    UINT32 i;
    for (i = 0; i < gfx->CandidateCount; ++i)
    {
        const GFX_TILE_STATE *state = &gfx->Tiles[gfx->Candidates[i]];
        GFX_TILE whole;
        assert(state->Encoded < gfx->NextFrameId);
        if (state->Changed == gfx->NextFrameId || !state->Known || CacheFind(gfx, state->Key)) continue;
        whole = WholeTile(gfx, gfx->Candidates[i]);
        if (!CacheStore(gfx, state->Key, &whole)) return FALSE;
    }
    gfx->CandidateCount = 0;
    return TRUE;
}

static BOOL FindEncoded(const RDP_GFX *gfx, UINT64 key, UINT32 index, UINT32 *source)
{
    UINT32 i;
    for (i = 0; i < gfx->FrameEncodedCount; ++i)
    {
        const GFX_TILE_STATE *state = &gfx->Tiles[gfx->FrameEncoded[i]];
        if (gfx->FrameEncoded[i] != index && state->Known && state->Key == key)
        {
            *source = gfx->FrameEncoded[i];
            return TRUE;
        }
    }
    return FALSE;
}

static void MarkEncoded(RDP_GFX *gfx, UINT32 index)
{
    GFX_TILE_STATE *state = &gfx->Tiles[index];
    if (state->Encoded == gfx->NextFrameId) return;
    state->Encoded = gfx->NextFrameId;
    assert(gfx->FrameEncodedCount < gfx->Columns * gfx->Rows && gfx->CandidateCount < gfx->Columns * gfx->Rows);
    gfx->FrameEncoded[gfx->FrameEncodedCount++] = index;
    gfx->Candidates[gfx->CandidateCount++] = index;
}

static BOOL SendDuplicates(RDP_GFX *gfx)
{
    UINT32 i;
    for (i = 0; i < gfx->DuplicateCount; ++i)
    {
        UINT64 key = gfx->Tiles[gfx->Duplicates[i]].Key;
        GFX_TILE whole = WholeTile(gfx, gfx->DuplicateSources[i]);
        UINT16 slot = CacheFind(gfx, key);
        assert(gfx->Tiles[gfx->DuplicateSources[i]].Key == key);
        if (!slot)
        {
            if (!CacheStore(gfx, key, &whole)) return FALSE;
            slot = CacheFind(gfx, key);
        }
        assert(slot);
        whole = WholeTile(gfx, gfx->Duplicates[i]);
        if (!SendCachedTile(gfx, slot, &whole)) return FALSE;
    }
    gfx->DuplicateCount = 0;
    return TRUE;
}

static BOOL SendTile(RDP_GFX *gfx, const BYTE *pixels, UINT32 stride, const GFX_TILE *tile, UINT32 *pending)
{
    UINT32 color, index, source;
    UINT64 key;
    UINT16 slot;
    BOOL sent, exact;
    GFX_TILE whole;
    GFX_TILE_STATE *state;
    index = TileIndex(gfx, tile->Left, tile->Top);
    whole = WholeTile(gfx, index);
    assert(tile->Left + tile->Width <= whole.Left + whole.Width && tile->Top + tile->Height <= whole.Top + whole.Height);
    state = &gfx->Tiles[index];
    exact = state->Known || (tile->Width == whole.Width && tile->Height == whole.Height);
    key = TileKey(gfx, pixels, stride, &whole);
    state->Key = key;
    state->Known = TRUE;
    slot = CacheFind(gfx, key);
    if (slot) return SendCachedTile(gfx, slot, &whole);
    if (FindEncoded(gfx, key, index, &source))
    {
        assert(gfx->DuplicateCount < gfx->Columns * gfx->Rows);
        gfx->Duplicates[gfx->DuplicateCount] = index;
        gfx->DuplicateSources[gfx->DuplicateCount++] = source;
        return TRUE;
    }
    if (TileSolid(pixels, stride, tile, &color))
    {
        state->Known = exact;
        return SendSolidTile(gfx, color, tile);
    }
    if (!SendClearTile(gfx, pixels, stride, tile, &sent)) return FALSE;
    if (!sent)
    {
        assert(*pending < gfx->PendingCapacity);
        gfx->Pending[(*pending)++] = whole;
    }
    else state->Known = exact;
    if (state->Known) MarkEncoded(gfx, index);
    return TRUE;
}

static BOOL SendProgressiveTiles(RDP_GFX *gfx, const BYTE *pixels, UINT32 stride, UINT32 count)
{
    RDPGFX_SURFACE_COMMAND command = {0};
    RDPGFX_DELETE_ENCODING_CONTEXT_PDU remove = {0};
    REGION16 region;
    UINT32 i;
    INT32 status;
    BOOL ok = TRUE;
    if (!count) return TRUE;
    region16_init(&region);
    for (i = 0; ok && i < count; ++i)
    {
        RECTANGLE_16 rect;
        const GFX_TILE *tile = &gfx->Pending[i];
        assert(tile->Left % GFX_TILE_SIZE == 0 && tile->Top % GFX_TILE_SIZE == 0);
        rect.left = tile->Left;
        rect.top = tile->Top;
        rect.right = (UINT16)(tile->Left + tile->Width);
        rect.bottom = (UINT16)(tile->Top + tile->Height);
        ok = region16_union_rect(&region, &region, &rect);
    }
    status = ok ? progressive_compress(gfx->Progressive, pixels, stride * gfx->Height, PIXEL_FORMAT_BGRX32, gfx->Width,
                                       gfx->Height, stride, &region, &command.data, &command.length) : -1;
    region16_uninit(&region);
    if (status < 0)
    {
        gfx->Log("Progressive encoding of %lu tiles failed: %ld", (ULONG)count, (long)status);
        return FALSE;
    }
    if (status > 0)
    {
        /* TODO: send the tiles in several progressive passes, as Windows 11 does, instead of one full-quality pass */
        gfx->ProgressiveContextId = gfx->ProgressiveContextId % 2 + 1;
        command.surfaceId = GFX_SURFACE_ID;
        command.codecId = RDPGFX_CODECID_CAPROGRESSIVE;
        command.contextId = gfx->ProgressiveContextId;
        command.format = PIXEL_FORMAT_BGRX32;
        if (gfx->Context->SurfaceCommand(gfx->Context, &command) != CHANNEL_RC_OK) return FALSE;
        remove.surfaceId = GFX_SURFACE_ID;
        remove.codecContextId = gfx->ProgressiveContextId;
        if (gfx->Context->DeleteEncodingContext(gfx->Context, &remove) != CHANNEL_RC_OK) return FALSE;
    }
    return TRUE;
}

static BOOL ReservePending(RDP_GFX *gfx, UINT32 count)
{
    GFX_TILE *tiles;
    if (count <= gfx->PendingCapacity) return TRUE;
    tiles = realloc(gfx->Pending, (size_t)count * sizeof(*tiles));
    if (!tiles) return FALSE;
    gfx->Pending = tiles;
    gfx->PendingCapacity = count;
    return TRUE;
}

static BOOL SendMove(RDP_GFX *gfx, const FRAME_MOVE *move)
{
    RDPGFX_SURFACE_TO_SURFACE_PDU copy = {0};
    RDPGFX_POINT16 point;
    assert(move->Dest.left >= 0 && move->Dest.right <= (LONG)gfx->Width);
    assert(move->Dest.top >= 0 && move->Dest.bottom <= (LONG)gfx->Height);
    copy.surfaceIdSrc = copy.surfaceIdDest = GFX_SURFACE_ID;
    copy.rectSrc.left = (UINT16)move->SourceLeft;
    copy.rectSrc.top = (UINT16)move->SourceTop;
    copy.rectSrc.right = (UINT16)(move->SourceLeft + move->Dest.right - move->Dest.left);
    copy.rectSrc.bottom = (UINT16)(move->SourceTop + move->Dest.bottom - move->Dest.top);
    point.x = (UINT16)move->Dest.left;
    point.y = (UINT16)move->Dest.top;
    copy.destPtsCount = 1;
    copy.destPts = &point;
    return gfx->Context->SurfaceToSurface(gfx->Context, &copy) == CHANNEL_RC_OK;
}

static BOOL VideoAllowed(const RDP_GFX *gfx)
{
    if (!gfx->H264Enabled || !gfx->Video.First) return FALSE;
    if (gfx->CapSet.version == RDPGFX_CAPVERSION_81) return (gfx->CapSet.flags & RDPGFX_CAPS_FLAG_AVC420_ENABLED) != 0;
    return gfx->CapSet.version >= RDPGFX_CAPVERSION_10 && !(gfx->CapSet.flags & RDPGFX_CAPS_FLAG_AVC_DISABLED);
}

static BOOL StartVideoEncoder(RDP_GFX *gfx, UINT32 width, UINT32 height)
{
    h264_context_free(gfx->H264);
    gfx->H264 = h264_context_new(TRUE);
    if (gfx->H264 && h264_context_reset(gfx->H264, width, height) &&
        h264_context_set_option(gfx->H264, H264_CONTEXT_OPTION_USAGETYPE, H264_SCREEN_CONTENT_REAL_TIME) &&
        h264_context_set_option(gfx->H264, H264_CONTEXT_OPTION_RATECONTROL, H264_RATECONTROL_CQP) &&
        h264_context_set_option(gfx->H264, H264_CONTEXT_OPTION_QP, GFX_VIDEO_QP) &&
        h264_context_set_option(gfx->H264, H264_CONTEXT_OPTION_FRAMERATE, 30))
        return TRUE;
    gfx->Log("The H.264 encoder is not available; video regions are sent as tiles");
    h264_context_free(gfx->H264);
    gfx->H264 = NULL;
    gfx->H264Enabled = FALSE;
    return FALSE;
}

static BOOL SendVideo(RDP_GFX *gfx, const BYTE *pixels, UINT32 stride, BOOL *sent)
{
    const RECT *region = &gfx->Video.Region;
    RECTANGLE_16 rect;
    RDPGFX_AVC420_BITMAP_STREAM stream = {0};
    RDPGFX_SURFACE_COMMAND command = {0};
    INT32 status;
    BOOL ok;
    *sent = FALSE;
    assert(gfx->Video.Active && region->left < region->right && region->top < region->bottom &&
           (UINT32)region->right <= gfx->Width && (UINT32)region->bottom <= gfx->Height);
    if (!gfx->H264 && !StartVideoEncoder(gfx, gfx->Width, gfx->Height)) return TRUE;
    rect.left = (UINT16)region->left;
    rect.top = (UINT16)region->top;
    rect.right = (UINT16)region->right;
    rect.bottom = (UINT16)region->bottom;
    status = avc420_compress(gfx->H264, pixels, PIXEL_FORMAT_BGRX32, stride, gfx->Width, gfx->Height, &rect,
                             &stream.data, &stream.length, &stream.meta);
    if (status < 0)
    {
        gfx->Log("H.264 encoding of (%ld,%ld)-(%ld,%ld) failed: %ld", region->left, region->top, region->right,
                 region->bottom, (long)status);
        return FALSE;
    }
    *sent = TRUE;
    if (!status || !stream.meta.numRegionRects)
    {
        free_h264_metablock(&stream.meta);
        return TRUE;
    }
    command.surfaceId = GFX_SURFACE_ID;
    command.codecId = RDPGFX_CODECID_AVC420;
    command.format = PIXEL_FORMAT_BGRX32;
    command.left = (UINT32)region->left;
    command.top = (UINT32)region->top;
    command.right = (UINT32)region->right;
    command.bottom = (UINT32)region->bottom;
    command.width = command.right - command.left;
    command.height = command.bottom - command.top;
    command.length = stream.length;
    command.extra = &stream;
    ok = gfx->Context->SurfaceCommand(gfx->Context, &command) == CHANNEL_RC_OK;
    free_h264_metablock(&stream.meta);
    ++gfx->VideoFrames;
    gfx->VideoBytes += stream.length;
    return ok;
}

static void LogVideoEnd(RDP_GFX *gfx, const RECT *ended)
{
    if (IsRectEmpty(ended)) return;
    gfx->Log("Video region (%ld,%ld)-(%ld,%ld) ended: %lu AVC420 frames, %llu bytes", ended->left, ended->top,
             ended->right, ended->bottom, (ULONG)gfx->VideoFrames, gfx->VideoBytes);
    gfx->VideoFrames = 0;
    gfx->VideoBytes = 0;
}

static void StopVideo(RDP_GFX *gfx, RECT *refresh)
{
    RECT ended;
    VideoTrackerStop(&gfx->Video, &ended);
    LogVideoEnd(gfx, &ended);
    UnionRect(refresh, refresh, &ended);
}

static BOOL MoveTouchesVideo(const RDP_GFX *gfx, const FRAME_MOVE *move)
{
    RECT source, overlap;
    SetRect(&source, move->SourceLeft, move->SourceTop, move->SourceLeft + move->Dest.right - move->Dest.left,
            move->SourceTop + move->Dest.bottom - move->Dest.top);
    return IntersectRect(&overlap, &source, &gfx->Video.Region) || IntersectRect(&overlap, &move->Dest, &gfx->Video.Region);
}

BOOL GfxPoll(RDP_GFX *gfx, RECT *refresh)
{
    RECT ended;
    SetRectEmpty(refresh);
    if (!gfx->Video.Active) return FALSE;
    VideoTrackerUpdate(&gfx->Video, GetTickCount64(), &ended);
    LogVideoEnd(gfx, &ended);
    *refresh = ended;
    return !IsRectEmpty(refresh);
}

BOOL GfxSendFrame(RDP_GFX *gfx, const BYTE *pixels, UINT32 stride, const FRAME_MOVE *moves, UINT32 moveCount,
                  const GFX_TILE *tiles, UINT32 count, RECT *refresh)
{
    RDPGFX_START_FRAME_PDU start = {0};
    RDPGFX_END_FRAME_PDU end = {0};
    UINT32 i, pending = 0;
    BOOL video = FALSE, videoChanged = FALSE, sent = FALSE;
    ULONGLONG now = GetTickCount64();
    assert(gfx->Active && gfx->SurfaceCreated && GfxFrameAllowed(gfx));
    SetRectEmpty(refresh);
    if (VideoAllowed(gfx))
    {
        RECT ended;
        for (i = 0; i < moveCount; ++i)
            if (gfx->Video.Active && MoveTouchesVideo(gfx, &moves[i]))
            {
                StopVideo(gfx, refresh);
                UnionRect(refresh, refresh, &moves[i].Dest);
            }
        for (i = 0; i < count; ++i)
        {
            RECT rect;
            SetRect(&rect, tiles[i].Left, tiles[i].Top, tiles[i].Left + tiles[i].Width, tiles[i].Top + tiles[i].Height);
            VideoTrackerChanged(&gfx->Video, now, &rect);
        }
        BOOL wasActive = gfx->Video.Active;
        video = VideoTrackerUpdate(&gfx->Video, now, &ended);
        LogVideoEnd(gfx, &ended);
        UnionRect(refresh, refresh, &ended);
        if (video && !wasActive)
            gfx->Log("Video region (%ld,%ld)-(%ld,%ld) sent as AVC420", gfx->Video.Region.left, gfx->Video.Region.top,
                     gfx->Video.Region.right, gfx->Video.Region.bottom);
        videoChanged = video && gfx->Video.RegionChanged == now;
    }
    if (!count && !moveCount) return TRUE;
    if (!ReservePending(gfx, count)) return FALSE;
    start.frameId = end.frameId = ++gfx->NextFrameId;
    start.timestamp = FrameTimestamp();
    if (gfx->Context->StartFrame(gfx->Context, &start) != CHANNEL_RC_OK) return FALSE;
    gfx->FrameEncodedCount = gfx->DuplicateCount = 0;
    for (i = 0; i < moveCount; ++i) MarkChanged(gfx, &moves[i].Dest, TRUE);
    for (i = 0; i < count; ++i)
    {
        RECT rect;
        SetRect(&rect, tiles[i].Left, tiles[i].Top, tiles[i].Left + tiles[i].Width, tiles[i].Top + tiles[i].Height);
        MarkChanged(gfx, &rect, FALSE);
    }
    /* Windows 11 caches a tile once a frame after the one that drew it leaves it unchanged */
    if (!StoreCandidates(gfx)) return FALSE;
    for (i = 0; i < moveCount; ++i)
        if (!SendMove(gfx, &moves[i])) return FALSE;
    if (videoChanged)
    {
        if (!SendVideo(gfx, pixels, stride, &sent)) return FALSE;
        if (sent) MarkChanged(gfx, &gfx->Video.Region, TRUE);
        else StopVideo(gfx, refresh);
    }
    for (i = 0; i < count; ++i)
    {
        RECT rect;
        SetRect(&rect, tiles[i].Left, tiles[i].Top, tiles[i].Left + tiles[i].Width, tiles[i].Top + tiles[i].Height);
        if (sent && VideoTrackerCovers(&gfx->Video, &rect))
        {
            MarkChanged(gfx, &rect, TRUE);
            continue;
        }
        if (!SendTile(gfx, pixels, stride, &tiles[i], &pending)) return FALSE;
    }
    if (!SendProgressiveTiles(gfx, pixels, stride, pending)) return FALSE;
    if (!SendDuplicates(gfx)) return FALSE;
    return gfx->Context->EndFrame(gfx->Context, &end) == CHANNEL_RC_OK;
}
