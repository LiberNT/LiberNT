/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Retain executable backing through resident snapshot publication and collection
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "seh-backing.h"

struct AlphaSehBackedSnapshot
{
    AlphaSehSnapshot Snapshot;
    AlphaSehImage *Images;
    const AlphaSehImage **Pointers;
    PMI_IMAGE_BACKING *Backings;
    size_t Count;
};

static void Release(AlphaSehBackedSnapshot *Owner)
{
    size_t Index;
    for (Index = 0; Index < Owner->Count; ++Index)
        MiImageBackingDereference(Owner->Backings[Index]);
    if (Owner->Backings) MI_FREE(Owner->Backings);
    if (Owner->Pointers) MI_FREE(Owner->Pointers);
    if (Owner->Images) MI_FREE(Owner->Images);
    MI_FREE(Owner);
}

NTSTATUS AlphaSehBackingCreate(PMI_IMAGE_REGISTRY Registry, const ULONG64 *Addresses, size_t Count,
                               AlphaSehBackedSnapshot **Output)
{
    AlphaSehBackedSnapshot *Owner;
    size_t Index;
    NTSTATUS Status;
    if (!Registry || !Addresses || !Count || !Output || *Output ||
        Count > SIZE_MAX / sizeof(*Owner->Images) || Count > SIZE_MAX / sizeof(*Owner->Pointers) ||
        Count > SIZE_MAX / sizeof(*Owner->Backings)) return STATUS_INVALID_PARAMETER;
    Owner = MI_ALLOCATE(sizeof(*Owner));
    if (!Owner) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Owner, sizeof(*Owner));
    Owner->Images = MI_ALLOCATE(Count * sizeof(*Owner->Images));
    Owner->Pointers = MI_ALLOCATE(Count * sizeof(*Owner->Pointers));
    Owner->Backings = MI_ALLOCATE(Count * sizeof(*Owner->Backings));
    if (!Owner->Images || !Owner->Pointers || !Owner->Backings)
    { Release(Owner); return STATUS_INSUFFICIENT_RESOURCES; }
    for (Index = 0; Index < Count; ++Index)
    {
        PMI_IMAGE_BACKING Backing = NULL;
        size_t Bytes;
        Status = MiImageRegistryReference(Registry, Addresses[Index], &Backing);
        if (!NT_SUCCESS(Status)) { Release(Owner); return Status; }
        Owner->Backings[Owner->Count++] = Backing;
        if (__builtin_mul_overflow((size_t)MiImageBackingPages(Backing), (size_t)PAGE_SIZE, &Bytes) ||
            AlphaSehImageFromHeader((const void *)(uintptr_t)MiImageBackingAddress(Backing),
                Bytes, &Owner->Images[Index]) != AlphaSehSuccess)
        { Release(Owner); return STATUS_NOT_SUPPORTED; }
        Owner->Pointers[Index] = &Owner->Images[Index];
    }
    if (!AlphaSehModulesValid(Owner->Pointers, Count))
    { Release(Owner); return STATUS_NOT_SUPPORTED; }
    Owner->Snapshot.Images = Owner->Pointers; Owner->Snapshot.Count = Count;
    *Output = Owner;
    return STATUS_SUCCESS;
}

AlphaSehSnapshot *AlphaSehBackingSnapshot(AlphaSehBackedSnapshot *Owner)
{
    return Owner ? &Owner->Snapshot : NULL;
}

NTSTATUS AlphaSehBackingDestroy(AlphaSehBackedSnapshot **Output)
{
    AlphaSehBackedSnapshot *Owner;
    if (!Output || !*Output) return STATUS_INVALID_PARAMETER;
    Owner = *Output;
    if (__atomic_load_n(&Owner->Snapshot.Owner, __ATOMIC_SEQ_CST) || Owner->Snapshot.RetiredNext)
        return STATUS_CANT_WAIT;
    *Output = NULL;
    Release(Owner);
    return STATUS_SUCCESS;
}
