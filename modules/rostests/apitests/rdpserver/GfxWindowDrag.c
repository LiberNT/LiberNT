/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a graphics pipeline client shows the desktop while a window is dragged back and forth
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdlib.h>
#include <winpr/wtsapi.h>
#include <freerdp/server/rdpgfx.h>
#include <freerdp/codec/zgfx.h>
#include <freerdp/codec/clear.h>
#include <freerdp/codec/h264.h>
#include <freerdp/codec/color.h>
#include "gfx.h"

#define CAPS_ADVERTISE_BYTES 22
#define FRAME_ACK_BYTES 20
#define WIDTH 456
#define HEIGHT 232
#define TILE_WIDTH 64
#define TILE_HEIGHT 32
#define MAX_TILES ((WIDTH / TILE_WIDTH + 1) * (HEIGHT / TILE_HEIGHT + 1))
#define CACHE_SLOTS 25600
#define DRAG_WIDTH 180
#define DRAG_HEIGHT 120
#define DRAG_TOP 40

typedef struct SLOT
{
    UINT32 Width, Height;
    BOOL Used;
    UINT32 *Pixels;
} SLOT;

typedef enum
{
    NoFailure,
    FailOpen,
    FailNegotiation,
    NoCapabilities,
    FailSurface
} SETUP_FAILURE;

static SETUP_FAILURE Failure;
static BOOL Injected, ChannelOpen;
static BYTE ChannelObject[4096];
static HANDLE ChannelEvent;
static BYTE Incoming[64];
static UINT32 IncomingSize;
static ZGFX_CONTEXT *Decompressor;
static CLEAR_CONTEXT *Clear;
static SLOT *Slots;
static UINT32 Desktop[WIDTH * HEIGHT], Previous[WIDTH * HEIGHT], Client[WIDTH * HEIGHT];
static UINT32 Copy[WIDTH * HEIGHT];
static UINT32 LastFrameId, BadPdus, ClearCommands, OtherCodecs;
static UINT32 VideoCommands, VideoMismatches, PictureWidth, PictureHeight;
static RECT MismatchDest;
static ULONGLONG FakeNow;

typedef struct BIT_READER
{
    BYTE Data[256];
    UINT32 Size, Bit;
} BIT_READER;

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
    if (Failure == FailOpen)
    {
        Injected = TRUE;
        return NULL;
    }
    ChannelOpen = TRUE;
    return ChannelObject;
}

