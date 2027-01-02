/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation interposition for the regedit list-view implementation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifndef LINEINFO_INSTRUMENTED_H
#define LINEINFO_INSTRUMENTED_H

#include "regedit.h"
#include "lineinfo_alloc.h"

#define HeapAlloc LineinfoAllocHeapAlloc
#define HeapFree LineinfoAllocHeapFree
#define _wcsdup LineinfoAllocWcsdup
#define free LineinfoAllocFree

#endif
