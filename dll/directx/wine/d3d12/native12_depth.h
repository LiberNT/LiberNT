/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Read a driver's answer about unordered access to depth textures
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

/* Not in the public WDK. Found by running D3D12_FEATURE_UAV_OF_DEPTH_STENCIL on Windows 11 with a stand-in driver and
 * varying its answer: two BOOLs, UAVOfDepthStencilSupported and D32S8Interleaved. */
#define NATIVE12_CAPS_TYPE_DEPTH_UNORDERED_ACCESS 1108
#define NATIVE12_DEPTH_UNANSWERED 0xffffffffu

static inline void Native12DepthAnswer(HRESULT hr, const UINT answer[2], BOOL *supported, BOOL *interleaved)
{
    *supported = SUCCEEDED(hr) && answer[0] == TRUE && answer[1] <= TRUE;
    *interleaved = *supported && answer[1];
}
