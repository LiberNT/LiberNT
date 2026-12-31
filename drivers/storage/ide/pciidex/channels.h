/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the files of the controller device and of its channel devices share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "pciidex.h"

/* The IRP can be gone when this returns */
FORCEINLINE
NTSTATUS
PciIdeXCompleteIrp(
    _Inout_ PIRP Irp,
    _In_ NTSTATUS Status)
{
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}

/* controller.c ***************************************************************/

CODE_SEG("PAGE")
NTSTATUS
PciIdeXControllerPnp(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _Inout_ PIRP Irp);

/* controllerpci.c ************************************************************/

CODE_SEG("PAGE")
NTSTATUS
PciIdeXReadConfiguration(
    _Inout_ PATA_CONTROLLER Controller,
    _In_opt_ PCM_RESOURCE_LIST ResourcesTranslated);

CODE_SEG("PAGE")
VOID
PciIdeXReleaseAddressRanges(
    _Inout_ PATA_CONTROLLER Controller);

/* children.c *****************************************************************/

CODE_SEG("PAGE")
NTSTATUS
PciIdeXReportChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _Inout_ PIRP Irp);

CODE_SEG("PAGE")
VOID
PciIdeXBindChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt);

CODE_SEG("PAGE")
VOID
PciIdeXUnbindChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt);

CODE_SEG("PAGE")
VOID
PciIdeXRemoveChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt);

/* channel.c ******************************************************************/

/* The caller holds the remove lock with this tag. It is released, and the device is gone when this returns */
CODE_SEG("PAGE")
VOID
PciIdeXDeleteChannel(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_opt_ PVOID LockTag);

/* channelid.c ****************************************************************/

/* The PnP manager frees the copy of the text that it gets */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXReturnText(
    _Inout_ PIRP Irp,
    _In_reads_bytes_(Length) PCWSTR Text,
    _In_ SIZE_T Length);

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelId(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp);

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelText(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp);

/* channelif.c ****************************************************************/

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelInterface(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp);

/* channelres.c ***************************************************************/

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelResources(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp);

CODE_SEG("PAGE")
NTSTATUS
PciIdeXQueryChannelRequirements(
    _In_ PPDO_DEVICE_EXTENSION PdoExt,
    _Inout_ PIRP Irp);

/* chanops.c ******************************************************************/

CHANNEL_ABORT_CHANNEL AtaChannelAbort;
CHANNEL_SET_MODE AtaChannelSetModes;
CHANNEL_DOWNGRADE_INTERFACE_SPEED AtaChannelReduceSpeed;
CODE_SEG("PAGE") CHANNEL_SET_DEVICE_DATA AtaChannelSetDriveData;
CODE_SEG("PAGE") CHANNEL_GET_INIT_TASK_FILE AtaChannelGetDriveCommands;

/* chipset/pata_controller.c **************************************************/

CODE_SEG("PAGE") ATA_CONTROLLER_PROBE PciIdeProbeController;

/* FALSE as well for a controller that does not tell */
CODE_SEG("PAGE")
BOOLEAN
PciIdeIsChannelOff(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel);

/* chipset/pata_channel.c *****************************************************/

CODE_SEG("PAGE") CONTROLLER_ATTACH_CHANNEL PataAttachChannel;
CODE_SEG("PAGE") ATA_CHANNEL_ALLOCATE PataAllocateTable;
CODE_SEG("PAGE") ATA_CHANNEL_FREE PataFreeTable;
ATA_CHANNEL_INTERRUPTS PataSwitchInterrupts;

CODE_SEG("PAGE")
NTSTATUS
PataConnectInterrupt(
    _In_ PCHANNEL_DATA_PATA ChanData);

CODE_SEG("PAGE")
VOID
PataReleaseChannel(
    _In_ PCHANNEL_DATA_PATA ChanData);

/* chipset/pata_mode.c ********************************************************/

/* The only mode function that evaluates ACPI methods: called at PASSIVE_LEVEL, without the controller lock */
ATA_TIMING_ROUTINE PciIdeSetFirmwareMode;

/* chipset/pata_timing.c ******************************************************/

ULONG
AtaGetModeCycleTime(
    _In_ ULONG Mode);
