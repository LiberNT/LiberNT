/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the files of the controller device and of its channel devices share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "pciidex.h"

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

/* channelid.c ****************************************************************/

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

/* chipset/pata_channel.c *****************************************************/

CODE_SEG("PAGE")
CHANNEL_ALLOCATE_MEMORY PciIdeAllocateMemory;

CODE_SEG("PAGE")
CHANNEL_FREE_MEMORY PciIdeFreeMemory;

CHANNEL_ENABLE_INTERRUPTS PataEnableInterrupts;

/* chipset/pata_mode.c ********************************************************/

/* The only mode function that evaluates ACPI methods: called at PASSIVE_LEVEL, without the controller lock */
CHANNEL_SET_MODE_EX PciIdeSetFirmwareMode;

/* chipset/pata_timing.c ******************************************************/

ULONG
AtaGetModeCycleTime(
    _In_ ULONG Mode);
