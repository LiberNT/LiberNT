/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Glyphs of a realized font that the font driver host has already answered
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "fontp.h"
#include "glyphcache.h"

#define W32K_GLYPH_INDEX_SLOTS 256
#define W32K_GLYPH_BUCKETS 64
#define W32K_GLYPH_CACHE_BYTES (256 * 1024)
#define W32K_GLYPH_SMOOTHINGS 4

typedef struct _W32K_GLYPH_INDEX
{
    ULONG Code;
    USHORT Glyph;
    BOOLEAN Known;
    BOOLEAN Result;
} W32K_GLYPH_INDEX, *PW32K_GLYPH_INDEX;

typedef struct _W32K_GLYPH_PICTURE
{
    struct _W32K_GLYPH_PICTURE *Next;
    W32K_GLYPH_KEY Key;
    GLYPHMETRICS Metrics;
    ABC Abc;
    ULONG Size;
    UCHAR Bits[ANYSIZE_ARRAY];
} W32K_GLYPH_PICTURE, *PW32K_GLYPH_PICTURE;

typedef struct _W32K_GLYPH_SMOOTHING
{
    UINT Asked;
    UINT Answer;
    BOOLEAN Fakes;
} W32K_GLYPH_SMOOTHING, *PW32K_GLYPH_SMOOTHING;

struct _W32K_GLYPH_CACHE
{
    W32K_GLYPH_SMOOTHING Smoothing[W32K_GLYPH_SMOOTHINGS];
    ULONG Smoothings;
    W32K_GLYPH_INDEX Index[2][W32K_GLYPH_INDEX_SLOTS];
    PW32K_GLYPH_PICTURE Picture[W32K_GLYPH_BUCKETS];
    SIZE_T Bytes;
};

C_ASSERT((W32K_GLYPH_INDEX_SLOTS & (W32K_GLYPH_INDEX_SLOTS - 1)) == 0);
C_ASSERT((W32K_GLYPH_BUCKETS & (W32K_GLYPH_BUCKETS - 1)) == 0);

static
PW32K_GLYPH_CACHE
W32kGlyphCacheOf(
    _Inout_ struct gdi_font *Font)
{
    ASSERT(ExIsResourceAcquiredExclusiveLite(&font_lock));
    ASSERT(Font->private != NULL);
    if (Font->glyph_cache == NULL)
        Font->glyph_cache = W32kFontAlloc(sizeof(W32K_GLYPH_CACHE), TRUE);
    return Font->glyph_cache;
}

static
VOID
W32kGlyphCacheDropPictures(
    _Inout_ PW32K_GLYPH_CACHE Cache)
{
    PW32K_GLYPH_PICTURE Picture;
    ULONG Bucket;

    for (Bucket = 0; Bucket < W32K_GLYPH_BUCKETS; Bucket++)
    {
        while ((Picture = Cache->Picture[Bucket]) != NULL)
        {
            Cache->Picture[Bucket] = Picture->Next;
            ASSERT(Cache->Bytes >= FIELD_OFFSET(W32K_GLYPH_PICTURE, Bits) + Picture->Size);
            Cache->Bytes -= FIELD_OFFSET(W32K_GLYPH_PICTURE, Bits) + Picture->Size;
            W32kFontFree(Picture);
        }
    }
    ASSERT(Cache->Bytes == 0);
}

VOID
W32kGlyphCacheFree(
    _Inout_ struct gdi_font *Font)
{
    if (Font->glyph_cache == NULL)
        return;
    W32kGlyphCacheDropPictures(Font->glyph_cache);
    W32kFontFree(Font->glyph_cache);
    Font->glyph_cache = NULL;
}

BOOLEAN
W32kGlyphCacheFindSmoothing(
    _Inout_ struct gdi_font *Font,
    _In_ UINT Asked,
    _In_ BOOL Fakes,
    _Out_ UINT *Answer)
{
    PW32K_GLYPH_CACHE Cache = W32kGlyphCacheOf(Font);
    ULONG Index;

    if (Cache == NULL)
        return FALSE;
    ASSERT(Cache->Smoothings <= W32K_GLYPH_SMOOTHINGS);
    for (Index = 0; Index < Cache->Smoothings; Index++)
    {
        if (Cache->Smoothing[Index].Asked == Asked && Cache->Smoothing[Index].Fakes == (Fakes != FALSE))
        {
            *Answer = Cache->Smoothing[Index].Answer;
            return TRUE;
        }
    }
    return FALSE;
}

VOID
W32kGlyphCacheAddSmoothing(
    _Inout_ struct gdi_font *Font,
    _In_ UINT Asked,
    _In_ BOOL Fakes,
    _In_ UINT Answer)
{
    PW32K_GLYPH_CACHE Cache = W32kGlyphCacheOf(Font);
    PW32K_GLYPH_SMOOTHING Smoothing;

    if (Cache == NULL)
        return;
    if (Cache->Smoothings == W32K_GLYPH_SMOOTHINGS)
        Cache->Smoothings = 0;
    Smoothing = &Cache->Smoothing[Cache->Smoothings++];
    Smoothing->Asked = Asked;
    Smoothing->Answer = Answer;
    Smoothing->Fakes = Fakes != FALSE;
}

BOOLEAN
W32kGlyphCacheFindIndex(
    _Inout_ struct gdi_font *Font,
    _Inout_ UINT *Glyph,
    _In_ BOOL UseEncoding,
    _Out_ BOOL *Result)
{
    PW32K_GLYPH_CACHE Cache = W32kGlyphCacheOf(Font);
    PW32K_GLYPH_INDEX Slot;

    if (Cache == NULL)
        return FALSE;
    Slot = &Cache->Index[UseEncoding != FALSE][*Glyph & (W32K_GLYPH_INDEX_SLOTS - 1)];
    if (!Slot->Known || Slot->Code != *Glyph)
        return FALSE;
    *Result = Slot->Result;
    if (Slot->Result)
        *Glyph = Slot->Glyph;
    return TRUE;
}

