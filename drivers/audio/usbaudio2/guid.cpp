/*
 * PROJECT:     LiberNT USB Audio Class 2 Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Identifiers of the port class interfaces, and what pure virtual routines call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define INITGUID
#include "usbaudio2.hpp"
#include <bugcodes.h>

EXTERN_C
VOID
__cxa_pure_virtual()
{
    KeBugCheckEx(DRIVER_VIOLATION, 0, 0, 0, 0);
}
