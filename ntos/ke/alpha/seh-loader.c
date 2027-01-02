/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Publish dynamic NVS image sets and release retired snapshots outside loader control locks
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "seh-loader.h"

#ifndef MI_PASSIVE_MUTEX
typedef FAST_MUTEX MI_PASSIVE_MUTEX;
#define MI_PASSIVE_INIT(l) ExInitializeFastMutex(l)
#define MI_PASSIVE_ACQUIRE(l) ExAcquireFastMutex(l)
#define MI_PASSIVE_RELEASE(l) ExReleaseFastMutex(l)
#define MI_PASSIVE_DESTROY(l) ((VOID)(l))
#endif

typedef struct AlphaLoaderSnapshot
{
    AlphaSehBackedSnapshot *Backing;
    struct AlphaLoaderSnapshot *Next;
} AlphaLoaderSnapshot;

typedef struct AlphaLoader
{
    MI_PASSIVE_MUTEX Lock;
    PMI_IMAGE_REGISTRY Registry;
    AlphaSehCatalog Catalog;
    AlphaLoaderSnapshot *Owners;
    ULONG64 *Addresses;
    size_t Count;
    NTSTATUS Coverage;
} AlphaLoader;

static NTSTATUS Initialize(PMI_IMAGE_REGISTRY Registry, PVOID *Output)
{
    AlphaLoader *Loader;
    if (!Registry || !Output || *Output) return STATUS_INVALID_PARAMETER;
    Loader = MI_ALLOCATE(sizeof(*Loader));
    if (!Loader) return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Loader, sizeof(*Loader));
    MI_PASSIVE_INIT(&Loader->Lock);
    Loader->Registry = Registry;
    *Output = Loader;
    return STATUS_SUCCESS;
}

static NTSTATUS Build(AlphaLoader *Loader, const ULONG64 *Addresses, size_t Count, AlphaLoaderSnapshot **Output)
{
    AlphaLoaderSnapshot *Node;
    NTSTATUS Status;
    *Output = NULL;
    if (!Count) return STATUS_SUCCESS;
    Node = MI_ALLOCATE(sizeof(*Node));
    if (!Node) return STATUS_INSUFFICIENT_RESOURCES;
    Node->Backing = NULL; Node->Next = NULL;
    Status = AlphaSehBackingCreate(Loader->Registry, Addresses, Count, &Node->Backing);
    if (!NT_SUCCESS(Status)) { MI_FREE(Node); return Status; }
    *Output = Node;
    return STATUS_SUCCESS;
}

static NTSTATUS Publish(AlphaLoader *Loader, AlphaLoaderSnapshot *Node)
{
    AlphaSehCatalogStatus Status = AlphaSehCatalogPublish(&Loader->Catalog,
        Node ? AlphaSehBackingSnapshot(Node->Backing) : NULL);
    MI_ASSERT(Status == AlphaSehCatalogSuccess);
    if (Status != AlphaSehCatalogSuccess) return STATUS_NOT_SUPPORTED;
    if (Node) { Node->Next = Loader->Owners; Loader->Owners = Node; }
    return STATUS_SUCCESS;
}

static void Destroy(AlphaLoaderSnapshot *Node)
{
    while (Node)
    {
        AlphaLoaderSnapshot *Next = Node->Next;
        NTSTATUS Status = AlphaSehBackingDestroy(&Node->Backing);
        MI_ASSERT(NT_SUCCESS(Status));
        (VOID)Status;
        MI_FREE(Node); Node = Next;
    }
}

