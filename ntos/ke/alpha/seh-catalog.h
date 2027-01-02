/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Private resident native exception-image snapshots and reader leases
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include "seh.h"

struct AlphaSehCatalog;
typedef struct AlphaSehSnapshot
{
    const AlphaSehImage *const *Images;
    size_t Count;
    struct AlphaSehSnapshot *RetiredNext;
    struct AlphaSehCatalog *Owner;
} AlphaSehSnapshot;

typedef struct AlphaSehCatalog
{
    AlphaSehSnapshot *Current;
    AlphaSehSnapshot *Retired;
    uint64_t Readers;
    uint64_t Writer;
} AlphaSehCatalog;

typedef struct AlphaSehLease
{
    AlphaSehCatalog *Catalog;
    const AlphaSehSnapshot *Snapshot;
} AlphaSehLease;

typedef enum AlphaSehCatalogStatus
{
    AlphaSehCatalogSuccess, AlphaSehCatalogBusy,
    AlphaSehCatalogInvalid, AlphaSehCatalogEmpty
} AlphaSehCatalogStatus;

#ifdef __cplusplus
extern "C" {
#endif
AlphaSehCatalogStatus AlphaSehCatalogAcquire(AlphaSehCatalog *, AlphaSehLease *);
AlphaSehCatalogStatus AlphaSehCatalogRelease(AlphaSehLease *);
AlphaSehCatalogStatus AlphaSehCatalogPublish(AlphaSehCatalog *, AlphaSehSnapshot *);
AlphaSehCatalogStatus AlphaSehCatalogCollect(AlphaSehCatalog *, AlphaSehSnapshot **);
const AlphaSehImage *AlphaSehCatalogLookup(const AlphaSehLease *, uint64_t);
int AlphaSehCatalogMemoryAccess(const AlphaSehLease *, const CONTEXT *, uint64_t, unsigned);
AlphaSehStatus AlphaSehCatalogDispatch(const AlphaSehLease *, const AlphaSehThread *,
                                      const AlphaSehFault *, const CONTEXT *, CONTEXT *);
#ifdef __cplusplus
}
#endif
