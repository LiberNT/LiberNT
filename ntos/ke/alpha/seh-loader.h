/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Acquire dynamic loader image snapshots without allocating in fault context
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include "seh-backing.h"
extern const MI_IMAGE_CATALOG_OPERATIONS AlphaSehImageCatalogOperations;
AlphaSehCatalogStatus AlphaSehLoaderAcquire(PMI_IMAGE_REGISTRY, AlphaSehLease *);
NTSTATUS AlphaSehLoaderCoverage(PMI_IMAGE_REGISTRY);
