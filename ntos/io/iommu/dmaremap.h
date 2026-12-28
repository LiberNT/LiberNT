/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DMA remapping: what the kinds of hardware have in common
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <drivers/acpi/acpi.h>

#define TAG_DMA_REMAP 'mrDI'
#define IOP_DMA_ENTRIES 512
#define IOP_DMA_ADDRESS_MASK 0x000FFFFFFFFFF000ULL

struct _IOMMU_DMA_DOMAIN
{
    LIST_ENTRY Link;
    PULONG64 Table;
    ULONG Id;
    LONG Devices;
};

/* Level 0 is the one with 4 KB pages. All routines run with the lock of the remapping code held. */
typedef struct _IOP_DMA_HARDWARE
{
    ULONG Levels;
    /* Bit 0 for 2 MB pages, bit 1 for 1 GB pages */
    ULONG LargePages;
    /* Identifiers below the first one are the hardware code's own */
    ULONG FirstDomain;
    ULONG MaximumDomains;
    ULONG64 (*TableEntry)(_In_ ULONG64 Address, _In_ ULONG Level);
    ULONG64 (*PageEntry)(_In_ ULONG64 Address, _In_ ULONG Level, _In_ ULONG Access);
    BOOLEAN (*IsPage)(_In_ ULONG64 Entry, _In_ ULONG Level);
    ULONG (*PageAccess)(_In_ ULONG64 Entry);
    /* Turns translation on; devices without a domain keep the addresses they always used */
    NTSTATUS (*Enable)(VOID);
    /* Turns translation on again, with the same tables, where a sleep state turned it off */
    VOID (*Wake)(VOID);
    NTSTATUS (*CheckDevice)(_In_ USHORT RequesterId);
    VOID (*SetDevice)(_In_ USHORT RequesterId, _In_opt_ PIOMMU_DMA_DOMAIN Domain);
    VOID (*Invalidate)(_In_ PIOMMU_DMA_DOMAIN Domain);
} IOP_DMA_HARDWARE, *PIOP_DMA_HARDWARE;

PULONG64
IopDmaAllocateTable(VOID);

/* For hardware that cannot let devices through untranslated */
PIOMMU_DMA_DOMAIN
IopDmaCreateIdentityDomain(VOID);

BOOLEAN
IopDmaBridgeBuses(
    _In_ UCHAR Bus,
    _In_ UCHAR Device,
    _In_ UCHAR Function,
    _Out_ PUCHAR FirstBus,
    _Out_ PUCHAR LastBus);

PVOID
IopDmaReadFirmwareTable(
    _In_ ULONG Signature,
    _In_ ULONG MinimumLength);

const IOP_DMA_HARDWARE *
IopFindIntelRemapping(VOID);

const IOP_DMA_HARDWARE *
IopFindAmdRemapping(VOID);
