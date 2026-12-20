/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Publishes the renderer of the Direct3D compositor in the registry
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#define DWM_COMPOSITION_PARENT_KEY L"Software\\LiberNT\\DWM"
#define DWM_COMPOSITION_INFO_KEY DWM_COMPOSITION_PARENT_KEY L"\\Composition"

#ifdef __cplusplus
extern "C" {
#endif

LONG DwmPublishCompositionInfo(HKEY Root, PCWSTR Renderer, DWORD FeatureLevel, BOOL Software, LUID AdapterLuid);
LONG DwmRemoveCompositionInfo(HKEY Root);
LONG DwmPublishLatePipelines(HKEY Root, DWORD Count);

#ifdef __cplusplus
}
#endif
