/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The glyph cache answers what the font driver host answered, and keeps its size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/font/glyphcache.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

static LONG Allocations;
static BOOLEAN AllocationFails;

static ERESOURCE FontLock;

ERESOURCE *W32kFontLockOf(VOID) { return &FontLock; }
BOOLEAN NTAPI ExIsResourceAcquiredExclusiveLite(PERESOURCE Resource) { return Resource == &FontLock; }

PVOID W32kFontAlloc(SIZE_T Size, BOOLEAN Zero)
{
    PVOID Block;

    if (AllocationFails)
        return NULL;
    Block = malloc(Size);
    HOST_CHECK(Block != NULL);
    memset(Block, Zero ? 0 : 0xcc, Size);
    Allocations++;
    return Block;
}

VOID W32kFontFree(PVOID Block)
{
    if (Block == NULL)
        return;
    HOST_CHECK(Allocations > 0);
    Allocations--;
    free(Block);
}

static VOID TestIndices(struct gdi_font *Font)
{
    UINT Glyph = 'A';
    BOOL Result = 7;

    HOST_CHECK_MSG(!W32kGlyphCacheFindIndex(Font, &Glyph, TRUE, &Result) && Glyph == 'A', "an empty cache answers");
    W32kGlyphCacheAddIndex(Font, 'A', TRUE, TRUE, 36);
    HOST_CHECK_MSG(W32kGlyphCacheFindIndex(Font, &Glyph, TRUE, &Result) && Result == TRUE && Glyph == 36,
                   "glyph %u, result %d", Glyph, Result);
    Glyph = 'A';
    HOST_CHECK_MSG(!W32kGlyphCacheFindIndex(Font, &Glyph, FALSE, &Result), "the encoding does not count");
    Glyph = 'A' + W32K_GLYPH_INDEX_SLOTS;
    HOST_CHECK_MSG(!W32kGlyphCacheFindIndex(Font, &Glyph, TRUE, &Result), "another character of the slot answers");

    W32kGlyphCacheAddIndex(Font, 'A' + W32K_GLYPH_INDEX_SLOTS, TRUE, FALSE, 'A' + W32K_GLYPH_INDEX_SLOTS);
    HOST_CHECK_MSG(W32kGlyphCacheFindIndex(Font, &Glyph, TRUE, &Result) && Result == FALSE &&
                   Glyph == 'A' + W32K_GLYPH_INDEX_SLOTS, "a missing character is asked for again");
    Glyph = 'A';
    HOST_CHECK(!W32kGlyphCacheFindIndex(Font, &Glyph, TRUE, &Result));

    W32kGlyphCacheAddIndex(Font, 'B', TRUE, TRUE, 0x10000);
    Glyph = 'B';
    HOST_CHECK_MSG(!W32kGlyphCacheFindIndex(Font, &Glyph, TRUE, &Result), "an index that does not fit is kept");
}

static VOID TestSmoothing(struct gdi_font *Font)
{
    UINT Answer = 7, Index;

    HOST_CHECK_MSG(!W32kGlyphCacheFindSmoothing(Font, GGO_GRAY4_BITMAP, TRUE, &Answer), "an empty cache answers %u", Answer);
    W32kGlyphCacheAddSmoothing(Font, GGO_GRAY4_BITMAP, TRUE, GGO_BITMAP);
    HOST_CHECK_MSG(W32kGlyphCacheFindSmoothing(Font, GGO_GRAY4_BITMAP, TRUE, &Answer) && Answer == GGO_BITMAP, "answer %u", Answer);
    HOST_CHECK_MSG(!W32kGlyphCacheFindSmoothing(Font, GGO_GRAY4_BITMAP, FALSE, &Answer), "emboldened fonts do not count");
    HOST_CHECK_MSG(!W32kGlyphCacheFindSmoothing(Font, GGO_GRAY8_BITMAP, TRUE, &Answer), "the request does not count");
    for (Index = 0; Index < 3 * W32K_GLYPH_SMOOTHINGS; Index++)
    {
        W32kGlyphCacheAddSmoothing(Font, 100 + Index, FALSE, 200 + Index);
        HOST_CHECK_MSG(W32kGlyphCacheFindSmoothing(Font, 100 + Index, FALSE, &Answer) && Answer == 200 + Index,
                       "request %u: answer %u", Index, Answer);
        HOST_CHECK(Font->glyph_cache->Smoothings <= W32K_GLYPH_SMOOTHINGS);
    }
}

