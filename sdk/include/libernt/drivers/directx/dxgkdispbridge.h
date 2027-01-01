/*
 * PROJECT:     LiberNT DirectX graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Driver-specific VIDEO_MODE_INFORMATION flags of the display bridge
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

/* The framebuffer MAP_VIDEO_MEMORY returns is the system-memory shadow PresentDisplayOnly reads */
#define DXGK_DISP_DRIVERSPEC_SYSMEM_FB          0x0001
#define DXGK_DISP_DRIVERSPEC_ORIENTATION_SHIFT  8
#define DXGK_DISP_DRIVERSPEC_ORIENTATION_MASK   0x0300
#define DXGK_DISP_DRIVERSPEC_ORIENTATION_90     0x0100
#define DXGK_DISP_DRIVERSPEC_ORIENTATION_180    0x0200
#define DXGK_DISP_DRIVERSPEC_ORIENTATION_270    0x0300

#define DXGK_DISP_DRIVERSPEC_ORIENTATION(Flags) \
    (((Flags) & DXGK_DISP_DRIVERSPEC_ORIENTATION_MASK) >> DXGK_DISP_DRIVERSPEC_ORIENTATION_SHIFT)
