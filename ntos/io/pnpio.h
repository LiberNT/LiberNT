/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Resource descriptor walking and printing for the PnP manager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

PCM_PARTIAL_RESOURCE_DESCRIPTOR
NTAPI
PipGetNextCmPartialDescriptor(
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR CmDescriptor);

VOID
NTAPI
PipDumpCmResourceDescriptor(
    _In_ PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor,
    _In_ ULONG DebugLevel);

BOOLEAN
PipIsProducer(
    _In_ INTERFACE_TYPE InterfaceType,
    _In_opt_ const CM_PARTIAL_RESOURCE_DESCRIPTOR *Resource,
    _In_opt_ const IO_RESOURCE_DESCRIPTOR *Request,
    _In_ ULONG Remaining);

BOOLEAN
LbpWaitingForController(
    _In_ PDEVICE_OBJECT Object);

BOOLEAN
LbpIsPciBus(
    _In_ PDEVICE_OBJECT Object,
    _In_ ULONG Number);
