/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The request the window manager sends the display driver's device once it loaded it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Internal, from kernel mode, METHOD_NEITHER: no input; the output is the driver's DrvEnableDriver */
#define IOCTL_GDI_DISPLAY_DRIVER_ENTRY CTL_CODE(FILE_DEVICE_VIDEO, 0x801, METHOD_NEITHER, FILE_ANY_ACCESS)

C_ASSERT(IOCTL_GDI_DISPLAY_DRIVER_ENTRY == 0x232007);
