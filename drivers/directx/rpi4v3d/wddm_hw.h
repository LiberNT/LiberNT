/*
 * PROJECT:     LiberNT BCM2711 V3D
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Hardware state owned by the render adapter while it is started
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

typedef struct
{
    PVOID Hub, Core, FirmwareMailbox;
    PULONG Grafx, Asb;
    BOOLEAN Open, PoweredOn;
    ULONG HubIdent[4], CoreIdent[3];
} V3D42_HW;

NTSTATUS V3d42OpenHardware(V3D42_HW *Hw, PDXGKRNL_INTERFACE Interface, PDEVICE_OBJECT Pdo);
NTSTATUS V3d42ResetHardware(V3D42_HW *Hw);
NTSTATUS V3d42CloseHardware(V3D42_HW *Hw);
