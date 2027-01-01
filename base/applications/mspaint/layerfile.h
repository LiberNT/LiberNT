/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Layered file format (.lpaint)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "document.h"

namespace Paint
{

bool SaveLayers(const Document *document, List<uint8_t> *out);
Document *LoadLayers(const uint8_t *data, size_t size);
bool IsLayerFile(const uint8_t *data, size_t size);

}
