/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finding a loaded module by its name or its file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>

#define NDEBUG
#include <debug.h>

/*
 * LdrpModuleDatatableLock covers the module list and nothing else: a thread
 * that waits for a file, or runs code that replaced a system call, can come
 * back to the loader. Names are resolved and files are opened without it, and
 * what belongs to the caller is written after it is released.
 */

/* A module is looked up by its base name or by its full path */
typedef struct _LDRP_MODULE_NAME
{
    UNICODE_STRING Name;
    UNICODE_STRING Wow64Suffix;
    BOOLEAN FullPath;
    BOOLEAN HasWow64Suffix;
    LDRP_NAME_BUFFER Path;
} LDRP_MODULE_NAME, *PLDRP_MODULE_NAME;

typedef struct _LDRP_MODULE_FILE
{
    PVOID View;
    ULONG TimeDateStamp;
    ULONG SizeOfImage;
} LDRP_MODULE_FILE, *PLDRP_MODULE_FILE;

/* PRIVATE FUNCTIONS *********************************************************/

static
VOID
LdrpReleaseModuleName(
    _Inout_ PLDRP_MODULE_NAME Module)
{
    LdrpFreeNameBuffer(&Module->Path);
}

/* Looks at the file system for a relative path: never called with the module list locked. The caller releases the name. */
static
NTSTATUS
LdrpResolveModuleName(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN BaseNameOnly,
    _In_ BOOLEAN Redirected,
    _Out_ PLDRP_MODULE_NAME Resolved)
{
    PCWSTR SearchPath = DllPath != NULL ? DllPath : LdrpDefaultPath.Buffer;
    NTSTATUS Status;

    LdrpInitializeNameBuffer(&Resolved->Path);
    Resolved->Name = *DllName;
    Resolved->FullPath = FALSE;
    Resolved->HasWow64Suffix = FALSE;

    if (DllName->Buffer == NULL || DllName->Buffer[0] == UNICODE_NULL) return STATUS_DLL_NOT_FOUND;
    if (!Redirected && (BaseNameOnly || !LdrpHasSeparator(DllName))) return STATUS_SUCCESS;

    if (RtlDetermineDosPathNameType_U(DllName->Buffer) != RtlPathTypeRelative)
        Status = LdrpGetFullDllPath(DllName->Buffer, &Resolved->Path);
    else
        Status = LdrpSearchDll(&SearchPath, DllName, &Resolved->Path);
    if (!NT_SUCCESS(Status)) return Status;

    /* FIXME: the activation context of a redirected name is not compared */
    Resolved->Name = Resolved->Path.Name;
    Resolved->FullPath = TRUE;
    Resolved->HasWow64Suffix = LdrpGetWow64SystemDllSuffix(&Resolved->Name, &LdrpWow64Directory, &Resolved->Wow64Suffix);
    return STATUS_SUCCESS;
}

/* The caller holds the loader lock or LdrpModuleDatatableLock */
static
PLDR_DATA_TABLE_ENTRY
LdrpFindModuleByName(
    _In_ PLDRP_MODULE_NAME Module)
{
    PLIST_ENTRY Head, Link;
    PLDR_DATA_TABLE_ENTRY Entry;
    UNICODE_STRING Suffix;
    ULONG Hash;

    if (!Module->FullPath)
    {
        if (LdrpNtDllDataTableEntry != NULL &&
            RtlEqualUnicodeString(&Module->Name, &LdrpNtDllDataTableEntry->BaseDllName, TRUE))
        {
            return LdrpNtDllDataTableEntry;
        }

        RtlHashUnicodeString(&Module->Name, TRUE, HASH_STRING_ALGORITHM_X65599, &Hash);
        Head = &LdrpHashTable[Hash & (LDR_HASH_TABLE_ENTRIES - 1)];
        for (Link = Head->Flink; Link != Head; Link = Link->Flink)
        {
            Entry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, HashLinks);
            if (!(Entry->Flags & LDRP_REDIRECTED) && RtlEqualUnicodeString(&Module->Name, &Entry->BaseDllName, TRUE))
                return Entry;
        }
        return NULL;
    }

    Head = &NtCurrentPeb()->Ldr->InLoadOrderModuleList;
    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);

        /* A module on its way out has left this list already */
        if (Entry->InMemoryOrderLinks.Flink == NULL) continue;

        if (RtlEqualUnicodeString(&Module->Name, &Entry->FullDllName, TRUE)) return Entry;
        if (Module->HasWow64Suffix && Module->Name.Length == Entry->FullDllName.Length &&
            LdrpGetWow64SystemDllSuffix(&Entry->FullDllName, &LdrpLogicalDirectory, &Suffix) &&
            RtlEqualUnicodeString(&Module->Wow64Suffix, &Suffix, TRUE))
        {
            return Entry;
        }
    }
    return NULL;
}

