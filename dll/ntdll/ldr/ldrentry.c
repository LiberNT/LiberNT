/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The entries of the loaded modules and the lists they are in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>

#define NDEBUG
#include <debug.h>

/* The search path of a module that was not loaded with the default one: its forwarders need it later */
typedef struct _LDRP_MODULE_LOAD_PATH
{
    LIST_ENTRY Links;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    WCHAR DllPath[ANYSIZE_ARRAY];
} LDRP_MODULE_LOAD_PATH, *PLDRP_MODULE_LOAD_PATH;

PLDR_DATA_TABLE_ENTRY LdrpLoadedDllHandleCache, LdrpGetModuleHandleCache;

static LIST_ENTRY LdrpModuleLoadPathList = { &LdrpModuleLoadPathList, &LdrpModuleLoadPathList };

/* LOAD PATHS ****************************************************************/

static
PLDRP_MODULE_LOAD_PATH
LdrpFindModuleLoadPath(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PLDRP_MODULE_LOAD_PATH LoadPath;
    PLIST_ENTRY Link;

    for (Link = LdrpModuleLoadPathList.Flink; Link != &LdrpModuleLoadPathList; Link = Link->Flink)
    {
        LoadPath = CONTAINING_RECORD(Link, LDRP_MODULE_LOAD_PATH, Links);
        if (LoadPath->LdrEntry == LdrEntry)
            return LoadPath;
    }
    return NULL;
}

VOID
LdrpSaveModuleLoadPath(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_z_ PCWSTR DllPath)
{
    const SIZE_T Size = (wcslen(DllPath) + 1) * sizeof(WCHAR);
    PLDRP_MODULE_LOAD_PATH LoadPath;

    /* Without the memory the forwarders of the module are looked for in the default path */
    LoadPath = RtlAllocateHeap(LdrpHeap, 0, FIELD_OFFSET(LDRP_MODULE_LOAD_PATH, DllPath) + Size);
    if (LoadPath == NULL)
        return;

    LoadPath->LdrEntry = LdrEntry;
    RtlCopyMemory(LoadPath->DllPath, DllPath, Size);
    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
    InsertTailList(&LdrpModuleLoadPathList, &LoadPath->Links);
    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);
}

static
VOID
LdrpFreeModuleLoadPath(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PLDRP_MODULE_LOAD_PATH LoadPath;

    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
    LoadPath = LdrpFindModuleLoadPath(LdrEntry);
    if (LoadPath != NULL)
        RemoveEntryList(&LoadPath->Links);
    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);

    if (LoadPath != NULL)
        RtlFreeHeap(LdrpHeap, 0, LoadPath);
}

/* The caller holds the loader lock, which keeps the path */
PWSTR
NTAPI
LdrpGetModuleLoadPath(
    _In_ PVOID DllBase)
{
    PLDRP_MODULE_LOAD_PATH LoadPath;
    PLDR_DATA_TABLE_ENTRY LdrEntry;

    if (!LdrpCheckForLoadedDllHandle(DllBase, &LdrEntry))
        return NULL;
    LoadPath = LdrpFindModuleLoadPath(LdrEntry);
    return LoadPath != NULL ? LoadPath->DllPath : NULL;
}

/* ENTRIES *******************************************************************/

VOID
NTAPI
LdrpFreeUnicodeString(
    _Inout_ PUNICODE_STRING String)
{
    if (String->Buffer != NULL)
        RtlFreeHeap(LdrpHeap, 0, String->Buffer);
    RtlInitEmptyUnicodeString(String, NULL, 0);
}

PVOID
NTAPI
LdrpFetchAddressOfEntryPoint(
    _In_ PVOID ImageBase)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(ImageBase);

    if (Headers == NULL || Headers->OptionalHeader.AddressOfEntryPoint == 0)
        return NULL;
    return (PUCHAR)ImageBase + Headers->OptionalHeader.AddressOfEntryPoint;
}

PLDR_DATA_TABLE_ENTRY
NTAPI
LdrpAllocateDataTableEntry(
    _In_ PVOID BaseAddress)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(BaseAddress);
    PLDR_DATA_TABLE_ENTRY LdrEntry;

    if (Headers == NULL)
        return NULL;

    LdrEntry = RtlAllocateHeap(LdrpHeap, HEAP_ZERO_MEMORY, sizeof(LDRP_MODULE_ENTRY));
    if (LdrEntry == NULL)
        return NULL;
    if (!LdrpInitializeNode(LdrEntry))
    {
        RtlFreeHeap(LdrpHeap, 0, LdrEntry);
        return NULL;
    }

    LdrEntry->DllBase = BaseAddress;
    LdrEntry->SizeOfImage = Headers->OptionalHeader.SizeOfImage;
    LdrEntry->TimeDateStamp = Headers->FileHeader.TimeDateStamp;
    if (Headers->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR32_MAGIC)
        LdrEntry->OriginalBase = ((PIMAGE_NT_HEADERS32)Headers)->OptionalHeader.ImageBase;
    else
        LdrEntry->OriginalBase = (ULONG_PTR)((PIMAGE_NT_HEADERS64)Headers)->OptionalHeader.ImageBase;
    return LdrEntry;
}

