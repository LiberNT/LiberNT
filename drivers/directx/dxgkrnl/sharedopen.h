/*
 * PROJECT:     LiberNT DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Kernel bridge capture for one NT resource and its synchronization bundle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct _DXGK_SHARED_OPEN
{
    RXGK_OPENSHAREDBUNDLE_PACKET Bundle;
    D3DKMT_OPENRESOURCE Resource;
} DXGK_SHARED_OPEN, *PDXGK_SHARED_OPEN;