/* Opens and maps the file of a full path: never called with the module list locked */
static
NTSTATUS
LdrpMapModuleFile(
    _In_ PLDRP_MODULE_NAME Module,
    _Out_ PLDRP_MODULE_FILE Mapped)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE File, Section;
    PIMAGE_DOS_HEADER DosHeader;
    PIMAGE_NT_HEADERS Headers;
    IO_STATUS_BLOCK IoStatus;
    LDRP_NAME_BUFFER NativeName;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    ASSERT(Module->FullPath);

    Mapped->View = NULL;
    LdrpInitializeNameBuffer(&NativeName);
    Status = LdrpGetNativeName(&Module->Name, &NativeName);
    if (NT_SUCCESS(Status))
    {
        InitializeObjectAttributes(&ObjectAttributes, &NativeName.Name, OBJ_CASE_INSENSITIVE, NULL, NULL);
        Status = NtOpenFile(&File, SYNCHRONIZE | FILE_EXECUTE, &ObjectAttributes, &IoStatus,
                            FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    }
    LdrpFreeNameBuffer(&NativeName);
    if (!NT_SUCCESS(Status)) return LdrpDllStatusFromFileStatus(Status);

    Status = NtCreateSection(&Section, SECTION_MAP_READ | SECTION_MAP_EXECUTE | SECTION_MAP_WRITE, NULL, NULL,
                             PAGE_EXECUTE, SEC_COMMIT, File);
    NtClose(File);
    if (!NT_SUCCESS(Status)) return Status;

    Status = NtMapViewOfSection(Section, NtCurrentProcess(), &Mapped->View, 0, 0, NULL, &ViewSize, ViewShare, 0,
                                PAGE_EXECUTE);
    NtClose(Section);
    if (!NT_SUCCESS(Status))
    {
        Mapped->View = NULL;
        return Status;
    }

    /* The contents of the file are untrusted, and reading them can fail */
    _SEH2_TRY
    {
        DosHeader = Mapped->View;
        if (ViewSize < sizeof(*DosHeader) || DosHeader->e_magic != IMAGE_DOS_SIGNATURE)
            Status = STATUS_INVALID_IMAGE_NOT_MZ;
        else
            Status = RtlImageNtHeaderEx(0, Mapped->View, ViewSize, &Headers);
        if (NT_SUCCESS(Status))
        {
            Mapped->TimeDateStamp = Headers->FileHeader.TimeDateStamp;
            Mapped->SizeOfImage = Headers->OptionalHeader.SizeOfImage;
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (!NT_SUCCESS(Status))
    {
        NtUnmapViewOfSection(NtCurrentProcess(), Mapped->View);
        Mapped->View = NULL;
    }
    return Status;
}

static
VOID
LdrpUnmapModuleFile(
    _In_ PLDRP_MODULE_FILE Mapped)
{
    if (Mapped->View != NULL) NtUnmapViewOfSection(NtCurrentProcess(), Mapped->View);
    Mapped->View = NULL;
}

/* The caller holds the loader lock or LdrpModuleDatatableLock */
static
PLDR_DATA_TABLE_ENTRY
LdrpFindModuleByFile(
    _In_ PLDRP_MODULE_FILE Mapped)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InLoadOrderModuleList, Link;
    PLDR_DATA_TABLE_ENTRY Entry;

    ASSERT(Mapped->View != NULL);

    for (Link = Head->Flink; Link != Head; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, LDR_DATA_TABLE_ENTRY, InLoadOrderLinks);
        if (Entry->InMemoryOrderLinks.Flink != NULL &&
            Entry->TimeDateStamp == Mapped->TimeDateStamp &&
            Entry->SizeOfImage == Mapped->SizeOfImage &&
            NT_SUCCESS(NtAreMappedFilesTheSame(Entry->DllBase, Mapped->View)))
        {
            return Entry;
        }
    }
    return NULL;
}

