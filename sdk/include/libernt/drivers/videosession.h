/*
 * PROJECT:     LiberNT Display Driver Model Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private request the window manager sends to give back a session claim its failed registration took
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

/* Kernel mode only; takes and returns VIDEO_DEVICE_SESSION_STATUS, bSuccess tells whether the claim was released */
#define IOCTL_VIDEO_LIBERNT_ABANDON_SESSION_CLAIM \
    CTL_CODE(FILE_DEVICE_VIDEO, 0x930, METHOD_BUFFERED, FILE_ANY_ACCESS)
