/*
 * PROJECT:     LiberNT Paint
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Photoshop files (.psd)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "document.h"

namespace Paint
{

bool IsPsd(const uint8_t *data, size_t size);
Document *LoadPsd(const uint8_t *data, size_t size, const wchar_t *background);
bool SavePsd(const Document *document, List<uint8_t> *out);
bool FitsPsd(const Document *document);

}
