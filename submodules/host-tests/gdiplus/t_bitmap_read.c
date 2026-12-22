/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check HBITMAP header queries, pixel copies and cleanup in GDI+
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    unsigned biSize;
    int biWidth, biHeight;
    unsigned short biPlanes, biBitCount;
    unsigned biCompression, biSizeImage;
} BITMAPINFOHEADER;

typedef struct { BITMAPINFOHEADER bmiHeader; } BITMAPINFO;

enum { Ok, GenericError, OutOfMemory, Win32Error };
enum { Success, NoDC, NoHeader, ShortRead };
enum { DIB_RGB_COLORS = 0 };
static int mode, queries, copies, deletes, unlocks, failures;
static int dc, pixel;

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "case %d: %s\n", mode, #test); failures++; } } while (0)

static void *CreateCompatibleDC(void *source)
{
    CHECK(!source);
    return mode == NoDC ? NULL : &dc;
}

static int GetDIBits(void *context, void *bitmap, int first, int count,
                     void *bits, BITMAPINFO *info, int usage)
{
    BITMAPINFOHEADER *header = &info->bmiHeader;

    CHECK(context == &dc && bitmap && !first && usage == DIB_RGB_COLORS);
    if (!bits)
    {
        queries++;
        CHECK(!count && header->biSize == sizeof(*header) && !header->biBitCount);
        CHECK(!header->biWidth && !header->biHeight && !header->biCompression);
        if (mode == NoHeader)
            return 0;
        header->biWidth = 256;
        header->biHeight = 171;
        header->biBitCount = 32;
        return 1;
    }
    copies++;
    CHECK(mode != NoHeader && bits == &pixel && count == 171 && header->biHeight == -171);
    return mode == ShortRead ? count - 1 : count;
}

static void DeleteDC(void *context)
{
    CHECK(context == &dc);
    deletes++;
}

static void GdipBitmapUnlockBits(void *image, void *data)
{
    CHECK(image && data);
    unlocks++;
}

static void convert(void)
{
    /* Simulate storage reused from a previous bitmap. */
    BITMAPINFO storage = { { 0, 64, 32, 1, 24, 3, 0 } };
    BITMAPINFO *pbmi = &storage;
    void *hdc, *hbm = &dc, **bitmap = &hbm;
    struct { void *Scan0; } lockeddata = { &pixel };
    int src_height, retval = Ok;

    queries = copies = deletes = unlocks = 0;
#include "bitmap_read.h"
    CHECK((retval == Ok) == (mode == Success));
    CHECK(queries == (mode != NoDC));
    CHECK(copies == (mode == Success || mode == ShortRead));
    CHECK(deletes == (mode != NoDC) && unlocks == 1);
}

int main(void)
{
    for (mode = Success; mode <= ShortRead; mode++)
        convert();
    return failures != 0;
}
