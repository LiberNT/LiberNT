/*
 * PROJECT:     LiberNT
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Private DXGI swap chain frame accounting read by tests
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <guiddef.h>
#include <windef.h>

typedef struct _LIBERNT_SWAPCHAIN_FRAMES
{
    ULONG Completed;
    ULONG Dropped;
} LIBERNT_SWAPCHAIN_FRAMES;

static const GUID GUID_LiberNTSwapChainFrames =
{
    0xc96c1313, 0x8b63, 0x4a49, {0xb6, 0xbe, 0x35, 0xd9, 0x55, 0x0b, 0xbe, 0x79}
};
