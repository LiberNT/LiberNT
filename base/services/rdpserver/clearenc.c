/*
 * PROJECT:     LiberNT RDP console server
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ClearCodec (MS-RDPEGFX 2.2.4.1) encoder
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "clearenc.h"

#define PALETTE_BUCKETS 256
#define CLEAR_FLAG_CACHE_RESET 0x04
#define VBAR_COUNT 32768
#define SHORT_VBAR_COUNT 16384
#define BAND_MAX_HEIGHT 52
#define BAND_ALIGN 32
#define NO_ENTRY 0xFFFF
#define BACKGROUND_BUCKETS 256

typedef struct CLEAR_VBAR
{
    UINT32 Hash;
    UINT16 Next;
    BYTE Count;
    BOOL Used;
    BYTE Pixels[BAND_MAX_HEIGHT * 3];
} CLEAR_VBAR;

typedef struct CLEAR_VBAR_TABLE
{
    CLEAR_VBAR *Entries;
    UINT16 *Buckets;
    UINT32 Size, Cursor;
} CLEAR_VBAR_TABLE;

typedef struct CLEAR_UNDO
{
    BOOL Short;
    UINT16 Index;
    CLEAR_VBAR Old;
} CLEAR_UNDO;

struct CLEAR_BANDS
{
    CLEAR_VBAR_TABLE Full, Short;
    BOOL ResetPending, Pending, PendingReset;
    UINT32 PendingFullCursor, PendingShortCursor;
    CLEAR_UNDO *Undo;
    UINT32 UndoCount, UndoCapacity;
};

typedef struct CLEAR_WRITER
{
    BYTE *Data;
    UINT32 Capacity, Length;
} CLEAR_WRITER;

typedef struct CLEAR_PALETTE
{
    UINT32 Colors[CLEAR_MAX_PALETTE + 1];
    UINT32 Count;
    UINT32 Keys[PALETTE_BUCKETS];
    BYTE Indexes[PALETTE_BUCKETS];
    BOOL Used[PALETTE_BUCKETS];
} CLEAR_PALETTE;

static UINT32 Pixel(const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 position)
{
    return *(const UINT32 *)(pixels + (size_t)(position / width) * stride + (size_t)(position % width) * 4) & 0x00FFFFFF;
}

static BOOL PaletteIndex(CLEAR_PALETTE *palette, UINT32 color, UINT32 limit, BYTE *index)
{
    UINT32 slot = (color * 0x9E3779B1u) >> 24;
    while (palette->Used[slot])
    {
        if (palette->Keys[slot] == color)
        {
            *index = palette->Indexes[slot];
            return TRUE;
        }
        slot = (slot + 1) & (PALETTE_BUCKETS - 1);
    }
    if (palette->Count >= limit) return FALSE;
    palette->Used[slot] = TRUE;
    palette->Keys[slot] = color;
    palette->Indexes[slot] = (BYTE)palette->Count;
    palette->Colors[palette->Count] = color;
    *index = (BYTE)palette->Count++;
    return TRUE;
}

static BOOL BuildPalette(CLEAR_PALETTE *palette, const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 height, UINT32 limit)
{
    UINT32 position, total = width * height;
    BYTE index;
    assert(limit <= CLEAR_MAX_PALETTE);
    memset(palette, 0, sizeof(*palette));
    for (position = 0; position < total; ++position)
        if (!PaletteIndex(palette, Pixel(pixels, stride, width, position), limit, &index)) return FALSE;
    return TRUE;
}

UINT32 ClearPaletteSize(const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 height, UINT32 limit)
{
    CLEAR_PALETTE palette;
    if (!BuildPalette(&palette, pixels, stride, width, height, min(limit, CLEAR_MAX_PALETTE)))
        return limit + 1;
    return palette.Count;
}

static BOOL WriteBytes(CLEAR_WRITER *writer, const void *data, UINT32 length)
{
    if (writer->Capacity - writer->Length < length) return FALSE;
    memcpy(writer->Data + writer->Length, data, length);
    writer->Length += length;
    return TRUE;
}

static BOOL WriteByte(CLEAR_WRITER *writer, BYTE value)
{
    return WriteBytes(writer, &value, 1);
}

static BOOL WriteUInt16(CLEAR_WRITER *writer, UINT16 value)
{
    BYTE data[2] = { (BYTE)value, (BYTE)(value >> 8) };
    return WriteBytes(writer, data, sizeof(data));
}

static BOOL WriteUInt32(CLEAR_WRITER *writer, UINT32 value)
{
    BYTE data[4] = { (BYTE)value, (BYTE)(value >> 8), (BYTE)(value >> 16), (BYTE)(value >> 24) };
    return WriteBytes(writer, data, sizeof(data));
}

static void PatchUInt32(CLEAR_WRITER *writer, UINT32 offset, UINT32 value)
{
    assert(offset + 4 <= writer->Length);
    writer->Data[offset] = (BYTE)value;
    writer->Data[offset + 1] = (BYTE)(value >> 8);
    writer->Data[offset + 2] = (BYTE)(value >> 16);
    writer->Data[offset + 3] = (BYTE)(value >> 24);
}

static BOOL WriteRunLength(CLEAR_WRITER *writer, UINT32 run)
{
    if (run < 0xFF) return WriteByte(writer, (BYTE)run);
    if (!WriteByte(writer, 0xFF)) return FALSE;
    if (run < 0xFFFF) return WriteUInt16(writer, (UINT16)run);
    return WriteUInt16(writer, 0xFFFF) && WriteUInt32(writer, run);
}

static BOOL WriteColor(CLEAR_WRITER *writer, UINT32 color)
{
    BYTE bgr[3] = { (BYTE)color, (BYTE)(color >> 8), (BYTE)(color >> 16) };
    return WriteBytes(writer, bgr, sizeof(bgr));
}

static BOOL WriteResidual(CLEAR_WRITER *writer, const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 height)
{
    UINT32 position = 0, total = width * height;
    while (position < total)
    {
        UINT32 color = Pixel(pixels, stride, width, position), run = 1;
        while (position + run < total && Pixel(pixels, stride, width, position + run) == color) ++run;
        if (!WriteColor(writer, color) || !WriteRunLength(writer, run)) return FALSE;
        position += run;
    }
    return TRUE;
}

static UINT32 IndexBits(UINT32 count)
{
    UINT32 bits = 0, largest = count - 1;
    assert(count >= 2 && count <= CLEAR_MAX_PALETTE);
    while (largest) { ++bits; largest >>= 1; }
    return bits;
}

static BOOL WriteRlex(CLEAR_WRITER *writer, const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 height)
{
    CLEAR_PALETTE palette;
    UINT32 position = 0, total = width * height, i, bits, maxDepth;
    BYTE index, next;
    if (!BuildPalette(&palette, pixels, stride, width, height, CLEAR_MAX_PALETTE)) return FALSE;
    if (palette.Count < 2) palette.Colors[palette.Count++] = palette.Colors[0] ^ 0x00FFFFFF;
    bits = IndexBits(palette.Count);
    maxDepth = (1u << (8 - bits)) - 1;
    if (!WriteByte(writer, (BYTE)palette.Count)) return FALSE;
    for (i = 0; i < palette.Count; ++i)
        if (!WriteColor(writer, palette.Colors[i])) return FALSE;
    while (position < total)
    {
        UINT32 run = 1, depth = 0;
        (void)PaletteIndex(&palette, Pixel(pixels, stride, width, position), CLEAR_MAX_PALETTE, &index);
        while (position + run < total && Pixel(pixels, stride, width, position + run) == palette.Colors[index]) ++run;
        while (depth < maxDepth && position + run + depth < total && index + depth + 1 < palette.Count)
        {
            (void)PaletteIndex(&palette, Pixel(pixels, stride, width, position + run + depth), CLEAR_MAX_PALETTE, &next);
            if (next != index + depth + 1) break;
            ++depth;
        }
        if (!WriteByte(writer, (BYTE)((index + depth) | (depth << bits))) || !WriteRunLength(writer, run - 1)) return FALSE;
        position += run + depth;
    }
    return TRUE;
}

static UINT32 VBarHash(const BYTE *pixels, UINT32 count)
{
    UINT32 hash = 2166136261u ^ count, i;
    for (i = 0; i < count * 3; ++i) hash = (hash ^ pixels[i]) * 16777619u;
    return hash;
}

static BOOL TableInit(CLEAR_VBAR_TABLE *table, UINT32 size)
{
    table->Size = size;
    table->Cursor = 0;
    table->Entries = calloc(size, sizeof(*table->Entries));
    table->Buckets = malloc(size * sizeof(*table->Buckets));
    if (!table->Entries || !table->Buckets) return FALSE;
    memset(table->Buckets, 0xFF, size * sizeof(*table->Buckets));
    return TRUE;
}

static void TableClear(CLEAR_VBAR_TABLE *table)
{
    memset(table->Entries, 0, table->Size * sizeof(*table->Entries));
    memset(table->Buckets, 0xFF, table->Size * sizeof(*table->Buckets));
    table->Cursor = 0;
}

static UINT32 TableFind(const CLEAR_VBAR_TABLE *table, const BYTE *pixels, UINT32 count, UINT32 hash)
{
    UINT16 index = table->Buckets[hash & (table->Size - 1)];
    while (index != NO_ENTRY)
    {
        const CLEAR_VBAR *entry = &table->Entries[index];
        assert(entry->Used);
        if (entry->Hash == hash && entry->Count == count && !memcmp(entry->Pixels, pixels, count * 3)) return index;
        index = entry->Next;
    }
    return NO_ENTRY;
}

static void TableUnlink(CLEAR_VBAR_TABLE *table, UINT16 index)
{
    UINT16 *link = &table->Buckets[table->Entries[index].Hash & (table->Size - 1)];
    assert(table->Entries[index].Used);
    while (*link != index)
    {
        assert(*link != NO_ENTRY);
        link = &table->Entries[*link].Next;
    }
    *link = table->Entries[index].Next;
}

static void TableLink(CLEAR_VBAR_TABLE *table, UINT16 index)
{
    UINT16 *bucket = &table->Buckets[table->Entries[index].Hash & (table->Size - 1)];
    assert(table->Entries[index].Used);
    table->Entries[index].Next = *bucket;
    *bucket = index;
}

static void TableStore(CLEAR_BANDS *bands, BOOL isShort, const BYTE *pixels, UINT32 count, UINT32 hash)
{
    CLEAR_VBAR_TABLE *table = isShort ? &bands->Short : &bands->Full;
    UINT16 index = (UINT16)table->Cursor;
    CLEAR_VBAR *entry = &table->Entries[index];
    CLEAR_UNDO *undo;
    assert(bands->Pending && bands->UndoCount < bands->UndoCapacity && count <= BAND_MAX_HEIGHT);
    undo = &bands->Undo[bands->UndoCount++];
    undo->Short = isShort;
    undo->Index = index;
    undo->Old = *entry;
    if (entry->Used) TableUnlink(table, index);
    entry->Hash = hash;
    entry->Count = (BYTE)count;
    entry->Used = TRUE;
    memcpy(entry->Pixels, pixels, count * 3);
    TableLink(table, index);
    table->Cursor = (table->Cursor + 1) % table->Size;
}

CLEAR_BANDS *ClearBandsCreate(void)
{
    CLEAR_BANDS *bands = calloc(1, sizeof(*bands));
    if (!bands) return NULL;
    if (!TableInit(&bands->Full, VBAR_COUNT) || !TableInit(&bands->Short, SHORT_VBAR_COUNT))
    {
        ClearBandsFree(bands);
        return NULL;
    }
    bands->ResetPending = TRUE;
    return bands;
}

void ClearBandsFree(CLEAR_BANDS *bands)
{
    if (!bands) return;
    free(bands->Full.Entries);
    free(bands->Full.Buckets);
    free(bands->Short.Entries);
    free(bands->Short.Buckets);
    free(bands->Undo);
    free(bands);
}

void ClearBandsReset(CLEAR_BANDS *bands)
{
    assert(!bands->Pending);
    TableClear(&bands->Full);
    TableClear(&bands->Short);
    bands->ResetPending = TRUE;
}

void ClearBandsCommit(CLEAR_BANDS *bands)
{
    assert(bands->Pending);
    if (bands->PendingReset) bands->ResetPending = FALSE;
    bands->Pending = FALSE;
    bands->UndoCount = 0;
}

void ClearBandsRollback(CLEAR_BANDS *bands)
{
    assert(bands->Pending);
    while (bands->UndoCount)
    {
        const CLEAR_UNDO *undo = &bands->Undo[--bands->UndoCount];
        CLEAR_VBAR_TABLE *table = undo->Short ? &bands->Short : &bands->Full;
        TableUnlink(table, undo->Index);
        table->Entries[undo->Index] = undo->Old;
        if (undo->Old.Used) TableLink(table, undo->Index);
    }
    bands->Full.Cursor = bands->PendingFullCursor;
    bands->Short.Cursor = bands->PendingShortCursor;
    bands->Pending = FALSE;
}

static UINT32 BandBackground(const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 top, UINT32 height)
{
    UINT32 keys[BACKGROUND_BUCKETS], counts[BACKGROUND_BUCKETS] = {0}, x, y, best = 0, bestCount = 0;
    for (y = top; y < top + height; ++y)
        for (x = 0; x < width; ++x)
        {
            UINT32 color = *(const UINT32 *)(pixels + (size_t)y * stride + (size_t)x * 4) & 0x00FFFFFF;
            UINT32 slot = (color * 0x9E3779B1u) >> 24, probes = 0;
            while (counts[slot] && keys[slot] != color && probes++ < BACKGROUND_BUCKETS) slot = (slot + 1) & (BACKGROUND_BUCKETS - 1);
            if (probes > BACKGROUND_BUCKETS) continue;
            keys[slot] = color;
            if (++counts[slot] > bestCount)
            {
                bestCount = counts[slot];
                best = color;
            }
        }
    return best;
}

static BOOL WriteBand(CLEAR_BANDS *bands, CLEAR_WRITER *writer, const BYTE *pixels, UINT32 stride, UINT32 width,
                      UINT32 top, UINT32 height)
{
    BYTE column[BAND_MAX_HEIGHT * 3];
    UINT32 background = BandBackground(pixels, stride, width, top, height), x, y;
    assert(height && height <= BAND_MAX_HEIGHT && height <= 0x3F);
    if (!WriteUInt16(writer, 0) || !WriteUInt16(writer, (UINT16)(width - 1)) || !WriteUInt16(writer, (UINT16)top) ||
        !WriteUInt16(writer, (UINT16)(top + height - 1)) || !WriteColor(writer, background))
        return FALSE;
    for (x = 0; x < width; ++x)
    {
        UINT32 yOn = height, yOff = 0, hash, index;
        for (y = 0; y < height; ++y)
        {
            UINT32 color = *(const UINT32 *)(pixels + (size_t)(top + y) * stride + (size_t)x * 4) & 0x00FFFFFF;
            column[y * 3] = (BYTE)color;
            column[y * 3 + 1] = (BYTE)(color >> 8);
            column[y * 3 + 2] = (BYTE)(color >> 16);
            if (color != background)
            {
                if (yOn == height) yOn = y;
                yOff = y + 1;
            }
        }
        if (yOn == height) yOn = 0;
        hash = VBarHash(column, height);
        index = TableFind(&bands->Full, column, height, hash);
        if (index != NO_ENTRY)
        {
            if (!WriteUInt16(writer, (UINT16)(0x8000 | index))) return FALSE;
            continue;
        }
        index = TableFind(&bands->Short, column + yOn * 3, yOff - yOn, VBarHash(column + yOn * 3, yOff - yOn));
        if (index != NO_ENTRY)
        {
            if (!WriteUInt16(writer, (UINT16)(0x4000 | index)) || !WriteByte(writer, (BYTE)yOn)) return FALSE;
        }
        else
        {
            if (!WriteUInt16(writer, (UINT16)(yOn | yOff << 8)) || !WriteBytes(writer, column + yOn * 3, (yOff - yOn) * 3))
                return FALSE;
            TableStore(bands, TRUE, column + yOn * 3, yOff - yOn, VBarHash(column + yOn * 3, yOff - yOn));
        }
        TableStore(bands, FALSE, column, height, hash);
    }
    return TRUE;
}

static BOOL WriteBands(CLEAR_BANDS *bands, CLEAR_WRITER *writer, BYTE sequence, const BYTE *pixels, UINT32 stride,
                       UINT32 width, UINT32 height, UINT32 top)
{
    UINT32 counts, start, y;
    if (!WriteByte(writer, (BYTE)(bands->ResetPending ? CLEAR_FLAG_CACHE_RESET : 0)) || !WriteByte(writer, sequence))
        return FALSE;
    counts = writer->Length;
    if (!WriteUInt32(writer, 0) || !WriteUInt32(writer, 0) || !WriteUInt32(writer, 0)) return FALSE;
    start = writer->Length;
    for (y = 0; y < height;)
    {
        UINT32 next = min(height, ((top + y) / BAND_ALIGN + 1) * BAND_ALIGN - top);
        if (!WriteBand(bands, writer, pixels, stride, width, y, next - y)) return FALSE;
        y = next;
    }
    PatchUInt32(writer, counts + 4, writer->Length - start);
    return TRUE;
}

BOOL ClearEncodeBands(CLEAR_BANDS *bands, BYTE sequence, const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 height,
                      UINT32 top, BYTE *output, UINT32 capacity, UINT32 *size)
{
    CLEAR_WRITER writer = { output, capacity, 0 };
    UINT32 needed = width * (height / BAND_ALIGN + 2) * 2;
    assert(!bands->Pending && width && height && width <= 0xFFFF && height <= 0xFFFF);
    if (needed > bands->UndoCapacity)
    {
        CLEAR_UNDO *undo = realloc(bands->Undo, needed * sizeof(*undo));
        if (!undo) return FALSE;
        bands->Undo = undo;
        bands->UndoCapacity = needed;
    }
    bands->Pending = TRUE;
    bands->PendingReset = bands->ResetPending;
    bands->PendingFullCursor = bands->Full.Cursor;
    bands->PendingShortCursor = bands->Short.Cursor;
    bands->UndoCount = 0;
    if (!WriteBands(bands, &writer, sequence, pixels, stride, width, height, top))
    {
        ClearBandsRollback(bands);
        return FALSE;
    }
    *size = writer.Length;
    return TRUE;
}

BOOL ClearEncode(BYTE sequence, CLEAR_LAYER layer, const BYTE *pixels, UINT32 stride, UINT32 width, UINT32 height,
                 BYTE *output, UINT32 capacity, UINT32 *size)
{
    CLEAR_WRITER writer = { output, capacity, 0 };
    UINT32 counts, start, subcodec;
    assert(width && height && width <= 0xFFFF && height <= 0xFFFF);
    if (!WriteByte(&writer, 0) || !WriteByte(&writer, sequence)) return FALSE;
    counts = writer.Length;
    if (!WriteUInt32(&writer, 0) || !WriteUInt32(&writer, 0) || !WriteUInt32(&writer, 0)) return FALSE;
    start = writer.Length;
    if (layer == ClearResidual)
    {
        if (!WriteResidual(&writer, pixels, stride, width, height)) return FALSE;
        PatchUInt32(&writer, counts, writer.Length - start);
    }
    else
    {
        if (!WriteUInt16(&writer, 0) || !WriteUInt16(&writer, 0) ||
            !WriteUInt16(&writer, (UINT16)width) || !WriteUInt16(&writer, (UINT16)height) ||
            !WriteUInt32(&writer, 0) || !WriteByte(&writer, 2)) return FALSE;
        subcodec = writer.Length;
        if (!WriteRlex(&writer, pixels, stride, width, height)) return FALSE;
        if (writer.Length - subcodec > 3 * width * height) return FALSE;
        PatchUInt32(&writer, subcodec - 5, writer.Length - subcodec);
        PatchUInt32(&writer, counts + 8, writer.Length - start);
    }
    *size = writer.Length;
    return TRUE;
}
