/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the parts of the disk and CD-ROM device objects need from each other
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Only the port thread changes the device flags of a device in use, so a removal leaves DEVICE_PNP_STARTED set */
FORCEINLINE
BOOLEAN
AtaDevIsStarted(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    return (DevExt->Device.DeviceFlags & DEVICE_PNP_STARTED) && !(DevExt->Device.QueueFlags & QUEUE_FLAG_FROZEN_REMOVED);
}

/* dev_power.c */

/* STATUS_ADAPTER_HARDWARE_ERROR: the port needs a reset, and the work is done after it */
NTSTATUS
AtaPowerServe(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt);

VOID
AtaDeviceFlushPowerIrpQueue(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt);

/* devid.c */

CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryId(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp);

CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryText(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp);

CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryCapabilities(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp);

CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryRelations(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp);