static BOOL WINAPI FakeVirtualChannelClose(HANDLE channel)
{
    if (channel != ChannelObject) return FALSE;
    ChannelOpen = FALSE;
    return TRUE;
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
        if (Failure == FailNegotiation || Failure == NoCapabilities)
        {
            Injected = TRUE;
            *read = 0;
            if (Failure == NoCapabilities) return TRUE;
            SetLastError(ERROR_READ_FAULT);
            return FALSE;
        }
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

static BOOL ClientRect(UINT32 left, UINT32 top, UINT32 right, UINT32 bottom)
{
    return left < right && top < bottom && right <= WIDTH && bottom <= HEIGHT;
}

static void FillClient(const BYTE *pdu, UINT32 length)
{
    UINT32 count, i, x, y, color;
    if (length < 16) { ++BadPdus; return; }
    color = pdu[10] | (UINT32)pdu[11] << 8 | (UINT32)pdu[12] << 16;
    count = GetUInt16(pdu + 14);
    if (length < 16 + count * 8) { ++BadPdus; return; }
    for (i = 0; i < count; ++i)
    {
        const BYTE *rect = pdu + 16 + i * 8;
        UINT32 left = GetUInt16(rect), top = GetUInt16(rect + 2), right = GetUInt16(rect + 4), bottom = GetUInt16(rect + 6);
        if (!ClientRect(left, top, right, bottom)) { ++BadPdus; continue; }
        for (y = top; y < bottom; ++y)
            for (x = left; x < right; ++x)
                Client[y * WIDTH + x] = color;
    }
}

/* MS-RDPEGFX 2.2.2.6: the source rectangle is copied to each destination as one copy */
static void CopyClient(const BYTE *pdu, UINT32 length)
{
    UINT32 left, top, right, bottom, count, i, x, y;
    if (length < 22) { ++BadPdus; return; }
    left = GetUInt16(pdu + 12); top = GetUInt16(pdu + 14); right = GetUInt16(pdu + 16); bottom = GetUInt16(pdu + 18);
    count = GetUInt16(pdu + 20);
    if (length < 22 + count * 4 || !ClientRect(left, top, right, bottom)) { ++BadPdus; return; }
    for (y = top; y < bottom; ++y)
        memcpy(&Copy[(y - top) * WIDTH], &Client[y * WIDTH + left], (right - left) * 4);
    for (i = 0; i < count; ++i)
    {
        UINT32 destX = GetUInt16(pdu + 22 + i * 4), destY = GetUInt16(pdu + 24 + i * 4);
        if (!ClientRect(destX, destY, destX + right - left, destY + bottom - top)) { ++BadPdus; continue; }
        for (y = 0; y < bottom - top; ++y)
            for (x = 0; x < right - left; ++x)
                Client[(destY + y) * WIDTH + destX + x] = Copy[y * WIDTH + x];
    }
}

static void StoreClient(const BYTE *pdu, UINT32 length)
{
    UINT32 slot, left, top, right, bottom, y;
    if (length < 28) { ++BadPdus; return; }
    slot = GetUInt16(pdu + 18);
    left = GetUInt16(pdu + 20); top = GetUInt16(pdu + 22); right = GetUInt16(pdu + 24); bottom = GetUInt16(pdu + 26);
    if (!slot || slot > CACHE_SLOTS || !ClientRect(left, top, right, bottom) || right - left > 64 || bottom - top > 64)
    {
        ++BadPdus;
        return;
    }
    if (!Slots[slot].Pixels) Slots[slot].Pixels = malloc(64 * 64 * sizeof(UINT32));
    if (!Slots[slot].Pixels) { ++BadPdus; return; }
    Slots[slot].Width = right - left;
    Slots[slot].Height = bottom - top;
    Slots[slot].Used = TRUE;
    for (y = top; y < bottom; ++y)
        memcpy(&Slots[slot].Pixels[(y - top) * 64], &Client[y * WIDTH + left], (right - left) * 4);
}

static void RestoreClient(const BYTE *pdu, UINT32 length)
{
    UINT32 slot, count, i, y;
    if (length < 14) { ++BadPdus; return; }
    slot = GetUInt16(pdu + 8);
    count = GetUInt16(pdu + 12);
    if (!slot || slot > CACHE_SLOTS || !Slots[slot].Used || length < 14 + count * 4) { ++BadPdus; return; }
    for (i = 0; i < count; ++i)
    {
        UINT32 x = GetUInt16(pdu + 14 + i * 4), top = GetUInt16(pdu + 16 + i * 4);
        if (!ClientRect(x, top, x + Slots[slot].Width, top + Slots[slot].Height)) { ++BadPdus; continue; }
        for (y = 0; y < Slots[slot].Height; ++y)
            memcpy(&Client[(top + y) * WIDTH + x], &Slots[slot].Pixels[y * 64], Slots[slot].Width * 4);
    }
}

static UINT32 ReadBits(BIT_READER *reader, UINT32 count)
{
    UINT32 value = 0;
    while (count--)
    {
        UINT32 bit = reader->Bit < reader->Size * 8 ? (reader->Data[reader->Bit / 8] >> (7 - reader->Bit % 8)) & 1 : 0;
        reader->Bit++;
        value = value << 1 | bit;
    }
    return value;
}

static UINT32 ReadUe(BIT_READER *reader)
{
    UINT32 zeros = 0;
    while (!ReadBits(reader, 1) && zeros < 31) zeros++;
    return (1u << zeros) - 1 + ReadBits(reader, zeros);
}

static BOOL FindSps(const BYTE *stream, UINT32 size, BIT_READER *reader)
{
    UINT32 i, zeros = 0;
    for (i = 0; i + 3 < size; ++i)
        if (stream[i] == 0 && stream[i + 1] == 0 && stream[i + 2] == 1 && (stream[i + 3] & 0x1F) == 7)
        {
            reader->Size = reader->Bit = 0;
            for (i += 4; i < size && reader->Size < sizeof(reader->Data); ++i)
            {
                if (zeros >= 2 && stream[i] == 3) { zeros = 0; continue; }
                if (zeros >= 2 && stream[i] <= 1) break;
                zeros = stream[i] ? 0 : zeros + 1;
                reader->Data[reader->Size++] = stream[i];
            }
            return TRUE;
        }
    return FALSE;
}

/* ITU-T H.264 7.3.2.1.1: the coded picture size of a sequence parameter set without scaling matrices */
static BOOL PictureSize(const BYTE *stream, UINT32 size, UINT32 *width, UINT32 *height)
{
    BIT_READER sps;
    UINT32 profile, pocType, i, columns, rows;
    if (!FindSps(stream, size, &sps)) return FALSE;
    profile = ReadBits(&sps, 8);
    ReadBits(&sps, 16);
    ReadUe(&sps);
    if (profile == 100 || profile == 110 || profile == 122 || profile == 244 || profile == 44 || profile == 83 ||
        profile == 86 || profile == 118 || profile == 128 || profile == 138 || profile == 139 || profile == 134)
    {
        if (ReadUe(&sps) == 3) ReadBits(&sps, 1);
        ReadUe(&sps);
        ReadUe(&sps);
        ReadBits(&sps, 1);
        if (ReadBits(&sps, 1)) return FALSE;
    }
    ReadUe(&sps);
    pocType = ReadUe(&sps);
    if (pocType == 0) ReadUe(&sps);
    else if (pocType == 1)
    {
        ReadBits(&sps, 1);
        ReadUe(&sps);
        ReadUe(&sps);
        for (i = ReadUe(&sps); i; --i) ReadUe(&sps);
    }
    ReadUe(&sps);
    ReadBits(&sps, 1);
    columns = ReadUe(&sps) + 1;
    rows = ReadUe(&sps) + 1;
    *width = columns * 16;
    *height = rows * 16 * (ReadBits(&sps, 1) ? 1 : 2);
    return sps.Bit <= sps.Size * 8;
}

/* MS-RDPEGFX 2.2.2.1 and 2.2.4.4: destRect bounds the decoded bitmap, whose size is the H.264 picture's aligned to 16 */
static void CheckVideo(const BYTE *data, UINT32 size, UINT32 left, UINT32 top, UINT32 right, UINT32 bottom)
{
    UINT32 count, i, width, height;
    BOOL wrong = FALSE;
    if (size < 4) { ++BadPdus; return; }
    count = GetUInt32(data);
    if (count > (size - 4) / 10) { ++BadPdus; return; }
    for (i = 0; i < count; ++i)
    {
        const BYTE *rect = data + 4 + i * 8;
        if (GetUInt16(rect) < left || GetUInt16(rect + 2) < top || GetUInt16(rect + 4) > right ||
            GetUInt16(rect + 6) > bottom || GetUInt16(rect) >= GetUInt16(rect + 4) || GetUInt16(rect + 2) >= GetUInt16(rect + 6))
            wrong = TRUE;
    }
    if (PictureSize(data + 4 + count * 10, size - 4 - count * 10, &width, &height))
    {
        PictureWidth = width;
        PictureHeight = height;
    }
    if (!PictureWidth || (right - left + 15) / 16 * 16 != PictureWidth || (bottom - top + 15) / 16 * 16 != PictureHeight)
        wrong = TRUE;
    if (wrong && !VideoMismatches++) SetRect(&MismatchDest, left, top, right, bottom);
    ++VideoCommands;
}

static void DrawClient(const BYTE *pdu, UINT32 length)
{
    UINT32 codec, left, top, right, bottom, size;
    if (length < 25) { ++BadPdus; return; }
    codec = GetUInt16(pdu + 10);
    left = GetUInt16(pdu + 13); top = GetUInt16(pdu + 15); right = GetUInt16(pdu + 17); bottom = GetUInt16(pdu + 19);
    size = GetUInt32(pdu + 21);
    if (length < 25 + size || !ClientRect(left, top, right, bottom)) { ++BadPdus; return; }
    if (codec == RDPGFX_CODECID_AVC420)
    {
        CheckVideo(pdu + 25, size, left, top, right, bottom);
        return;
    }
    if (codec != RDPGFX_CODECID_CLEARCODEC)
    {
        ++OtherCodecs;
        return;
    }
    ++ClearCommands;
    if (clear_decompress(Clear, pdu + 25, size, right - left, bottom - top, (BYTE *)Client, PIXEL_FORMAT_BGRX32,
                         WIDTH * 4, left, top, WIDTH, HEIGHT, NULL) != 0)
        ++BadPdus;
}

static void Apply(const BYTE *pdu, UINT32 length)
{
    switch (GetUInt16(pdu))
    {
        case RDPGFX_CMDID_STARTFRAME:
            if (length >= 16) LastFrameId = GetUInt32(pdu + 12);
            break;
        case RDPGFX_CMDID_SOLIDFILL:
            FillClient(pdu, length);
            break;
        case RDPGFX_CMDID_SURFACETOSURFACE:
            CopyClient(pdu, length);
            break;
        case RDPGFX_CMDID_SURFACETOCACHE:
            StoreClient(pdu, length);
            break;
        case RDPGFX_CMDID_CACHETOSURFACE:
            RestoreClient(pdu, length);
            break;
        case RDPGFX_CMDID_EVICTCACHEENTRY:
            if (length >= 10 && GetUInt16(pdu + 8) && GetUInt16(pdu + 8) <= CACHE_SLOTS) Slots[GetUInt16(pdu + 8)].Used = FALSE;
            else ++BadPdus;
            break;
        case RDPGFX_CMDID_WIRETOSURFACE_1:
            DrawClient(pdu, length);
            break;
        case RDPGFX_CMDID_WIRETOSURFACE_2:
            ++OtherCodecs;
            break;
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
        if (Failure == FailSurface && GetUInt16(data + offset) == RDPGFX_CMDID_CREATESURFACE)
        {
            Injected = TRUE;
            free(data);
            *written = 0;
            return FALSE;
        }
        Apply(data + offset, pduLength);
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

static ULONGLONG WINAPI FakeClock(void)
{
    return FakeNow;
}

static void PaintRect(LONG left, LONG top, LONG right, LONG bottom, UINT32 color)
{
    LONG x, y;
    for (y = max(top, 0); y < min(bottom, HEIGHT); ++y)
        for (x = max(left, 0); x < min(right, WIDTH); ++x)
            Desktop[y * WIDTH + x] = color;
}

/* Lines of glyph-like strokes, as text on a page draws them */
static void PaintText(LONG left, LONG top, LONG right, LONG bottom, UINT32 ink, UINT32 seed)
{
    LONG x, y;
    for (y = top + 3; y + 9 <= bottom; y += 14)
        for (x = left + 4; x < right - 4; ++x)
        {
            UINT32 glyph = (UINT32)(x - left) / 7 + (UINT32)y * 31 + seed, column = (UINT32)(x - left) % 7, row;
            if (column == 6 || (glyph * 2654435761u >> 28) == 0) continue;
            for (row = 0; row < 9; ++row)
                if (((glyph * 40503u + row * 17u + column * 5u) >> 3) % 3 == 0)
                    PaintRect(x, y + (LONG)row, x + 1, y + (LONG)row + 1, ink);
        }
}

static void DrawBackground(void)
{
    LONG y;
    for (y = 0; y < HEIGHT; ++y)
        PaintRect(0, y, WIDTH, y + 1, 0x00142850u + ((UINT32)y / 4 << 8) + (UINT32)y / 8);
    PaintRect(250, 20, 440, 220, 0x00FFFFFF);
    PaintRect(250, 20, 440, 40, 0x00202124);
    PaintRect(258, 26, 330, 40, 0x00DEE1E6);
    PaintText(250, 44, 440, 220, 0x00202124, 7);
    PaintRect(10, 120, 210, 220, 0x003C3C3C);
    for (y = 0; y < 4; ++y)
        PaintRect(16 + y * 22, 128, 34 + y * 22, 146, 0x00806040u + (UINT32)y * 0x00102030u);
    for (y = 152; y < 214; y += 8)
    {
        LONG x;
        for (x = 16; x < 204; x += 8)
            PaintRect(x, y, x + 8, y + 8, ((x + y) / 8) % 2 ? 0x00999999 : 0x00666666);
    }
}

static void DrawDraggedWindow(LONG left, LONG top)
{
    PaintRect(left + 4, top + 4, left + DRAG_WIDTH + 4, top + DRAG_HEIGHT + 4, 0x00101010);
    PaintRect(left, top, left + DRAG_WIDTH, top + DRAG_HEIGHT, 0x00505060);
    PaintRect(left + 1, top + 1, left + DRAG_WIDTH - 1, top + DRAG_HEIGHT - 1, 0x001E1E2E);
    PaintRect(left + 1, top + 1, left + DRAG_WIDTH - 1, top + 22, 0x002A2A3A);
    PaintRect(left + 12, top + 32, left + 44, top + 64, 0x0021B04C);
    PaintRect(left + 20, top + 40, left + 36, top + 56, 0x00FFFFFF);
    PaintText(left + 52, top + 28, left + DRAG_WIDTH - 8, top + 80, 0x00E8E8F0, 3);
    PaintRect(left + 60, top + 88, left + 150, top + 110, 0x00FF7800);
    PaintText(left + 64, top + 90, left + 146, top + 108, 0x00FFFFFF, 11);
}

static UINT32 SelectTiles(GFX_TILE *tiles, const RECT *refresh)
{
    UINT32 count = 0, x, y, row;
    for (y = 0; y < HEIGHT; y += TILE_HEIGHT)
        for (x = 0; x < WIDTH; x += TILE_WIDTH)
        {
            UINT32 width = min(TILE_WIDTH, WIDTH - x), height = min(TILE_HEIGHT, HEIGHT - y);
            RECT tile = { (LONG)x, (LONG)y, (LONG)(x + width), (LONG)(y + height) }, changed, overlap;
            SetRect(&changed, x + width, y + height, x, y);
            if (IntersectRect(&overlap, &tile, refresh)) changed = tile;
            else
                for (row = y; row < y + height; ++row)
                {
                    UINT32 column;
                    for (column = x; column < x + width; ++column)
                        if ((Desktop[row * WIDTH + column] ^ Previous[row * WIDTH + column]) & 0x00FFFFFF)
                        {
                            changed.left = min(changed.left, (LONG)column);
                            changed.right = max(changed.right, (LONG)column + 1);
                            changed.top = min(changed.top, (LONG)row);
                            changed.bottom = (LONG)row + 1;
                        }
                }
            if (changed.left >= changed.right) continue;
            tiles[count].Left = (UINT16)changed.left;
            tiles[count].Top = (UINT16)changed.top;
            tiles[count].Width = (UINT16)(changed.right - changed.left);
            tiles[count].Height = (UINT16)(changed.bottom - changed.top);
            ++count;
            for (row = y; row < y + height; ++row)
                memcpy(&Previous[row * WIDTH + x], &Desktop[row * WIDTH + x], width * 4);
        }
    return count;
}

static UINT32 Differences(UINT32 *first)
{
    UINT32 i, count = 0;
    for (i = 0; i < WIDTH * HEIGHT; ++i)
        if ((Client[i] ^ Desktop[i]) & 0x00FFFFFF)
        {
            if (!count) *first = i;
            ++count;
        }
    return count;
}

static void EndSession(RDP_GFX *gfx)
{
    UINT32 i;
    GfxFree(gfx);
    zgfx_context_free(Decompressor);
    Decompressor = NULL;
    clear_context_free(Clear);
    Clear = NULL;
    if (Slots)
    {
        for (i = 0; i <= CACHE_SLOTS; ++i) free(Slots[i].Pixels);
        free(Slots);
        Slots = NULL;
    }
    if (ChannelEvent)
    {
        ok(CloseHandle(ChannelEvent), "closing the channel event failed: %lu\n", GetLastError());
        ChannelEvent = NULL;
    }
    IncomingSize = 0;
}

static BOOL CheckSetup(BOOL success, SETUP_FAILURE step, const char *name)
{
    BOOL expected = Failure != step || !Injected;
    ok(!!success == expected, "%s returned %d, expected %d\n", name, success, expected);
    return success;
}

static RDP_GFX *StartSession(UINT32 flags, BOOL h264)
{
    static WtsApiFunctionTable table;
    RDP_GFX *gfx = NULL;
    BOOL registered;
    table.pQuerySessionInformationA = FakeQuerySessionInformationA;
    table.pVirtualChannelOpenEx = FakeVirtualChannelOpenEx;
    table.pVirtualChannelClose = FakeVirtualChannelClose;
    table.pVirtualChannelQuery = FakeVirtualChannelQuery;
    table.pVirtualChannelRead = FakeVirtualChannelRead;
    table.pVirtualChannelWrite = FakeVirtualChannelWrite;
    table.pFreeMemory = FakeFreeMemory;
    registered = WTSRegisterWtsApiFunctionTable(&table);
    ok(registered, "WTSRegisterWtsApiFunctionTable failed\n");
    if (!registered) return NULL;
    ChannelEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (ChannelEvent) Decompressor = zgfx_context_new(FALSE);
    if (Decompressor) Clear = clear_context_new(FALSE);
    if (Clear) Slots = calloc(CACHE_SLOTS + 1, sizeof(*Slots));
    ok(ChannelEvent && Decompressor && Clear && Slots, "setup failed\n");
    if (!ChannelEvent || !Decompressor || !Clear || !Slots) goto failed;
    gfx = GfxCreate((HANDLE)ChannelObject, NULL, Log, h264);
    ok(gfx != NULL, "GfxCreate failed\n");
    if (!gfx) goto failed;
    GfxSetClock(gfx, FakeClock);
    if (!CheckSetup(GfxOpen(gfx), FailOpen, "GfxOpen")) goto failed;
    PutUInt16(Incoming, RDPGFX_CMDID_CAPSADVERTISE);
    PutUInt16(Incoming + 2, 0);
    PutUInt32(Incoming + 4, CAPS_ADVERTISE_BYTES);
    PutUInt16(Incoming + 8, 1);
    PutUInt32(Incoming + 10, RDPGFX_CAPVERSION_107);
    PutUInt32(Incoming + 14, 4);
    PutUInt32(Incoming + 18, flags);
    IncomingSize = CAPS_ADVERTISE_BYTES;
    if (!CheckSetup(GfxHandleMessages(gfx), FailNegotiation, "GfxHandleMessages")) goto failed;
    if (!CheckSetup(GfxActive(gfx), NoCapabilities, "GfxActive")) goto failed;
    if (!CheckSetup(GfxResetSurface(gfx, WIDTH, HEIGHT), FailSurface, "GfxResetSurface")) goto failed;
    return gfx;

failed:
    EndSession(gfx);
    return NULL;
}

static BOOL SendFrame(RDP_GFX *gfx, RECT *refresh)
{
    GFX_TILE tiles[MAX_TILES];
    RECT forced = *refresh;
    UINT32 count = SelectTiles(tiles, &forced), frame = LastFrameId;
    BOOL sent;
    if (!GfxFrameAllowed(gfx)) return FALSE;
    sent = GfxSendFrame(gfx, (const BYTE *)Desktop, WIDTH * 4, NULL, 0, tiles, count, refresh);
    if (sent && LastFrameId == frame) return TRUE;
    PutUInt16(Incoming, RDPGFX_CMDID_FRAMEACKNOWLEDGE);
    PutUInt16(Incoming + 2, 0);
    PutUInt32(Incoming + 4, FRAME_ACK_BYTES);
    PutUInt32(Incoming + 8, 0);
    PutUInt32(Incoming + 12, LastFrameId);
    PutUInt32(Incoming + 16, LastFrameId);
    IncomingSize = FRAME_ACK_BYTES;
    return sent && GfxHandleMessages(gfx);
}

/* The dragged window reverses its direction again and again and comes back over tiles it already drew */
static void TestDrag(UINT32 flags, UINT32 frames, const char *name)
{
    static const LONG speeds[] = { 14, 18, 23, 26, 27, 22, 13, 5 };
    RDP_GFX *gfx = StartSession(flags, FALSE);
    RECT refresh;
    UINT32 frame, bad = 0, first = 0, firstFrame = 0, count;
    LONG left = 20, direction = 1;
    if (!gfx) return;
    memset(Client, 0, sizeof(Client));
    memset(Previous, 0, sizeof(Previous));
    BadPdus = ClearCommands = OtherCodecs = 0;
    SetRect(&refresh, 0, 0, WIDTH, HEIGHT);
    for (frame = 0; frame < frames; ++frame)
    {
        LONG speed = speeds[frame % ARRAYSIZE(speeds)];
        DrawBackground();
        DrawDraggedWindow(left, DRAG_TOP + (frame % 5 == 2) - (frame % 7 == 3));
        if (!SendFrame(gfx, &refresh))
        {
            ok(FALSE, "%s: frame %lu could not be sent\n", name, (ULONG)frame);
            break;
        }
        count = Differences(&first);
        if (count && !bad++)
        {
            firstFrame = frame;
            ok(FALSE, "%s: frame %lu shows %lu wrong pixels, the first at (%lu,%lu) is 0x%06lx, expected 0x%06lx\n", name,
               (ULONG)frame, (ULONG)count, (ULONG)(first % WIDTH), (ULONG)(first / WIDTH),
               (ULONG)(Client[first] & 0x00FFFFFF), (ULONG)(Desktop[first] & 0x00FFFFFF));
        }
        left += direction * speed;
        if (left > WIDTH - DRAG_WIDTH - 8 || left < 4)
        {
            direction = -direction;
            left += 2 * direction * speed;
        }
    }
    ok(bad == 0, "%s: %lu of %lu frames differ on the client, the first is frame %lu\n", name, (ULONG)bad,
       (ULONG)frames, (ULONG)firstFrame);
    ok(BadPdus == 0, "%s: %lu commands could not be applied\n", name, (ULONG)BadPdus);
    ok(ClearCommands != 0, "%s: no tile was encoded\n", name);
    ok(OtherCodecs == 0, "%s: %lu commands used a codec other than ClearCodec\n", name, (ULONG)OtherCodecs);
    EndSession(gfx);
}

/* A window dragged back and forth for seconds becomes a video region, sent as AVC420 until it rests */
static void TestVideoDrag(void)
{
    static const LONG speeds[] = { 14, 18, 23, 26, 27, 22, 13, 5 };
    H264_CONTEXT *encoder = h264_context_new(TRUE);
    RDP_GFX *gfx;
    RECT refresh;
    UINT32 frame, first = 0, count;
    LONG left = 20, direction = 1;
    if (!encoder)
    {
        skip("openh264.dll is not available\n");
        return;
    }
    h264_context_free(encoder);
    gfx = StartSession(0, TRUE);
    if (!gfx) return;
    memset(Client, 0, sizeof(Client));
    memset(Previous, 0, sizeof(Previous));
    BadPdus = ClearCommands = OtherCodecs = VideoCommands = VideoMismatches = PictureWidth = PictureHeight = 0;
    FakeNow = 100000;
    SetRect(&refresh, 0, 0, WIDTH, HEIGHT);
    for (frame = 0; frame < 220; ++frame)
    {
        FakeNow += 20;
        DrawBackground();
        DrawDraggedWindow(left, DRAG_TOP);
        if (!SendFrame(gfx, &refresh))
        {
            ok(FALSE, "video: frame %lu could not be sent\n", (ULONG)frame);
            break;
        }
        if (frame >= 160) continue;
        left += direction * speeds[frame % ARRAYSIZE(speeds)];
        if (left > WIDTH - DRAG_WIDTH - 8 || left < 4)
        {
            direction = -direction;
            left += 2 * direction * speeds[frame % ARRAYSIZE(speeds)];
        }
    }
    ok(VideoCommands != 0, "video: the drag never became a video region\n");
    ok(VideoMismatches == 0, "video: %lu of %lu AVC420 commands do not bound their %lux%lu picture, the first targets (%ld,%ld)-(%ld,%ld)\n",
       (ULONG)VideoMismatches, (ULONG)VideoCommands, (ULONG)PictureWidth, (ULONG)PictureHeight, MismatchDest.left,
       MismatchDest.top, MismatchDest.right, MismatchDest.bottom);
    count = Differences(&first);
    ok(count == 0, "video: %lu pixels are wrong once the window rests, the first at (%lu,%lu) is 0x%06lx, expected 0x%06lx\n",
       (ULONG)count, (ULONG)(first % WIDTH), (ULONG)(first / WIDTH), (ULONG)(Client[first] & 0x00FFFFFF),
       (ULONG)(Desktop[first] & 0x00FFFFFF));
    ok(BadPdus == 0, "video: %lu commands could not be applied\n", (ULONG)BadPdus);
    EndSession(gfx);
}

static void TestSetupFailure(SETUP_FAILURE failure)
{
    RDP_GFX *gfx;
    Failure = failure;
    Injected = FALSE;
    gfx = StartSession(0, FALSE);
    ok(Injected, "setup %u did not reach the failure point\n", failure);
    ok(!gfx, "setup %u returned a graphics context\n", failure);
    ok(!ChannelOpen, "setup %u left the channel open\n", failure);
    ok(!ChannelEvent, "setup %u retained the channel event\n", failure);
    ok(!Decompressor && !Clear && !Slots, "setup %u retained codecs or cache\n", failure);
    ok(!IncomingSize, "setup %u left a pending message\n", failure);
    if (gfx) EndSession(gfx);
    Failure = NoFailure;
}

START_TEST(GfxWindowDrag)
{
    TestSetupFailure(FailOpen);
    TestSetupFailure(FailNegotiation);
    TestSetupFailure(NoCapabilities);
    TestSetupFailure(FailSurface);
    TestDrag(0, 160, "full cache");
    TestDrag(RDPGFX_CAPS_FLAG_SMALL_CACHE, 400, "small cache");
    TestVideoDrag();
}
