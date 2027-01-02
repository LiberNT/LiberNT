/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Private ownership of executable NVS system mappings
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once
#include <mm/include/misys.h>

typedef struct _MI_IMAGE_BACKING MI_IMAGE_BACKING, *PMI_IMAGE_BACKING;
NTSTATUS MiImageBackingAllocate(PMI_SYSTEM, ULONG, VOID (*)(PVOID), PVOID, PMI_IMAGE_BACKING *);
NTSTATUS MiImageBackingReference(PMI_IMAGE_BACKING);
VOID MiImageBackingDereference(PMI_IMAGE_BACKING);
ULONG64 MiImageBackingAddress(PMI_IMAGE_BACKING);
ULONG MiImageBackingPages(PMI_IMAGE_BACKING);

struct _MI_IMAGE_CATALOG_OPERATIONS;
typedef struct _MI_IMAGE_REGISTRY
{
    MI_MUTEX Lock;
    PMI_SYSTEM System;
    PMI_IMAGE_BACKING Head;
    const struct _MI_IMAGE_CATALOG_OPERATIONS *CatalogOperations;
    PVOID CatalogContext;
} MI_IMAGE_REGISTRY, *PMI_IMAGE_REGISTRY;
VOID MiImageRegistryInitialize(PMI_IMAGE_REGISTRY, PMI_SYSTEM);
NTSTATUS MiImageRegistryAllocate(PMI_IMAGE_REGISTRY, PMI_SYSTEM, ULONG, VOID (*)(PVOID), PVOID, PULONG64);
NTSTATUS MiImageRegistryRegisterResident(PMI_IMAGE_REGISTRY, ULONG64, ULONG);
NTSTATUS MiImageRegistryReference(PMI_IMAGE_REGISTRY, ULONG64, PMI_IMAGE_BACKING *);
NTSTATUS MiImageRegistryRemove(PMI_IMAGE_REGISTRY, ULONG64);
NTSTATUS MiImageRegistryRetire(PMI_IMAGE_REGISTRY, ULONG64, VOID (*)(PVOID), PVOID);
NTSTATUS MiImageRegistryDecommit(PMI_IMAGE_REGISTRY, ULONG64, ULONG);

typedef struct _MI_IMAGE_CATALOG_OPERATIONS
{
    NTSTATUS (*Initialize)(PMI_IMAGE_REGISTRY, PVOID *);
    NTSTATUS (*Admit)(PVOID, ULONG64);
    NTSTATUS (*Remove)(PVOID, ULONG64);
    NTSTATUS (*Collect)(PVOID);
    NTSTATUS (*Shutdown)(PVOID);
} MI_IMAGE_CATALOG_OPERATIONS;
const MI_IMAGE_CATALOG_OPERATIONS *MiGetImageCatalogOperations(VOID);
NTSTATUS MiImageCatalogInitialize(PMI_IMAGE_REGISTRY, const MI_IMAGE_CATALOG_OPERATIONS *);
NTSTATUS MiImageCatalogAdmit(PMI_IMAGE_REGISTRY, ULONG64);
NTSTATUS MiImageCatalogRemove(PMI_IMAGE_REGISTRY, ULONG64);
NTSTATUS MiImageCatalogCollect(PMI_IMAGE_REGISTRY);
NTSTATUS MiImageCatalogShutdown(PMI_IMAGE_REGISTRY);