static VOID TestPictures(struct gdi_font *Font)
{
    W32K_GLYPH_KEY Key = { 36, GGO_GRAY4_BITMAP, FALSE }, Other = Key;
    GLYPHMETRICS Metrics = { 5, 7, { 1, 2 }, 6, 0 }, Got;
    ABC Abc = { 1, 5, -1 }, GotAbc;
    UCHAR Bits[35], Buffer[40];
    UINT Result = 0, Index;

    for (Index = 0; Index < sizeof(Bits); Index++)
        Bits[Index] = (UCHAR)(Index + 1);
    HOST_CHECK(!W32kGlyphCacheFind(Font, &Key, &Got, &GotAbc, sizeof(Buffer), Buffer, &Result));
    W32kGlyphCacheAdd(Font, &Key, &Metrics, &Abc, sizeof(Bits), Bits);
    memset(Buffer, 0xee, sizeof(Buffer));
    HOST_CHECK(W32kGlyphCacheFind(Font, &Key, &Got, &GotAbc, sizeof(Buffer), Buffer, &Result));
    HOST_CHECK(Result == sizeof(Bits) && !memcmp(Buffer, Bits, sizeof(Bits)) && Buffer[sizeof(Bits)] == 0xee);
    HOST_CHECK(!memcmp(&Got, &Metrics, sizeof(Got)) && !memcmp(&GotAbc, &Abc, sizeof(Abc)));
    HOST_CHECK_MSG(W32kGlyphCacheFind(Font, &Key, NULL, NULL, 0, NULL, &Result) && Result == sizeof(Bits),
                   "asked without a buffer the size is %u", Result);
    memset(Buffer, 0xee, sizeof(Buffer));
    HOST_CHECK_MSG(W32kGlyphCacheFind(Font, &Key, NULL, NULL, sizeof(Bits) - 1, Buffer, &Result) && Result == GDI_ERROR &&
                   Buffer[0] == 0xee, "a buffer that is too small gets %u bytes", Result);

    Other.Vertical = TRUE;
    HOST_CHECK(!W32kGlyphCacheFind(Font, &Other, NULL, NULL, 0, NULL, &Result));
    Other = Key;
    Other.Format = GGO_GRAY8_BITMAP;
    HOST_CHECK(!W32kGlyphCacheFind(Font, &Other, NULL, NULL, 0, NULL, &Result));
    Other = Key;
    Other.Glyph += W32K_GLYPH_BUCKETS;
    HOST_CHECK(!W32kGlyphCacheFind(Font, &Other, NULL, NULL, 0, NULL, &Result));
    W32kGlyphCacheAdd(Font, &Other, &Metrics, &Abc, 0, NULL);
    HOST_CHECK_MSG(W32kGlyphCacheFind(Font, &Other, &Got, NULL, 0, NULL, &Result) && Result == 0, "an empty glyph has %u bytes", Result);
    HOST_CHECK_MSG(W32kGlyphCacheFind(Font, &Other, &Got, NULL, sizeof(Buffer), Buffer, &Result) && Result == GDI_ERROR,
                   "the bits of an empty glyph are %u bytes", Result);
}

static VOID TestLimit(struct gdi_font *Font)
{
    static UCHAR Large[W32K_GLYPH_CACHE_BYTES / 4];
    W32K_GLYPH_KEY Key = { 0, GGO_GRAY8_BITMAP, FALSE };
    GLYPHMETRICS Metrics = { 0 };
    ABC Abc = { 0 };
    ULONG Size = sizeof(Large) - FIELD_OFFSET(W32K_GLYPH_PICTURE, Bits);
    UINT Result, Count;

    W32kGlyphCacheDropPictures(Font->glyph_cache);
    for (Key.Glyph = 1; Key.Glyph <= 4; Key.Glyph++)
        W32kGlyphCacheAdd(Font, &Key, &Metrics, &Abc, Size, Large);
    HOST_CHECK(Font->glyph_cache->Bytes == W32K_GLYPH_CACHE_BYTES);
    HOST_CHECK(Key.Glyph == 5);
    W32kGlyphCacheAdd(Font, &Key, &Metrics, &Abc, Size + 1, Large);
    HOST_CHECK_MSG(!W32kGlyphCacheFind(Font, &Key, NULL, NULL, 0, NULL, &Result), "a glyph above a quarter of the cache is kept");
    HOST_CHECK(Font->glyph_cache->Bytes == W32K_GLYPH_CACHE_BYTES);
    W32kGlyphCacheAdd(Font, &Key, &Metrics, &Abc, Size, Large);
    for (Count = 0, Key.Glyph = 1; Key.Glyph <= 5; Key.Glyph++)
        Count += W32kGlyphCacheFind(Font, &Key, NULL, NULL, 0, NULL, &Result) ? 1 : 0;
    HOST_CHECK_MSG(Count == 1 && Font->glyph_cache->Bytes == sizeof(Large), "%u glyphs in a full cache", Count);
}

int main(void)
{
    static struct gdi_font Font;
    W32K_GLYPH_KEY Key = { 36, GGO_BITMAP, FALSE };
    GLYPHMETRICS Metrics = { 0 };
    ABC Abc = { 0 };
    UINT Glyph = 'A', Result;
    BOOL Found;

    Font.private = &Font;
    AllocationFails = TRUE;
    HOST_CHECK(!W32kGlyphCacheFindIndex(&Font, &Glyph, TRUE, &Found));
    W32kGlyphCacheAddIndex(&Font, 'A', TRUE, TRUE, 36);
    W32kGlyphCacheAddSmoothing(&Font, GGO_BITMAP, FALSE, GGO_BITMAP);
    HOST_CHECK(!W32kGlyphCacheFindSmoothing(&Font, GGO_BITMAP, FALSE, &Result));
    W32kGlyphCacheAdd(&Font, &Key, &Metrics, &Abc, 0, NULL);
    HOST_CHECK(!W32kGlyphCacheFind(&Font, &Key, NULL, NULL, 0, NULL, &Result));
    W32kGlyphCacheFree(&Font);
    AllocationFails = FALSE;

    HOST_CHECK(W32kGlyphCacheTakesFormat(GGO_GRAY8_BITMAP | GGO_UNHINTED) && !W32kGlyphCacheTakesFormat(GGO_METRICS) &&
               !W32kGlyphCacheTakesFormat(GGO_NATIVE) && !W32kGlyphCacheTakesFormat(GGO_BITMAP | GGO_GLYPH_INDEX));
    TestSmoothing(&Font);
    TestIndices(&Font);
    TestPictures(&Font);
    TestLimit(&Font);
    W32kGlyphCacheFree(&Font);
    HOST_CHECK_MSG(Font.glyph_cache == NULL && Allocations == 0, "%ld blocks are left", (long)Allocations);
    return HOST_CHECK_DONE();
}
