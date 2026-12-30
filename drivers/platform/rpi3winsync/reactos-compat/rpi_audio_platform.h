/*
 * PROJECT:     LiberNT Raspberry Pi audio
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Identify boards with the Pi 4 headphone circuit
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#ifndef UNIT_TEST
extern "C" {
#include <libernt/drivers/fdtdrv.h>
}

static inline BOOLEAN
RpiAudioIsPi4()
{
    FDT_DRIVER_TREE Tree;
    NTSTATUS Status = FdtDriverOpenByCompatible("raspberrypi,4-model-b", &Tree);
    if (!NT_SUCCESS(Status))
        return FALSE;
    FdtDriverClose(&Tree);
    return TRUE;
}
#endif

static inline void
RpiAudioConvertPcmToPwm(const INT16 *Input, UINT32 *Output, ULONG Count, ULONG Range)
{
    NT_ASSERT(Range >= 2 && Range <= 65536);
    INT32 Divisor = 65536 / Range + 1;
    INT32 Silence = Range / 2;
    while (Count--)
        *Output++ = (*Input++ / Divisor) + Silence;
}
