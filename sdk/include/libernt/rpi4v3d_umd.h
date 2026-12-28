/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Identify the Pi 4 adapter and its shared standard allocations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

#define V3D42_CLIENT_QUERY 0x51323456u
#define V3D42_CLIENT_REPLY 0x52323456u
#define V3D42_CLIENT_ABI   1u
/* Shares the Pi 5 capability word; read only on V3D 4.2 adapters. */
#define V3D42_CAP_VIRTUAL_SUBMIT (1u << 12)
typedef struct
{
    UINT Signature;
    UINT Version;
} V3D42_CLIENT_ID;
/* Private data of the standard allocations; the ICD reads it back when it opens the shared primary. */
#define V3D42_STD_ALLOCATION_MAGIC 0x53323456u
typedef struct
{
    UINT Magic;
    UINT Type;
    UINT Width;
    UINT Height;
    UINT Pitch;
    UINT SourceId;
} V3D42_STD_ALLOCATION;
