/*
 * PROJECT:     LiberNT printing
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bounded raster job conversion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once
#include <stddef.h>

typedef struct
{
    unsigned char *Data;
    size_t Length, Capacity;
} PRINT_BUFFER;

int PrintAppend(PRINT_BUFFER *Buffer, const void *Data, size_t Size);
int PclmConvert(const PRINT_BUFFER *Input, PRINT_BUFFER *Output, unsigned int StripHeight);
