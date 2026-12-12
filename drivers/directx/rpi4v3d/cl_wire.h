/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Describe native V3D bin and render queues
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once
#include <stdint.h>

#define V3D42_PT_ENTRIES (1u << 20)

typedef struct
{
    uint32_t BclStart, BclEnd, RclStart, RclEnd, Qma, Qms, Qts;
} CL42_HEADER;
