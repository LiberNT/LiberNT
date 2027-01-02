/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bind resident Alpha image snapshots to retained NVS mappings
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include "miimage.h"
#include "seh-catalog.h"

typedef struct AlphaSehBackedSnapshot AlphaSehBackedSnapshot;
NTSTATUS AlphaSehBackingCreate(PMI_IMAGE_REGISTRY, const ULONG64 *, size_t, AlphaSehBackedSnapshot **);
AlphaSehSnapshot *AlphaSehBackingSnapshot(AlphaSehBackedSnapshot *);
NTSTATUS AlphaSehBackingDestroy(AlphaSehBackedSnapshot **);
