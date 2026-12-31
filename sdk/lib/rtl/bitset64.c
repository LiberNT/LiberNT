/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Extended RTL bitmaps with 64-bit indices and storage
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <debug.h>

typedef ULONG64 BIT_WORD;
typedef RTL_BITMAP64 BIT_MAP;
typedef RTL_BITMAP_RUN64 BIT_RUN;
#define BIT_API(Name) Name##64
#include "bitset_impl.h"
