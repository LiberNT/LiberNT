/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Observe a retained flip window through the DX surface exchange
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once
#include <libernt/dwmframe.h>
#include <libernt/rddm/flipgrant.h>

#define DWM_DX_SURFACE_PRIMARY 17u
#define DWM_PRIMARY_LATCHED 1L

typedef struct _DWM_PRIMARY_PUBLICATION
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    RXGK_PRIMARY_FRAME Frame;
} DWM_PRIMARY_PUBLICATION;

#define DWM_DX_SURFACE_FLIP_STATS 15u
#define DWM_DX_SURFACE_NOMINATE 16u

typedef struct _DWM_FLIP_STATS
{
    ULONGLONG Nominations;
    ULONGLONG Grants;
    ULONGLONG Revocations;
    ULONGLONG EventRevocations;
    ULONGLONG Window;
    ULONGLONG Presented;
    ULONGLONG RevokedAt;
    ULONGLONG Captures;
    ULONGLONG Pointers;
    ULONG SoftwarePointer;
    ULONG Scanout;
    ULONGLONG Latches;
    ULONGLONG Fallbacks;
} DWM_FLIP_STATS;

typedef union _DWM_FLIP_QUERY
{
    DWM_DX_SURFACE_EXCHANGE Exchange;
    DWM_FLIP_STATS Stats;
} DWM_FLIP_QUERY;
