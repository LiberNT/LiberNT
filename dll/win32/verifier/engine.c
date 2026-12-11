/*
 * PROJECT:     Application verifier
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Verifier engine initialization and heap table
 * COPYRIGHT:   Copyright 2025 LiberNT contributors
 */

#include "dph.h"

/* Forward declaration of the provider descriptor in verifier.c */
extern RTL_VERIFIER_PROVIDER_DESCRIPTOR AVrfpProvider;

/* DPH global flags live in dph.c */
extern ULONG RtlpDphGlobalFlags;

/*
 * Engine state captured from the helper table. The engine must be able to
 * run before the process heap exists, so all of this is static storage.
 */
HANDLE AVrfpImageFileOptionsKey;
PVOID AVrfpNtdllBase;
RTL_VERIFIER_NTDLLHEAPFREE_CALLBACK AVrfpHelperHeapFreeNotification;

/*
 * Heap table entries that the engine does not implement. Windows shares a
 * single stub between the Extend and Zero entries; a failing stub is the
 * correct behavior for entries with no meaning for page heaps.
 */
static
PVOID
NTAPI
AVrfpHeapEntryNotImplemented(VOID)
{
    return NULL;
}

static
BOOLEAN
NTAPI
AVrfpHeapEntryFalse(VOID)
{
    return FALSE;
}

/*
 * The heap table ntdll copies into its own static storage after the engine
 * initialization. Entry order is part of the engine contract:
 * Allocate, ReAllocate, Free, Create, Destroy, Extend, GetProcessHeaps,
 * Walk, Lock, Unlock, IsHeapLocked, Validate, SetUserValue, GetUserInfo,
 * SetUserFlags, Serialize, Size, Compact, Zero, QueryVerifierOptions,
 * SetVerifierOptions.
 */
RTL_VERIFIER_HEAP_TABLE AVrfpHeapTable =
{
    sizeof(AVrfpHeapTable),
    AVrfDebugPageHeapAllocate,
    AVrfDebugPageHeapReAllocate,
    AVrfDebugPageHeapFree,
    AVrfDebugPageHeapCreate,
    AVrfDebugPageHeapDestroy,
    AVrfpHeapEntryNotImplemented,   /* ExtendHeap */
    AVrfpHeapEntryNotImplemented,   /* GetProcessHeaps */
    AVrfpHeapEntryNotImplemented,   /* WalkHeap */
    AVrfDebugPageHeapLock,
    AVrfDebugPageHeapUnlock,
    AVrfpHeapEntryFalse,            /* IsHeapLocked */
    AVrfDebugPageHeapValidate,
    AVrfDebugPageHeapSetUserValue,
    AVrfDebugPageHeapGetUserInfo,
    AVrfDebugPageHeapSetUserFlags,
    AVrfpHeapEntryNotImplemented,   /* SerializeHeap */
    AVrfDebugPageHeapSizeOfHeap,
    AVrfpHeapEntryNotImplemented,   /* CompactHeap */
    AVrfpHeapEntryNotImplemented,   /* ZeroHeap */
    AVrfpHeapEntryNotImplemented,   /* QueryVerifierOptions */
    AVrfpHeapEntryNotImplemented    /* SetVerifierOptions */
};

/*
 * Whether a heap being created should become a full page heap. Verifier
 * normal heap semantics (fill patterns checked at free time on top of the
 * backing normal heap) are not implemented yet, so heaps that would use
 * them fall back to plain normal heaps for now.
 */
BOOLEAN
NTAPI
AVrfpShouldUsePageHeap(VOID)
{
    /* The global page heap bit requests full page heap for every heap */
    if (NtCurrentPeb()->NtGlobalFlag & FLG_HEAP_PAGE_ALLOCS)
        return TRUE;

    /* So does the full page heap verifier flag */
    if (AVrfpProvider.VerifierFlags & RTL_VRF_FLG_FULL_PAGE_HEAP)
        return TRUE;

    return FALSE;
}

/*
 * Engine initialization for DLL_PROCESS_VERIFIER_TABLE. ntdll passes the
 * address of a pointer to the helper table as the context. The engine
 * validates the table, captures what it needs and publishes its own
 * objects back through it. This runs before the process heap exists, so
 * it must not allocate memory or use the CRT.
 */
BOOL
NTAPI
AVrfpInitializeEngine(_Inout_ PRTL_VERIFIER_HELPER_TABLE *HelperTablePointer)
{
    PRTL_VERIFIER_HELPER_TABLE HelperTable;

    if (!HelperTablePointer)
        return FALSE;

    HelperTable = *HelperTablePointer;
    if (!HelperTable || HelperTable->Length != sizeof(RTL_VERIFIER_HELPER_TABLE))
        return FALSE;

    /* Capture what the engine needs from ntdll */
    AVrfpImageFileOptionsKey = HelperTable->ImageFileOptionsKey;
    AVrfpNtdllBase = HelperTable->NtdllBase;
    AVrfpHelperHeapFreeNotification = HelperTable->AvrfInternalHeapFreeNotification;

    /* Publish the engine objects back to ntdll */
    HelperTable->PageHeapFlags = &RtlpDphGlobalFlags;
    HelperTable->HeapTable = &AVrfpHeapTable;
    HelperTable->ProviderDescriptor = &AVrfpProvider;

    return TRUE;
}
