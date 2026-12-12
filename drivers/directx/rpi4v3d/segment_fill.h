/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Validate and initialize a CPU-visible segment range
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once
#include <stdint.h>

static inline int
V3d42FillRange(void *Base, uint64_t Capacity, uint64_t Offset, uint64_t Size, uint32_t Pattern)
{
    uint32_t *Words;
    if (!Base || ((Offset | Size) & 3) || Offset > Capacity || Size > Capacity - Offset)
        return 0;
    Words = (uint32_t *)((uint8_t *)Base + Offset);
    while (Size)
    {
        *Words++ = Pattern;
        Size -= sizeof(*Words);
    }
    return 1;
}
