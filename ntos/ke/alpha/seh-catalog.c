/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Publish resident image snapshots and defer reclamation until reader quiescence
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "seh-catalog.h"

_Static_assert(__atomic_always_lock_free(sizeof(uint64_t), 0), "Native reader counters require lock-free atomics");
_Static_assert(__atomic_always_lock_free(sizeof(void *), 0), "Native image publication requires lock-free atomics");

static int Writer(AlphaSehCatalog *Catalog)
{
    uint64_t Expected = 0;
    return __atomic_compare_exchange_n(&Catalog->Writer, &Expected, 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

static void Unlock(AlphaSehCatalog *Catalog)
{
    __atomic_store_n(&Catalog->Writer, 0, __ATOMIC_SEQ_CST);
}

AlphaSehCatalogStatus AlphaSehCatalogAcquire(AlphaSehCatalog *Catalog, AlphaSehLease *Lease)
{
    uint64_t Readers;
    AlphaSehSnapshot *Snapshot;
    if (!Catalog || !Lease || Lease->Catalog || Lease->Snapshot) return AlphaSehCatalogInvalid;
    Readers = __atomic_load_n(&Catalog->Readers, __ATOMIC_SEQ_CST);
    do
    {
        if (Readers == UINT64_MAX) return AlphaSehCatalogBusy;
    } while (!__atomic_compare_exchange_n(&Catalog->Readers, &Readers, Readers + 1, 0,
        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    Snapshot = __atomic_load_n(&Catalog->Current, __ATOMIC_SEQ_CST);
    if (!Snapshot)
    {
        __atomic_fetch_sub(&Catalog->Readers, 1, __ATOMIC_SEQ_CST);
        return AlphaSehCatalogEmpty;
    }
    Lease->Catalog = Catalog; Lease->Snapshot = Snapshot;
    return AlphaSehCatalogSuccess;
}

AlphaSehCatalogStatus AlphaSehCatalogRelease(AlphaSehLease *Lease)
{
    AlphaSehCatalog *Catalog;
    uint64_t Readers;
    if (!Lease || !Lease->Catalog || !Lease->Snapshot) return AlphaSehCatalogInvalid;
    Catalog = Lease->Catalog;
    Readers = __atomic_load_n(&Catalog->Readers, __ATOMIC_SEQ_CST);
    do
    {
        if (!Readers) return AlphaSehCatalogInvalid;
    } while (!__atomic_compare_exchange_n(&Catalog->Readers, &Readers, Readers - 1, 0,
        __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    Lease->Catalog = NULL; Lease->Snapshot = NULL;
    return AlphaSehCatalogSuccess;
}

AlphaSehCatalogStatus AlphaSehCatalogPublish(AlphaSehCatalog *Catalog, AlphaSehSnapshot *Snapshot)
{
    AlphaSehSnapshot *Previous;
    if (!Catalog) return AlphaSehCatalogInvalid;
    if (!Writer(Catalog)) return AlphaSehCatalogBusy;
    if (Snapshot)
    {
        AlphaSehCatalog *Expected = NULL;
        if (!__atomic_compare_exchange_n(&Snapshot->Owner, &Expected, Catalog, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
        { Unlock(Catalog); return AlphaSehCatalogInvalid; }
        if (Snapshot->RetiredNext || !AlphaSehModulesValid(Snapshot->Images, Snapshot->Count))
        {
            __atomic_store_n(&Snapshot->Owner, NULL, __ATOMIC_SEQ_CST);
            Unlock(Catalog); return AlphaSehCatalogInvalid;
        }
    }
    Previous = __atomic_exchange_n(&Catalog->Current, Snapshot, __ATOMIC_SEQ_CST);
    if (Previous)
    {
        Previous->RetiredNext = Catalog->Retired;
        Catalog->Retired = Previous;
    }
    Unlock(Catalog);
    return AlphaSehCatalogSuccess;
}

AlphaSehCatalogStatus AlphaSehCatalogCollect(AlphaSehCatalog *Catalog, AlphaSehSnapshot **Retired)
{
    AlphaSehSnapshot *Next;
    if (!Catalog || !Retired || Retired == &Catalog->Current || Retired == &Catalog->Retired)
        return AlphaSehCatalogInvalid;
    if (!Writer(Catalog)) return AlphaSehCatalogBusy;
    Next = __atomic_load_n(&Catalog->Current, __ATOMIC_SEQ_CST);
    if (Next && Retired == &Next->RetiredNext)
    { Unlock(Catalog); return AlphaSehCatalogInvalid; }
    for (Next = Catalog->Retired; Next; Next = Next->RetiredNext)
        if (Retired == &Next->RetiredNext)
        { Unlock(Catalog); return AlphaSehCatalogInvalid; }
    if (*Retired)
    { Unlock(Catalog); return AlphaSehCatalogInvalid; }
    if (__atomic_load_n(&Catalog->Readers, __ATOMIC_SEQ_CST))
    { Unlock(Catalog); return AlphaSehCatalogBusy; }
    *Retired = Catalog->Retired; Catalog->Retired = NULL;
    for (Next = *Retired; Next;)
    {
        AlphaSehSnapshot *Current = Next;
        Next = Next->RetiredNext;
        __atomic_store_n(&Current->Owner, NULL, __ATOMIC_SEQ_CST);
    }
    Unlock(Catalog);
    return AlphaSehCatalogSuccess;
}

const AlphaSehImage *AlphaSehCatalogLookup(const AlphaSehLease *Lease, uint64_t Pc)
{
    size_t Index;
    if (!Lease || !Lease->Catalog || !Lease->Snapshot) return NULL;
    for (Index = 0; Index < Lease->Snapshot->Count; ++Index)
    {
        const AlphaSehImage *Image = Lease->Snapshot->Images[Index];
        if (Pc >= Image->Image.ImageBase && Pc - Image->Image.ImageBase < Image->Image.ImageSize) return Image;
    }
    return NULL;
}

AlphaSehStatus AlphaSehCatalogDispatch(const AlphaSehLease *Lease, const AlphaSehThread *Thread, const AlphaSehFault *Fault,
    const CONTEXT *Input, CONTEXT *Output)
{
    if (!Lease || !Lease->Catalog || !Lease->Snapshot) return AlphaSehInvalidArgument;
    return AlphaSehDispatchModules(Lease->Snapshot->Images, Lease->Snapshot->Count, Thread, Fault, Input, Output);
}

int AlphaSehCatalogMemoryAccess(const AlphaSehLease *Lease, const CONTEXT *Context, uint64_t Address, unsigned Access)
{
    const AlphaSehImage *Image;
    AlphaSehEnvironment View = {0};
    if (!Context || !(Image = AlphaSehCatalogLookup(Lease, Context->Fir))) return 0;
    View.Image = Image->Image;
    View.SectionOffset = Image->SectionOffset; View.SectionCount = Image->SectionCount;
    return AlphaSehMemoryAccess(&View, Context, Address, Access);
}