VOID
NTAPI
LdrpInsertMemoryTableEntry(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    PPEB_LDR_DATA Lists = NtCurrentPeb()->Ldr;

    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);

    RtlHashUnicodeString(&LdrEntry->BaseDllName, TRUE, HASH_STRING_ALGORITHM_X65599, &LdrEntry->BaseNameHashValue);
    InsertTailList(&LdrpHashTable[LdrEntry->BaseNameHashValue & (LDR_HASH_TABLE_ENTRIES - 1)], &LdrEntry->HashLinks);
    InsertTailList(&Lists->InLoadOrderModuleList, &LdrEntry->InLoadOrderLinks);
    InsertTailList(&Lists->InMemoryOrderModuleList, &LdrEntry->InMemoryOrderLinks);
    LdrEntry->Flags |= LDRP_IN_LEGACY_LISTS;
    LdrEntry->DdagNode->State = LdrModulesMapped;
    LdrpInsertImageRange(LdrEntry);

    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);

    LdrpGuardInvalidateModuleCache();
}

VOID
NTAPI
LdrpRemoveMemoryTableEntry(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    LdrpArchUnregisterScp(LdrEntry);

    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);

    LdrpRemoveImageRange(LdrEntry);
    RemoveEntryList(&LdrEntry->HashLinks);
    RemoveEntryList(&LdrEntry->InLoadOrderLinks);
    RemoveEntryList(&LdrEntry->InMemoryOrderLinks);
    LdrEntry->Flags &= ~LDRP_IN_LEGACY_LISTS;
    LdrpLoadedDllHandleCache = NULL;
    LdrpGetModuleHandleCache = NULL;

    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);
}

/* The base name is the end of the full name and has no memory of its own */
VOID
NTAPI
LdrpFinalizeAndDeallocateDataTableEntry(
    _In_ PLDR_DATA_TABLE_ENTRY Entry)
{
    LdrpGuardInvalidateModuleCache();

    if (Entry->EntryPointActivationContext != NULL && Entry->EntryPointActivationContext != INVALID_HANDLE_VALUE)
    {
        RtlReleaseActivationContext(Entry->EntryPointActivationContext);
        Entry->EntryPointActivationContext = INVALID_HANDLE_VALUE;
    }

    LdrpFreeModuleLoadPath(Entry);
    LdrpFreePendingImports(Entry);
    LdrpDestroyNode(Entry);
    LdrpFreeUnicodeString(&Entry->FullDllName);
    RtlFreeHeap(LdrpHeap, 0, Entry);
}

/* The caller holds the loader lock or LdrpModuleDatatableLock */
BOOLEAN
NTAPI
LdrpCheckForLoadedDllHandle(
    _In_ PVOID Base,
    _Out_ PLDR_DATA_TABLE_ENTRY *LdrEntry)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InLoadOrderModuleList, Link;
    PLDR_DATA_TABLE_ENTRY Entry;

    Entry = *(PLDR_DATA_TABLE_ENTRY volatile *)&LdrpLoadedDllHandleCache;
    if (Entry != NULL && Entry->DllBase == Base)
    {
        *LdrEntry = Entry;
        return TRUE;
    }

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        /* A module on its way out has left the memory order list already */
        Entry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        if (Entry->DllBase == Base && Entry->InMemoryOrderLinks.Flink != NULL)
        {
            LdrpLoadedDllHandleCache = Entry;
            *LdrEntry = Entry;
            return TRUE;
        }
    }
    return FALSE;
}

/* The DLLs that the next initialization round schedules */
ULONG
NTAPI
LdrpCountUnprocessedEntries(VOID)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList, Link;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    ULONG Count = 0;

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        LdrEntry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
        if ((LdrEntry->Flags & (LDRP_IMAGE_DLL | LDRP_ENTRY_PROCESSED)) == LDRP_IMAGE_DLL && !LdrpIsModuleReady(LdrEntry))
            Count++;
    }
    return Count;
}
