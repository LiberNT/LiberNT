/*
 * PROJECT:     LiberNT graphics kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Retain physical render patch inputs until the packet retires
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

typedef struct DECLSPEC_ALIGN(MEMORY_ALLOCATION_ALIGNMENT) _VIDSCH_REPLAY_PATCH
{
    ULONG Fence;
    ULONG AllocationCount;
    ULONG LocationCount;
    DXGK_ALLOCATIONLIST *Allocations;
    D3DDDI_PATCHLOCATIONLIST *Locations;
} VIDSCH_REPLAY_PATCH;

C_ASSERT(sizeof(VIDSCH_REPLAY_PATCH) % TYPE_ALIGNMENT(DXGK_ALLOCATIONLIST) == 0);
C_ASSERT(sizeof(VIDSCH_REPLAY_PATCH) % TYPE_ALIGNMENT(D3DDDI_PATCHLOCATIONLIST) == 0);
C_ASSERT(sizeof(DXGK_ALLOCATIONLIST) % TYPE_ALIGNMENT(D3DDDI_PATCHLOCATIONLIST) == 0);

static NTSTATUS
VidSchpCapturePatch(
    PVIDSCH_DMA_PACKET Packet,
    const DXGK_ALLOCATIONLIST *Allocations,
    ULONG AllocationCount,
    const D3DDDI_PATCHLOCATIONLIST *Locations,
    ULONG LocationCount,
    ULONG PrivateSize)
{
    VIDSCH_REPLAY_PATCH *Patch;
    SIZE_T Size = sizeof(*Patch);

    PAGED_CODE();
    ASSERT(Packet->Tracked);
    ASSERT(!Packet->VirtualAddressing);
    ASSERT(!Packet->OwnedDriverPrivateData);
    ASSERT(!AllocationCount || Allocations);
    ASSERT(!LocationCount || Locations);
    if (AllocationCount > (MAXULONG_PTR - Size) / sizeof(*Allocations))
        return STATUS_INTEGER_OVERFLOW;
    Size += AllocationCount * sizeof(*Allocations);
    if (LocationCount > (MAXULONG_PTR - Size) / sizeof(*Locations))
        return STATUS_INTEGER_OVERFLOW;
    Size += LocationCount * sizeof(*Locations);
    if (Size > MAXULONG_PTR - (MEMORY_ALLOCATION_ALIGNMENT - 1))
        return STATUS_INTEGER_OVERFLOW;
    Size = ALIGN_UP_BY(Size, MEMORY_ALLOCATION_ALIGNMENT);
    if (PrivateSize > MAXULONG_PTR - Size)
        return STATUS_INTEGER_OVERFLOW;
    Patch = ExAllocatePoolWithTag(NonPagedPool, Size + PrivateSize, TAG_VIDSCH);
    if (!Patch)
        return STATUS_INSUFFICIENT_RESOURCES;
    Patch->Fence = 0;
    Patch->AllocationCount = AllocationCount;
    Patch->LocationCount = LocationCount;
    Patch->Allocations = AllocationCount ? (DXGK_ALLOCATIONLIST *)(Patch + 1) : NULL;
    Patch->Locations = LocationCount ? (D3DDDI_PATCHLOCATIONLIST *)((PUCHAR)(Patch + 1) + AllocationCount * sizeof(*Allocations)) : NULL;
    if (AllocationCount)
        RtlCopyMemory(Patch->Allocations, Allocations, AllocationCount * sizeof(*Allocations));
    if (LocationCount)
        RtlCopyMemory(Patch->Locations, Locations, LocationCount * sizeof(*Locations));
    Packet->OwnedDriverPrivateData = Patch;
    Packet->DriverPrivateData = PrivateSize ? (PUCHAR)Patch + Size : NULL;
    return STATUS_SUCCESS;
}

static VIDSCH_REPLAY_PATCH *
VidSchpPendingPatch(PVIDSCH_DMA_PACKET Packet)
{
    VIDSCH_REPLAY_PATCH *Patch = Packet->OwnedDriverPrivateData;

    if (!Packet->Tracked || !Patch || Packet->OwnedDriverPrivateData == Packet->DriverPrivateData)
        return NULL;
    ASSERT(!Packet->VirtualAddressing);
    ASSERT(Packet->DmaBuffer);
    ASSERT(Patch->Fence);
    return Patch->Fence != Packet->SubmissionFenceId ? Patch : NULL;
}

static NTSTATUS VidSchpRepatch(PDXGKRNL_ADAPTER Adapter, PVIDSCH_DMA_PACKET Packet, VIDSCH_REPLAY_PATCH *Patch);
