/*
 * PROJECT:     LiberNT printing
 * LICENSE:     GPL-2.0-or-later
 * PURPOSE:     Bounded access to LntFile RGB rows
 */
#pragma once
#include "pclm.h"

#define RASTER_MAX_SIDE 4200
#define RASTER_MAX_PAGES 64

typedef struct
{
    const unsigned char *Next, *End;
    unsigned int Left, Repeat;
} RASTER_CURSOR;

typedef int (*RASTER_PAGE_FN)(void *Context, unsigned int Page, unsigned int Width,
                              unsigned int Height, RASTER_CURSOR *Rows);

int RasterRead(RASTER_CURSOR *Cursor, unsigned char *Dest, unsigned int Size);
int RasterVisit(const PRINT_BUFFER *Input, RASTER_PAGE_FN Page, void *Context);
