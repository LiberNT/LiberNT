/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     V3D resource requirements read from the firmware device tree
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define V3D_RES_COMPATIBLE "brcm,2711-v3d"

typedef struct _V3D_RESOURCES
{
    ULONG64 HubBase;
    ULONG64 CoreBase;
    ULONG HubLength;
    ULONG CoreLength;
    ULONG Gsi;
    BOOLEAN EdgeTriggered;
} V3D_RESOURCES, *PV3D_RESOURCES;

BOOLEAN
V3dResFindHub(
    _In_ const IO_RESOURCE_REQUIREMENTS_LIST *List,
    _Out_ PULONG64 Address);

NTSTATUS
V3dResRead(
    _In_ PFDT_DRIVER_TREE Tree,
    _Out_ PV3D_RESOURCES Resources);

NTSTATUS
V3dResBuild(
    _In_ const IO_RESOURCE_REQUIREMENTS_LIST *Old,
    _In_ const V3D_RESOURCES *Resources,
    _Outptr_ PIO_RESOURCE_REQUIREMENTS_LIST *New);
