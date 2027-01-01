/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Releasing a DLL, and taking down what nothing needs any more
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

typedef VOID (NTAPI *PSE_DLL_UNLOADED)(PLDR_DATA_TABLE_ENTRY LdrEntry);

/* Modules without a reference, linked by HashLinks, that wait for their last call */
static LIST_ENTRY LdrpUnloadHead = { &LdrpUnloadHead, &LdrpUnloadHead };

/* From here on no lookup finds the modules. The last one initialized goes first. */
static
VOID
LdrpCollectUnusedModules(VOID)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList, Link = Head->Blink;
    PLDR_DATA_TABLE_ENTRY LdrEntry;

    while (Link != Head)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        Link = Link->Blink;
        if (LdrEntry->DdagNode->LoadCount != 0)
            continue;

        if (ShowSnaps)
            DPRINT1("LDR: %wZ is not used any more\n", &LdrEntry->FullDllName);
        if (g_ShimsEnabled)
            ((PSE_DLL_UNLOADED)RtlDecodeSystemPointer(g_pfnSE_DllUnloaded))(LdrEntry);

        RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
        RemoveEntryList(&LdrEntry->InInitializationOrderLinks);
        RemoveEntryList(&LdrEntry->InMemoryOrderLinks);
        RemoveEntryList(&LdrEntry->HashLinks);
        LdrEntry->InMemoryOrderLinks.Flink = NULL;
        LdrpGetModuleHandleCache = NULL;
        LdrpLoadedDllHandleCache = NULL;
        RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);

        InsertTailList(&LdrpUnloadHead, &LdrEntry->HashLinks);
    }
}

static
VOID
LdrpDetachModule(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_EXTENDED Frame;

    LdrpRecordUnloadEvent(LdrEntry);

    if (LdrEntry->EntryPoint != NULL && (LdrEntry->Flags & LDRP_PROCESS_ATTACH_CALLED))
    {
        if (ShowSnaps)
            DPRINT1("LDR: Calling the entry point %p of %wZ for the last time\n", LdrEntry->EntryPoint, &LdrEntry->BaseDllName);

        RtlZeroMemory(&Frame, sizeof(Frame));
        Frame.Size = sizeof(Frame);
        Frame.Format = RTL_CALLER_ALLOCATED_ACTIVATION_CONTEXT_STACK_FRAME_FORMAT_WHISTLER;
        RtlActivateActivationContextUnsafeFast(&Frame, LdrEntry->EntryPointActivationContext);
        _SEH2_TRY
        {
            LdrpCallProcessCallbacks(LdrEntry, DLL_PROCESS_DETACH, NULL, NULL);
        }
        _SEH2_FINALLY
        {
            RtlDeactivateActivationContextUnsafeFast(&Frame);
        }
        _SEH2_END;
    }
    LdrpReleaseTlsData(LdrEntry);
}

static
VOID
LdrpDiscardModule(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    const PVOID DllBase = LdrEntry->DllBase;

    if (NtCurrentPeb()->NtGlobalFlag & FLG_HEAP_ENABLE_TAIL_CHECK)
        AVrfDllUnloadNotification(LdrEntry);
    if (LdrEntry->Flags & LDRP_LOAD_NOTIFICATIONS_SENT)
        LdrpSendDllNotifications(LdrEntry, LDR_DLL_NOTIFICATION_REASON_UNLOADED);
    LdrpArchUnregisterScp(LdrEntry);

    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
    LdrpRemoveImageRange(LdrEntry);
    RemoveEntryList(&LdrEntry->InLoadOrderLinks);
    LdrEntry->Flags &= ~LDRP_IN_LEGACY_LISTS;
    LdrpGetModuleHandleCache = NULL;
    LdrpLoadedDllHandleCache = NULL;
    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);

    /* TODO: hot patching is not implemented: nothing sets ActivePatchImageBase or HotPatchState, so there is no patch image to unload */
    if (ShowSnaps)
        DPRINT1("LDR: Unmapping %wZ\n", &LdrEntry->BaseDllName);
    if (!(LdrEntry->Flags & LDR_COR_OWNS_UNMAP))
        NtUnmapViewOfSection(NtCurrentProcess(), DllBase);
    LdrUnloadAlternateResourceModule(DllBase);
    LdrpFinalizeAndDeallocateDataTableEntry(LdrEntry);
}

/* The entry points of all modules are called before the first one is unmapped. Each callback can release further modules. */
static
VOID
LdrpUnloadUnusedModules(VOID)
{
    LIST_ENTRY Detached;
    PLIST_ENTRY Link;

    InitializeListHead(&Detached);
    while (!IsListEmpty(&LdrpUnloadHead))
    {
        while (!IsListEmpty(&LdrpUnloadHead))
        {
            Link = RemoveHeadList(&LdrpUnloadHead);
            InsertTailList(&Detached, Link);
            LdrpDetachModule(CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, HashLinks));
        }
        while (!IsListEmpty(&Detached))
        {
            Link = RemoveHeadList(&Detached);
            LdrpDiscardModule(CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, HashLinks));
        }
    }
}

/* The caller holds the loader lock, or the process has a single thread yet */
static
NTSTATUS
LdrpReleaseDll(
    _In_ PVOID BaseAddress)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    BOOLEAN Released;

    if (!LdrpCheckForLoadedDllHandle(BaseAddress, &LdrEntry))
        return STATUS_DLL_NOT_FOUND;

    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
    Released = LdrpAdjustReference(LdrEntry, TRUE, TRUE);
    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);
    if (!Released || LdrEntry->DdagNode->LoadCount != 0)
        return STATUS_SUCCESS;
    InterlockedIncrement((PLONG)&LdrEntry->ReferenceCount);

    /* An unload that comes from an entry point leaves the work to the one that called it */
    LdrpCollectUnusedModules();
    if (LdrpActiveUnloadCount == 1)
        LdrpUnloadUnusedModules();
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
LdrUnloadDll(
    _In_ PVOID BaseAddress)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    BOOLEAN Released = FALSE;
    NTSTATUS Status;

    if (LdrpShutdownInProgress)
        return STATUS_SUCCESS;

    /* Only the last reference needs the loader lock */
    if (!LdrpInLdrInit && !ShowSnaps && !LdrpOwnsLoaderLock())
    {
        RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
        if (LdrpCheckForLoadedDllHandle(BaseAddress, &LdrEntry))
            Released = LdrpAdjustReference(LdrEntry, TRUE, FALSE);
        RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);
    }
    if (Released)
        return STATUS_SUCCESS;

    if (!LdrpInLdrInit)
        RtlEnterCriticalSection(&LdrpLoaderLock);
    LdrpActiveUnloadCount++;
    Status = LdrpReleaseDll(BaseAddress);
    LdrpActiveUnloadCount--;
    if (!LdrpInLdrInit)
        RtlLeaveCriticalSection(&LdrpLoaderLock);
    return Status;
}

BOOLEAN
NTAPI
RtlDllShutdownInProgress(VOID)
{
    return LdrpShutdownInProgress;
}
