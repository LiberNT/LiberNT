/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Transfer loader snapshot ownership into quiescent Alpha thread state
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "pseh-loader.h"
#include "pseh-thread.h"

NTSTATUS KiAlphaPsehBindLoaderImages(PMI_IMAGE_REGISTRY Registry)
{
    AlphaSehLease Lease = {0};
    NTSTATUS Status;
    if (AlphaSehLoaderAcquire(Registry, &Lease) != AlphaSehCatalogSuccess) return STATUS_NOT_SUPPORTED;
    Status = KiAlphaPsehAdoptImages(&Lease);
    if (Lease.Catalog && AlphaSehCatalogRelease(&Lease) != AlphaSehCatalogSuccess) __builtin_trap();
    return Status;
}