static NTSTATUS Admit(PVOID Context, ULONG64 Address)
{
    AlphaLoader *Loader = Context;
    AlphaLoaderSnapshot *Node = NULL;
    ULONG64 *Addresses = NULL;
    size_t Index, Count;
    NTSTATUS Status;
    if (!Loader) return STATUS_INVALID_PARAMETER;
    MI_PASSIVE_ACQUIRE(&Loader->Lock);
    for (Index = 0; Index < Loader->Count && Loader->Addresses[Index] != Address; ++Index) {}
    if (Index < Loader->Count && NT_SUCCESS(Loader->Coverage))
    { MI_PASSIVE_RELEASE(&Loader->Lock); return STATUS_SUCCESS; }
    Count = Loader->Count + (Index == Loader->Count);
    if (Count < Loader->Count || Count > SIZE_MAX / sizeof(*Addresses))
    { MI_PASSIVE_RELEASE(&Loader->Lock); return STATUS_INSUFFICIENT_RESOURCES; }
    Addresses = MI_ALLOCATE(Count * sizeof(*Addresses));
    if (!Addresses) { MI_PASSIVE_RELEASE(&Loader->Lock); return STATUS_INSUFFICIENT_RESOURCES; }
    for (Index = 0; Index < Loader->Count; ++Index) Addresses[Index] = Loader->Addresses[Index];
    if (Count > Loader->Count) Addresses[Loader->Count] = Address;
    Status = Build(Loader, Addresses, Count, &Node);
    if (Status == STATUS_NOT_SUPPORTED && Loader->Count >= 2)
    {
        MI_PASSIVE_RELEASE(&Loader->Lock);
        if (Addresses) MI_FREE(Addresses);
        Destroy(Node);
        return STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status)) Status = Publish(Loader, Node);
    if (NT_SUCCESS(Status))
    {
        ULONG64 *Previous = Loader->Addresses;
        Loader->Addresses = Addresses; Loader->Count = Count; Addresses = Previous; Node = NULL;
        __atomic_store_n(&Loader->Coverage, STATUS_SUCCESS, __ATOMIC_RELEASE);
    }
    MI_PASSIVE_RELEASE(&Loader->Lock);
    if (Addresses) MI_FREE(Addresses);
    Destroy(Node);
    return Status;
}

static NTSTATUS Remove(PVOID Context, ULONG64 Address)
{
    AlphaLoader *Loader = Context;
    AlphaLoaderSnapshot *Node = NULL;
    ULONG64 *Addresses = NULL;
    size_t Index, Out, Count;
    NTSTATUS Status, Failure;
    if (!Loader) return STATUS_INVALID_PARAMETER;
    MI_PASSIVE_ACQUIRE(&Loader->Lock);
    for (Index = 0; Index < Loader->Count && Loader->Addresses[Index] != Address; ++Index) {}
    if (Index == Loader->Count) { MI_PASSIVE_RELEASE(&Loader->Lock); return STATUS_SUCCESS; }
    Count = Loader->Count - 1;
    Failure = STATUS_SUCCESS;
    if (Count)
    {
        Addresses = MI_ALLOCATE(Count * sizeof(*Addresses));
        if (!Addresses) Failure = STATUS_INSUFFICIENT_RESOURCES;
        else
        {
            for (Out = 0; Out < Count; ++Out) Addresses[Out] = Loader->Addresses[Out + (Out >= Index)];
            Failure = Build(Loader, Addresses, Count, &Node);
        }
    }
    Status = Publish(Loader, Node);
    if (NT_SUCCESS(Status))
    {
        for (Out = Index; Out < Count; ++Out) Loader->Addresses[Out] = Loader->Addresses[Out + 1];
        Loader->Count = Count; Node = NULL;
        __atomic_store_n(&Loader->Coverage, Failure, __ATOMIC_RELEASE);
    }
    MI_PASSIVE_RELEASE(&Loader->Lock);
    if (Addresses) MI_FREE(Addresses);
    Destroy(Node);
    return Status;
}

