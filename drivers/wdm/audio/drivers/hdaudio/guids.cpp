/*
 * PROJECT:     LiberNT HD Audio function driver
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Storage of the interface and class GUIDs, and the pure virtual call trap
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include "hdadrv.h"

extern "C" void __cxa_pure_virtual(void)
{
    DPRINT1("hdaudio: pure virtual method called\n");
    KeBugCheckEx(DRIVER_VIOLATION, 0, 0, 0, 0);
}
