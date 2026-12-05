/*
 * PROJECT:     LiberNT Cache Manager
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     External cache registration and dirty page reporting
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ccnt.h"

#define CC_NT_EXTERNAL_TAG 'xeCC'

typedef struct _CC_NT_EXTERNAL_CACHE
{
    LIST_ENTRY Links;
    PFILE_OBJECT FileObject;
    PEXTERNAL_CACHE_CALLBACK_EX Callback;
    CC_DIRTY_PAGES_INFO Info;
} CC_NT_EXTERNAL_CACHE, *PCC_NT_EXTERNAL_CACHE;

static LIST_ENTRY CcNtExternalCaches = { &CcNtExternalCaches, &CcNtExternalCaches };
static KSPIN_LOCK CcNtExternalCacheLock;

NTSTATUS
NTAPI
CcRegisterExternalCacheEx(
    _In_ PFILE_OBJECT FileObject,
    _In_ PEXTERNAL_CACHE_CALLBACK_EX Callback,
    _Out_ PVOID *ExternalCacheContext)
{
    PCC_NT_EXTERNAL_CACHE Cache;
    KIRQL OldIrql;

    if (ExternalCacheContext == NULL)
        return STATUS_INVALID_PARAMETER;
    *ExternalCacheContext = NULL;
    if (FileObject == NULL || Callback == NULL)
        return STATUS_INVALID_PARAMETER;

    Cache = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Cache), CC_NT_EXTERNAL_TAG);
    if (Cache == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    ObReferenceObject(FileObject);
    Cache->FileObject = FileObject;
    Cache->Callback = Callback;

    KeAcquireSpinLock(&CcNtExternalCacheLock, &OldIrql);
    InsertTailList(&CcNtExternalCaches, &Cache->Links);
    KeReleaseSpinLock(&CcNtExternalCacheLock, OldIrql);

    /* TODO: the lazy writer does not hand external caches their dirty page targets */
    *ExternalCacheContext = Cache;
    return STATUS_SUCCESS;
}

VOID
NTAPI
CcUnregisterExternalCacheEx(
    _In_ PVOID ExternalCacheContext)
{
    PCC_NT_EXTERNAL_CACHE Cache = ExternalCacheContext;
    KIRQL OldIrql;

    if (Cache == NULL)
        return;

    KeAcquireSpinLock(&CcNtExternalCacheLock, &OldIrql);
    RemoveEntryList(&Cache->Links);
    KeReleaseSpinLock(&CcNtExternalCacheLock, OldIrql);

    ObDereferenceObject(Cache->FileObject);
    ExFreePoolWithTag(Cache, CC_NT_EXTERNAL_TAG);
}

NTSTATUS
NTAPI
CcUpdateExternalCacheInfoEx(
    _In_ PVOID ExternalCacheContext,
    _In_ PCC_DIRTY_PAGES_INFO DirtyPagesInfo)
{
    PCC_NT_EXTERNAL_CACHE Cache = ExternalCacheContext;
    KIRQL OldIrql;

    if (Cache == NULL || DirtyPagesInfo == NULL)
        return STATUS_INVALID_PARAMETER;
    if (DirtyPagesInfo->CurrentDirtyPages < 0 || DirtyPagesInfo->CurrentCleanLockedCachedPages < 0 ||
        DirtyPagesInfo->CurrentPagesQueuedForWriting < 0)
        return STATUS_INVALID_PARAMETER;

    KeAcquireSpinLock(&CcNtExternalCacheLock, &OldIrql);
    Cache->Info.Version = DirtyPagesInfo->Version;
    Cache->Info.CurrentDirtyPages = DirtyPagesInfo->CurrentDirtyPages;
    Cache->Info.CurrentCleanLockedCachedPages = DirtyPagesInfo->CurrentCleanLockedCachedPages;
    Cache->Info.CurrentPagesQueuedForWriting = DirtyPagesInfo->CurrentPagesQueuedForWriting;
    KeReleaseSpinLock(&CcNtExternalCacheLock, OldIrql);
    return STATUS_SUCCESS;
}