/* One look at the module list, by name or, with a mapped file, by file */
static
NTSTATUS
LdrpGetHandleFromList(
    _In_ ULONG Flags,
    _In_ BOOLEAN LockList,
    _In_ PLDRP_MODULE_NAME Module,
    _In_opt_ PLDRP_MODULE_FILE Mapped,
    _Out_ PVOID *DllBase)
{
    const BOOLEAN KeepCount = (Flags & LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT) != 0;
    const BOOLEAN Pin = (Flags & LDR_GET_DLL_HANDLE_EX_PIN) != 0;
    PLDR_DATA_TABLE_ENTRY Entry;
    BOOLEAN Found;

    if (LockList && KeepCount)
        RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
    else if (LockList)
        RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);

    if (Mapped != NULL)
    {
        Entry = LdrpFindModuleByFile(Mapped);
    }
    else
    {
        /* The lock keeps the cached module from being unloaded */
        Entry = *(PLDR_DATA_TABLE_ENTRY volatile *)&LdrpGetModuleHandleCache;
        if (Entry == NULL || Module->FullPath || (Entry->Flags & LDRP_REDIRECTED) ||
            !RtlEqualUnicodeString(&Module->Name, &Entry->BaseDllName, TRUE))
        {
            Entry = LdrpFindModuleByName(Module);
        }
    }
    if (Entry != NULL && Mapped == NULL && !Module->FullPath) LdrpGetModuleHandleCache = Entry;

    /* Only the thread that loads a module sees it before it is ready */
    Found = Entry != NULL && (!LockList || LdrpIsModuleReady(Entry));
    if (Found && !KeepCount)
        Found = LockList ? LdrpReferenceModuleLocked(Entry, Pin) : LdrpReferenceModule(Entry, Pin);
    if (Found) *DllBase = Entry->DllBase;

    if (LockList && KeepCount)
        RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);
    else if (LockList)
        RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);

    return Found ? STATUS_SUCCESS : STATUS_DLL_NOT_FOUND;
}

static
NTSTATUS
LdrpGetHandleByName(
    _In_ ULONG Flags,
    _In_ BOOLEAN LockList,
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *DllBase)
{
    const BOOLEAN BaseNameOnly = (ULONG_PTR)DllPath == 1;
    LDRP_MODULE_NAME Module;
    LDRP_MODULE_FILE Mapped;
    LDRP_NAME_BUFFER Complete;
    NTSTATUS Status;

    LdrpInitializeNameBuffer(&Complete);
    Status = LdrpCompleteDllName(DllName, &Complete);
    if (!NT_SUCCESS(Status)) return Status;

    if (ShowSnaps)
    {
        DPRINT1("LDR: LdrGetDllHandleEx, searching for %wZ from %ws\n", &Complete.Name,
                DllPath && !BaseNameOnly ? DllPath : L"");
    }

    Status = LdrpResolveModuleName(BaseNameOnly ? NULL : DllPath, &Complete.Name, BaseNameOnly, Redirected, &Module);
    if (NT_SUCCESS(Status))
    {
        Status = LdrpGetHandleFromList(Flags, LockList, &Module, NULL, DllBase);
        if (Status == STATUS_DLL_NOT_FOUND && Module.FullPath)
        {
            Status = LdrpMapModuleFile(&Module, &Mapped);
            if (NT_SUCCESS(Status)) Status = LdrpGetHandleFromList(Flags, LockList, &Module, &Mapped, DllBase);
            LdrpUnmapModuleFile(&Mapped);
        }
    }

    LdrpReleaseModuleName(&Module);
    LdrpFreeNameBuffer(&Complete);
    return Status;
}

