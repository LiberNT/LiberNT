/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bind resident lexical exception state to the NVS loader catalog
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include "seh-loader.h"

#ifdef __cplusplus
extern "C" {
#endif
NTSTATUS KiAlphaPsehBindLoaderImages(PMI_IMAGE_REGISTRY);
#ifdef __cplusplus
}
#endif