static NTSTATUS Collect(PVOID Context)
{
    AlphaLoader *Loader = Context;
    AlphaLoaderSnapshot *Dispose = NULL, *Candidate = NULL;
    AlphaSehSnapshot *Retired = NULL;
    NTSTATUS Status = STATUS_SUCCESS;
    AlphaSehCatalogStatus Collected;
    if (!Loader) return STATUS_INVALID_PARAMETER;
    MI_PASSIVE_ACQUIRE(&Loader->Lock);
    if (!NT_SUCCESS(Loader->Coverage))
    {
        Status = Build(Loader, Loader->Addresses, Loader->Count, &Candidate);
        if (NT_SUCCESS(Status)) Status = Publish(Loader, Candidate);
        if (NT_SUCCESS(Status))
        { Candidate = NULL; __atomic_store_n(&Loader->Coverage, STATUS_SUCCESS, __ATOMIC_RELEASE); }
    }
    if (!NT_SUCCESS(Status))
    {
        MI_PASSIVE_RELEASE(&Loader->Lock);
        Destroy(Candidate);
        return Status;
    }
    Collected = AlphaSehCatalogCollect(&Loader->Catalog, &Retired);
    if (Collected == AlphaSehCatalogBusy && NT_SUCCESS(Status)) Status = STATUS_CANT_WAIT;
    MI_ASSERT(Collected == AlphaSehCatalogSuccess || Collected == AlphaSehCatalogBusy);
    while (Retired)
    {
        AlphaLoaderSnapshot **Link, *Node;
        AlphaSehSnapshot *Next = Retired->RetiredNext;
        for (Link = &Loader->Owners; *Link && AlphaSehBackingSnapshot((*Link)->Backing) != Retired; Link = &(*Link)->Next) {}
        MI_ASSERT(*Link != NULL);
        Node = *Link; *Link = Node->Next;
        Retired->RetiredNext = NULL;
        Node->Next = Dispose; Dispose = Node;
        Retired = Next;
    }
    MI_PASSIVE_RELEASE(&Loader->Lock);
    Destroy(Candidate); Destroy(Dispose);
    return Status;
}

static NTSTATUS Shutdown(PVOID Context)
{
    AlphaLoader *Loader = Context;
    if (!Loader) return STATUS_INVALID_PARAMETER;
    MI_PASSIVE_ACQUIRE(&Loader->Lock);
    if (Loader->Count || Loader->Owners || __atomic_load_n(&Loader->Catalog.Readers, __ATOMIC_SEQ_CST))
    { MI_PASSIVE_RELEASE(&Loader->Lock); return STATUS_CANT_WAIT; }
    MI_PASSIVE_RELEASE(&Loader->Lock);
    MI_PASSIVE_DESTROY(&Loader->Lock);
    if (Loader->Addresses) MI_FREE(Loader->Addresses);
    MI_FREE(Loader);
    return STATUS_SUCCESS;
}

const MI_IMAGE_CATALOG_OPERATIONS AlphaSehImageCatalogOperations = {Initialize, Admit, Remove, Collect, Shutdown};

const MI_IMAGE_CATALOG_OPERATIONS *MiGetImageCatalogOperations(VOID)
{
    return &AlphaSehImageCatalogOperations;
}

AlphaSehCatalogStatus AlphaSehLoaderAcquire(PMI_IMAGE_REGISTRY Registry, AlphaSehLease *Lease)
{
    AlphaLoader *Loader;
    if (!Registry || Registry->CatalogOperations != &AlphaSehImageCatalogOperations) return AlphaSehCatalogInvalid;
    Loader = __atomic_load_n(&Registry->CatalogContext, __ATOMIC_ACQUIRE);
    return Loader ? AlphaSehCatalogAcquire(&Loader->Catalog, Lease) : AlphaSehCatalogInvalid;
}

NTSTATUS AlphaSehLoaderCoverage(PMI_IMAGE_REGISTRY Registry)
{
    AlphaLoader *Loader;
    if (!Registry || Registry->CatalogOperations != &AlphaSehImageCatalogOperations) return STATUS_INVALID_PARAMETER;
    Loader = __atomic_load_n(&Registry->CatalogContext, __ATOMIC_ACQUIRE);
    return Loader ? __atomic_load_n(&Loader->Coverage, __ATOMIC_ACQUIRE) : STATUS_INVALID_PARAMETER;
}