/* On success the caller releases both names */
static
BOOLEAN
LdrpResolveLoadedName(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PLDRP_NAME_BUFFER Complete,
    _Out_ PLDRP_MODULE_NAME Module)
{
    NTSTATUS Status;

    LdrpInitializeNameBuffer(Complete);
    LdrpInitializeNameBuffer(&Module->Path);

    /* The search path comes from the caller: the serialized lookup reports a bad one */
    _SEH2_TRY
    {
        Status = LdrpCompleteDllName(DllName, Complete);
        if (NT_SUCCESS(Status)) Status = LdrpResolveModuleName(DllPath, &Complete->Name, FALSE, Redirected, Module);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    if (NT_SUCCESS(Status)) return TRUE;

    LdrpReleaseModuleName(Module);
    LdrpFreeNameBuffer(Complete);
    return FALSE;
}

static
BOOLEAN
LdrpIsForwarderReferenced(
    _In_ PVOID OwnerBase,
    _In_ PLDR_DATA_TABLE_ENTRY Target)
{
    PLDR_DATA_TABLE_ENTRY Owner;

    return Target->DdagNode->LoadCount == MAXULONG ||
           (LdrpCheckForLoadedDllHandle(OwnerBase, &Owner) && LdrpHasDependency(Owner, Target));
}

/* LOADER FUNCTIONS **********************************************************/

/* The caller holds the loader lock, or the process has a single thread yet */
BOOLEAN
NTAPI
LdrpCheckForLoadedDll(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN BaseNameOnly,
    _In_ BOOLEAN Redirected,
    _Out_ PLDR_DATA_TABLE_ENTRY *LdrEntry)
{
    LDRP_MODULE_NAME Module;
    LDRP_MODULE_FILE Mapped;
    PLDR_DATA_TABLE_ENTRY Entry;

    ASSERT(LdrpInLdrInit || LdrpOwnsLoaderLock());

    if (!NT_SUCCESS(LdrpResolveModuleName(DllPath, DllName, BaseNameOnly, Redirected, &Module)))
    {
        LdrpReleaseModuleName(&Module);
        return FALSE;
    }

    Entry = LdrpFindModuleByName(&Module);
    if (Entry == NULL && Module.FullPath && NT_SUCCESS(LdrpMapModuleFile(&Module, &Mapped)))
    {
        Entry = LdrpFindModuleByFile(&Mapped);
        LdrpUnmapModuleFile(&Mapped);
    }
    LdrpReleaseModuleName(&Module);
    if (Entry == NULL) return FALSE;

    *LdrEntry = Entry;
    return TRUE;
}

/* The caller holds the loader lock and loads the target itself when this fails */
BOOLEAN
NTAPI
LdrpFindForwarderTarget(
    _In_ PVOID OwnerBase,
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *TargetBase)
{
    PLDR_DATA_TABLE_ENTRY Entry;
    LDRP_NAME_BUFFER Complete;
    BOOLEAN Found;

    LdrpInitializeNameBuffer(&Complete);
    if (!NT_SUCCESS(LdrpCompleteDllName(DllName, &Complete))) return FALSE;
    Found = LdrpCheckForLoadedDll(DllPath, &Complete.Name, FALSE, Redirected, &Entry) &&
            LdrpIsForwarderReferenced(OwnerBase, Entry);
    if (Found) *TargetBase = Entry->DllBase;
    LdrpFreeNameBuffer(&Complete);
    return Found;
}

/* STATUS_RETRY sends the caller to the lookup that holds the loader lock */
NTSTATUS
NTAPI
LdrpFindReferencedForwarder(
    _In_ PVOID OwnerBase,
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *TargetBase)
{
    PLDR_DATA_TABLE_ENTRY Entry;
    LDRP_MODULE_NAME Module;
    LDRP_NAME_BUFFER Complete;
    NTSTATUS Status = STATUS_RETRY;

    /* The load path of the owner decides where a relative path leads, and only the loader lock keeps that path */
    if (DllPath == NULL && !Redirected && LdrpHasSeparator(DllName)) return STATUS_RETRY;
    if (!LdrpResolveLoadedName(DllPath, DllName, Redirected, &Complete, &Module)) return STATUS_RETRY;

    RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
    Entry = LdrpFindModuleByName(&Module);
    if (Entry != NULL && LdrpIsModuleReady(Entry) && LdrpIsForwarderReferenced(OwnerBase, Entry))
    {
        *TargetBase = Entry->DllBase;
        Status = STATUS_SUCCESS;
    }
    RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);

    LdrpReleaseModuleName(&Module);
    LdrpFreeNameBuffer(&Complete);
    return Status;
}

