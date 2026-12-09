/*
 * PROJECT:     LiberNT BCM2711 display
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Firmware-scanout display state shared by the display-only and full miniports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once
#include "scanout.h"

typedef struct
{
    PDEVICE_OBJECT Pdo;
    KMUTEX Mutex;
    PI4_SCANOUT Scanout;
    DXGKCB_QUERYVIDPNINTERFACE QueryVidPn;
    KSPIN_LOCK SystemLock;
    PUCHAR SystemPixels;
    BOOLEAN Committed;
    BOOLEAN Removed;
} PI4_DISPLAY;

static VOID Pi4Lock(PI4_DISPLAY *D)
{
    NT_ASSERT(KeGetCurrentIrql() <= APC_LEVEL);
    KeWaitForSingleObject(&D->Mutex, Executive, KernelMode, FALSE, NULL);
}
