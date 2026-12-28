/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Use kernel pool and assertions for isolated TCP packet tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <wdm.h>

#define LWIP_PLATFORM_DIAG(x) DbgPrint x
#define LWIP_PLATFORM_ASSERT(x) ASSERTMSG(x, FALSE)
#define mem_clib_malloc MpTestAllocate
#define mem_clib_free MpTestFree
#define mem_clib_calloc MpTestCalloc
void *MpTestAllocate(size_t Size);
void *MpTestCalloc(size_t Count, size_t Size);
void MpTestFree(void *Buffer);