/* FALSE sends the caller to the load that holds the loader lock and also compares files */
BOOLEAN
NTAPI
LdrpReferenceLoadedDll(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *BaseAddress)
{
    PLDR_DATA_TABLE_ENTRY Entry;
    LDRP_MODULE_NAME Module;
    LDRP_NAME_BUFFER Complete;
    PVOID DllBase = NULL;
    BOOLEAN Referenced = FALSE;

#if defined(_M_ARM64)
    if (ChpeIsChpeProcess())
        return FALSE;
#endif

    if (!LdrpResolveLoadedName(DllPath, DllName, Redirected, &Complete, &Module)) return FALSE;

    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
    Entry = LdrpFindModuleByName(&Module);
    if (Entry != NULL && LdrpIsModuleInitialized(Entry)) Referenced = LdrpAdjustReference(Entry, FALSE, FALSE);
    if (Referenced) DllBase = Entry->DllBase;
    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);

    LdrpReleaseModuleName(&Module);
    LdrpFreeNameBuffer(&Complete);
    if (Referenced) *BaseAddress = DllBase;
    return Referenced;
}

/* PUBLIC FUNCTIONS **********************************************************/

NTSTATUS
NTAPI
LdrGetDllHandleEx(
    _In_ ULONG Flags,
    _In_opt_ PWSTR DllPath,
    _In_opt_ PULONG DllCharacteristics,
    _In_ PUNICODE_STRING DllName,
    _Out_opt_ PVOID *DllHandle)
{
    UNICODE_STRING Name = *DllName, Redirection;
    PUNICODE_STRING Target;
    BOOLEAN Redirected, ApiSetRedirected, LockList, Locked = FALSE;
    ULONG_PTR Cookie = 0;
    PVOID DllBase;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DllCharacteristics);

    /* TODO: flag 4 is accepted without effect */
    if ((Flags & ~(LDR_GET_DLL_HANDLE_EX_PIN | LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT | 0x00000004)) ||
        ((Flags & LDR_GET_DLL_HANDLE_EX_PIN) && (Flags & LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT)) ||
        (DllHandle == NULL && !(Flags & LDR_GET_DLL_HANDLE_EX_PIN)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    Status = LdrpRedirectDllName(&Name, &Redirection, &Target, &Redirected, &ApiSetRedirected);
    LockList = !LdrpInLdrInit && !ShowSnaps && !LdrpOwnsLoaderLock();
    _SEH2_TRY
    {
        if (NT_SUCCESS(Status) && !LdrpInLdrInit && !LockList)
        {
            Status = LdrLockLoaderLock(0, NULL, &Cookie);
            Locked = NT_SUCCESS(Status);
        }
        if (NT_SUCCESS(Status)) Status = LdrpGetHandleByName(Flags, LockList, DllPath, Target, Redirected, &DllBase);
    }
    _SEH2_FINALLY
    {
        if (Locked) LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, Cookie);
        if (Redirection.Buffer != NULL) RtlFreeUnicodeString(&Redirection);
    }
    _SEH2_END;

    if (NT_SUCCESS(Status) && DllHandle != NULL) *DllHandle = DllBase;
    return Status;
}

NTSTATUS
NTAPI
LdrGetDllHandle(
    _In_opt_ PWSTR DllPath,
    _In_opt_ PULONG DllCharacteristics,
    _In_ PUNICODE_STRING DllName,
    _Out_ PVOID *DllHandle)
{
    return LdrGetDllHandleEx(LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT, DllPath, DllCharacteristics, DllName, DllHandle);
}
