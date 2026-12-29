/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Finding a loaded module by its name or its file
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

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
    WCHAR Buffer[266];
} LDRP_MODULE_NAME, *PLDRP_MODULE_NAME;

typedef struct _LDRP_MODULE_FILE
{
    PVOID View;
    ULONG TimeDateStamp;
    ULONG SizeOfImage;
} LDRP_MODULE_FILE, *PLDRP_MODULE_FILE;

/* PRIVATE FUNCTIONS *********************************************************/

static
BOOLEAN
LdrpHasPath(
    _In_ PCUNICODE_STRING Name)
{
    ULONG i;

    for (i = 0; i < Name->Length / sizeof(WCHAR) && Name->Buffer[i] != UNICODE_NULL; i++)
    {
        if (Name->Buffer[i] == L'\\' || Name->Buffer[i] == L'/') return TRUE;
    }
    return FALSE;
}

/* Looks at the file system for a relative path: never called with the module list locked */
static
BOOLEAN
LdrpResolveModuleName(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN BaseNameOnly,
    _In_ BOOLEAN Redirected,
    _Out_ PLDRP_MODULE_NAME Resolved)
{
    /* FIXME: a full path longer than Buffer is never matched against the loaded modules */
    const ULONG Space = sizeof(Resolved->Buffer) - sizeof(UNICODE_NULL);
    ULONG Length;

    Resolved->Name = *DllName;
    Resolved->FullPath = FALSE;
    Resolved->HasWow64Suffix = FALSE;

    if (DllName->Buffer == NULL || DllName->Buffer[0] == UNICODE_NULL) return FALSE;

    if (!Redirected)
    {
        if (BaseNameOnly || !LdrpHasPath(DllName)) return TRUE;

        if (RtlDetermineDosPathNameType_U(DllName->Buffer) != RtlPathTypeRelative)
        {
            Length = RtlGetFullPathName_U(DllName->Buffer, Space, Resolved->Buffer, NULL);
        }
        else
        {
            Length = RtlDosSearchPath_U(DllPath ? DllPath : LdrpDefaultPath.Buffer, DllName->Buffer, NULL, Space,
                                        Resolved->Buffer, NULL);
        }
        if (Length == 0 || Length > Space) return FALSE;

        Resolved->Name.Buffer = Resolved->Buffer;
        Resolved->Name.Length = (USHORT)Length;
        Resolved->Name.MaximumLength = (USHORT)(Length + sizeof(UNICODE_NULL));
    }

    /* FIXME: the activation context of a redirected name is not compared */
    Resolved->FullPath = TRUE;
    Resolved->HasWow64Suffix = LdrpGetWow64SystemDllSuffix(&Resolved->Name, &LdrpWow64Directory, &Resolved->Wow64Suffix);
    return TRUE;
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

/* Opens and maps the file: never called with the module list locked */
static
BOOLEAN
LdrpMapModuleFile(
    _In_ PLDRP_MODULE_NAME Module,
    _Out_ PLDRP_MODULE_FILE Mapped)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    HANDLE File, Section;
    PIMAGE_NT_HEADERS Headers;
    IO_STATUS_BLOCK IoStatus;
    UNICODE_STRING NtPath;
    SIZE_T ViewSize = 0;
    NTSTATUS Status;

    Mapped->View = NULL;
    if (!Module->FullPath || !RtlDosPathNameToNtPathName_U(Module->Name.Buffer, &NtPath, NULL, NULL)) return FALSE;

    InitializeObjectAttributes(&ObjectAttributes, &NtPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = NtOpenFile(&File, SYNCHRONIZE | FILE_EXECUTE, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_DELETE, FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    RtlFreeHeap(RtlGetProcessHeap(), 0, NtPath.Buffer);
    if (!NT_SUCCESS(Status)) return FALSE;

    Status = NtCreateSection(&Section, SECTION_MAP_READ | SECTION_MAP_EXECUTE | SECTION_MAP_WRITE, NULL, NULL,
                             PAGE_EXECUTE, SEC_COMMIT, File);
    NtClose(File);
    if (!NT_SUCCESS(Status)) return FALSE;

    Status = NtMapViewOfSection(Section, NtCurrentProcess(), &Mapped->View, 0, 0, NULL, &ViewSize, ViewShare, 0,
                                PAGE_EXECUTE);
    NtClose(Section);
    if (!NT_SUCCESS(Status))
    {
        Mapped->View = NULL;
        return FALSE;
    }

    /* The contents of the file are untrusted, and reading them can fail */
    _SEH2_TRY
    {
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
        return FALSE;
    }
    return TRUE;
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

/* Gives the name an extension, or takes the period away that asks for none. The caller frees the new name. */
static
NTSTATUS
LdrpCompleteModuleName(
    _In_ PCUNICODE_STRING DllName,
    _Out_ PUNICODE_STRING Complete)
{
    UNICODE_STRING Name = *DllName;
    BOOLEAN HasExtension = FALSE;
    ULONG Length, i;

    for (i = Name.Length / sizeof(WCHAR); i > 0 && Name.Buffer[i - 1] != L'\\'; i--)
    {
        if (Name.Buffer[i - 1] != L'.') continue;
        HasExtension = i == Name.Length / sizeof(WCHAR) || Name.Buffer[i] != L'/';
        break;
    }
    if (HasExtension && Name.Buffer[Name.Length / sizeof(WCHAR) - 1] == L'.') Name.Length -= sizeof(WCHAR);

    Length = Name.Length + sizeof(UNICODE_NULL);
    if (!HasExtension) Length += LdrApiDefaultExtension.Length;
    if (Length >= UNICODE_STRING_MAX_BYTES) return STATUS_NAME_TOO_LONG;

    Complete->Length = 0;
    Complete->MaximumLength = (USHORT)Length;
    Complete->Buffer = RtlAllocateHeap(RtlGetProcessHeap(), 0, Length);
    if (Complete->Buffer == NULL) return STATUS_NO_MEMORY;

    RtlCopyUnicodeString(Complete, &Name);
    if (!HasExtension) RtlAppendUnicodeStringToString(Complete, &LdrApiDefaultExtension);
    ASSERT(Complete->Length + sizeof(UNICODE_NULL) == Length);
    ASSERT(Complete->Buffer[Complete->Length / sizeof(WCHAR)] == UNICODE_NULL);
    return STATUS_SUCCESS;
}

/* One look at the module list, by name or, with a mapped file, by file */
static
NTSTATUS
LdrpGetHandleFromList(
    _In_ ULONG Flags,
    _In_ BOOLEAN LockList,
    _In_ PLDRP_MODULE_NAME Module,
    _In_opt_ PLDRP_MODULE_FILE Mapped,
    _Out_opt_ PVOID *DllHandle)
{
    const BOOLEAN KeepCount = (Flags & LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT) != 0;
    const BOOLEAN Pin = (Flags & LDR_GET_DLL_HANDLE_EX_PIN) != 0;
    PLDR_DATA_TABLE_ENTRY Entry;
    PVOID DllBase = NULL;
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
    if (Found) DllBase = Entry->DllBase;

    if (LockList && KeepCount)
        RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);
    else if (LockList)
        RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);

    if (Found && DllHandle != NULL) *DllHandle = DllBase;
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
    _Out_opt_ PVOID *DllHandle)
{
    const BOOLEAN BaseNameOnly = (ULONG_PTR)DllPath == 1;
    LDRP_MODULE_NAME Module;
    LDRP_MODULE_FILE Mapped;
    UNICODE_STRING Complete;
    NTSTATUS Status;

    Status = LdrpCompleteModuleName(DllName, &Complete);
    if (!NT_SUCCESS(Status)) return Status;

    if (ShowSnaps)
    {
        DPRINT1("LDR: LdrGetDllHandleEx, searching for %wZ from %ws\n", &Complete,
                DllPath && !BaseNameOnly ? DllPath : L"");
    }

    Status = STATUS_DLL_NOT_FOUND;
    if (LdrpResolveModuleName(BaseNameOnly ? NULL : DllPath, &Complete, BaseNameOnly, Redirected, &Module))
    {
        Status = LdrpGetHandleFromList(Flags, LockList, &Module, NULL, DllHandle);
        if (Status == STATUS_DLL_NOT_FOUND && LdrpMapModuleFile(&Module, &Mapped))
        {
            Status = LdrpGetHandleFromList(Flags, LockList, &Module, &Mapped, DllHandle);
            LdrpUnmapModuleFile(&Mapped);
        }
    }

    RtlFreeHeap(RtlGetProcessHeap(), 0, Complete.Buffer);
    return Status;
}

static
BOOLEAN
LdrpResolveLoadedName(
    _In_opt_ PWSTR DllPath,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PUNICODE_STRING Complete,
    _Out_ PLDRP_MODULE_NAME Module)
{
    BOOLEAN Resolved = FALSE;

    if (!NT_SUCCESS(LdrpCompleteModuleName(DllName, Complete))) return FALSE;

    /* The search path comes from the caller: the serialized lookup reports a bad one */
    _SEH2_TRY
    {
        Resolved = LdrpResolveModuleName(DllPath, Complete, FALSE, Redirected, Module);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Resolved = FALSE;
    }
    _SEH2_END;
    if (!Resolved) RtlFreeHeap(RtlGetProcessHeap(), 0, Complete->Buffer);
    return Resolved;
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

    if (!LdrpResolveModuleName(DllPath, DllName, BaseNameOnly, Redirected, &Module)) return FALSE;

    Entry = LdrpFindModuleByName(&Module);
    if (Entry == NULL && LdrpMapModuleFile(&Module, &Mapped))
    {
        Entry = LdrpFindModuleByFile(&Mapped);
        LdrpUnmapModuleFile(&Mapped);
    }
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
    UNICODE_STRING Complete;
    BOOLEAN Found;

    if (!NT_SUCCESS(LdrpCompleteModuleName(DllName, &Complete))) return FALSE;
    Found = LdrpCheckForLoadedDll(DllPath, &Complete, FALSE, Redirected, &Entry) &&
            LdrpIsForwarderReferenced(OwnerBase, Entry);
    if (Found) *TargetBase = Entry->DllBase;
    RtlFreeHeap(RtlGetProcessHeap(), 0, Complete.Buffer);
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
    UNICODE_STRING Complete;
    NTSTATUS Status = STATUS_RETRY;

    /* The load path of the owner decides where a relative path leads, and only the loader lock keeps that path */
    if (DllPath == NULL && !Redirected && LdrpHasPath(DllName)) return STATUS_RETRY;
    if (!LdrpResolveLoadedName(DllPath, DllName, Redirected, &Complete, &Module)) return STATUS_RETRY;

    RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
    Entry = LdrpFindModuleByName(&Module);
    if (Entry != NULL && LdrpIsModuleReady(Entry) && LdrpIsForwarderReferenced(OwnerBase, Entry))
    {
        *TargetBase = Entry->DllBase;
        Status = STATUS_SUCCESS;
    }
    RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);

    RtlFreeHeap(RtlGetProcessHeap(), 0, Complete.Buffer);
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
    UNICODE_STRING Complete;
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

    RtlFreeHeap(RtlGetProcessHeap(), 0, Complete.Buffer);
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
    PUNICODE_STRING Target = &Name;
    BOOLEAN Redirected = FALSE, LockList, Locked = FALSE;
    ULONG_PTR Cookie = 0;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DllCharacteristics);

    if (DllHandle != NULL) *DllHandle = NULL;

    /* TODO: flag 4 is accepted without effect */
    if ((Flags & ~(LDR_GET_DLL_HANDLE_EX_PIN | LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT | 0x00000004)) ||
        ((Flags & LDR_GET_DLL_HANDLE_EX_PIN) && (Flags & LDR_GET_DLL_HANDLE_EX_UNCHANGED_REFCOUNT)) ||
        (DllHandle == NULL && !(Flags & LDR_GET_DLL_HANDLE_EX_PIN)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    LockList = !LdrpInLdrInit && !ShowSnaps && !LdrpOwnsLoaderLock();
    if (!LdrpInLdrInit && !LockList)
    {
        Status = LdrLockLoaderLock(0, NULL, &Cookie);
        if (!NT_SUCCESS(Status)) return Status;
        Locked = TRUE;
    }

    RtlInitEmptyUnicodeString(&Redirection, NULL, 0);
    Status = LdrpApplyFileNameRedirection(Target, &LdrApiDefaultExtension, NULL, &Redirection, &Target, &Redirected, NULL);
    if (NT_SUCCESS(Status)) Status = LdrpGetHandleByName(Flags, LockList, DllPath, Target, Redirected, DllHandle);
    if (Redirection.Buffer != NULL) RtlFreeUnicodeString(&Redirection);

    if (Locked) LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, Cookie);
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