VOID
W32kGlyphCacheAddIndex(
    _Inout_ struct gdi_font *Font,
    _In_ UINT Code,
    _In_ BOOL UseEncoding,
    _In_ BOOL Result,
    _In_ UINT Glyph)
{
    PW32K_GLYPH_CACHE Cache = W32kGlyphCacheOf(Font);
    PW32K_GLYPH_INDEX Slot;

    if (Cache == NULL || (Result && Glyph > MAXUSHORT) || (!Result && Glyph != Code))
        return;
    Slot = &Cache->Index[UseEncoding != FALSE][Code & (W32K_GLYPH_INDEX_SLOTS - 1)];
    Slot->Code = Code;
    Slot->Glyph = Result ? (USHORT)Glyph : 0;
    Slot->Result = Result != FALSE;
    Slot->Known = TRUE;
}

BOOLEAN
W32kGlyphCacheTakesFormat(
    _In_ UINT Format)
{
    switch (Format & ~GGO_UNHINTED)
    {
        case GGO_BITMAP:
        case GGO_GRAY2_BITMAP:
        case GGO_GRAY4_BITMAP:
        case GGO_GRAY8_BITMAP:
        case WINE_GGO_GRAY16_BITMAP:
        case WINE_GGO_HRGB_BITMAP:
        case WINE_GGO_HBGR_BITMAP:
        case WINE_GGO_VRGB_BITMAP:
        case WINE_GGO_VBGR_BITMAP:
            return TRUE;
        default:
            return FALSE;
    }
}

static
PW32K_GLYPH_PICTURE *
W32kGlyphCacheBucket(
    _In_ PW32K_GLYPH_CACHE Cache,
    _In_ const W32K_GLYPH_KEY *Key)
{
    return &Cache->Picture[(Key->Glyph ^ (Key->Format << 3) ^ (Key->Vertical ? 1 : 0)) & (W32K_GLYPH_BUCKETS - 1)];
}

static
PW32K_GLYPH_PICTURE
W32kGlyphCacheLookup(
    _In_ PW32K_GLYPH_CACHE Cache,
    _In_ const W32K_GLYPH_KEY *Key)
{
    PW32K_GLYPH_PICTURE Picture;

    for (Picture = *W32kGlyphCacheBucket(Cache, Key); Picture != NULL; Picture = Picture->Next)
    {
        if (Picture->Key.Glyph == Key->Glyph && Picture->Key.Format == Key->Format &&
            Picture->Key.Vertical == Key->Vertical)
            break;
    }
    return Picture;
}

BOOLEAN
W32kGlyphCacheFind(
    _Inout_ struct gdi_font *Font,
    _In_ const W32K_GLYPH_KEY *Key,
    _Out_opt_ GLYPHMETRICS *Metrics,
    _Out_opt_ ABC *Abc,
    _In_ UINT Room,
    _Out_writes_bytes_opt_(Room) PVOID Buffer,
    _Out_ UINT *Result)
{
    PW32K_GLYPH_CACHE Cache = W32kGlyphCacheOf(Font);
    PW32K_GLYPH_PICTURE Picture;

    ASSERT(W32kGlyphCacheTakesFormat(Key->Format));
    if (Cache == NULL || (Picture = W32kGlyphCacheLookup(Cache, Key)) == NULL)
        return FALSE;
    if (Metrics != NULL)
        *Metrics = Picture->Metrics;
    if (Abc != NULL)
        *Abc = Picture->Abc;
    if (Buffer == NULL || Room == 0)
    {
        *Result = Picture->Size;
        return TRUE;
    }
    if (Picture->Size == 0 || Picture->Size > Room)
    {
        *Result = GDI_ERROR;
        return TRUE;
    }
    RtlCopyMemory(Buffer, Picture->Bits, Picture->Size);
    *Result = Picture->Size;
    return TRUE;
}

VOID
W32kGlyphCacheAdd(
    _Inout_ struct gdi_font *Font,
    _In_ const W32K_GLYPH_KEY *Key,
    _In_ const GLYPHMETRICS *Metrics,
    _In_ const ABC *Abc,
    _In_ ULONG Size,
    _In_reads_bytes_(Size) const VOID *Bits)
{
    PW32K_GLYPH_CACHE Cache = W32kGlyphCacheOf(Font);
    PW32K_GLYPH_PICTURE Picture, *Bucket;
    SIZE_T Bytes = FIELD_OFFSET(W32K_GLYPH_PICTURE, Bits) + (SIZE_T)Size;

    ASSERT(W32kGlyphCacheTakesFormat(Key->Format));
    if (Cache == NULL || Bytes > W32K_GLYPH_CACHE_BYTES / 4)
        return;
    ASSERT(W32kGlyphCacheLookup(Cache, Key) == NULL);
    ASSERT(Cache->Bytes <= W32K_GLYPH_CACHE_BYTES);
    if (Cache->Bytes + Bytes > W32K_GLYPH_CACHE_BYTES)
        W32kGlyphCacheDropPictures(Cache);
    Picture = W32kFontAlloc(Bytes, FALSE);
    if (Picture == NULL)
        return;
    Picture->Key = *Key;
    Picture->Metrics = *Metrics;
    Picture->Abc = *Abc;
    Picture->Size = Size;
    if (Size != 0)
        RtlCopyMemory(Picture->Bits, Bits, Size);
    Bucket = W32kGlyphCacheBucket(Cache, Key);
    Picture->Next = *Bucket;
    *Bucket = Picture;
    Cache->Bytes += Bytes;
}
