/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Deterministic reference PDF generator for RAW passthrough tests
 * COPYRIGHT:   Copyright 2026 LiberNT printing campaign
 */
#pragma once

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>

DWORD RawPdf_Build(PBYTE* ppBuf);
