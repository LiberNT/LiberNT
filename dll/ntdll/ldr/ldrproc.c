/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The address of a routine that a loaded module exports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

/* What is looked up, in the form of an import: a name has a hint before it, an ordinal is in the thunk itself */
typedef struct _LDRP_EXPORT_NAME
{
    PIMAGE_IMPORT_BY_NAME Import;
    IMAGE_THUNK_DATA Thunk;
    ULONG_PTR Inline[16];
} LDRP_EXPORT_NAME, *PLDRP_EXPORT_NAME;

static
NTSTATUS
LdrpInitializeExportName(
    _In_opt_ PANSI_STRING Name,
    _In_ ULONG Ordinal,
    _Out_ PLDRP_EXPORT_NAME Export)
{
    ULONG Size;

    Export->Import = NULL;
    if (Name == NULL)
    {
        Export->Thunk.u1.Ordinal = Ordinal | IMAGE_ORDINAL_FLAG;
        if (Ordinal == 0)
            return STATUS_INVALID_PARAMETER;
        return Ordinal <= MAXUSHORT ? STATUS_SUCCESS : STATUS_ORDINAL_NOT_FOUND;
    }

    Size = FIELD_OFFSET(IMAGE_IMPORT_BY_NAME, Name) + Name->Length + sizeof(ANSI_NULL);
    if (Size > UNICODE_STRING_MAX_BYTES)
        return STATUS_NAME_TOO_LONG;

    Export->Import = (PIMAGE_IMPORT_BY_NAME)Export->Inline;
    if (Size > sizeof(Export->Inline))
        Export->Import = RtlAllocateHeap(RtlGetProcessHeap(), 0, Size);
    if (Export->Import == NULL)
        return STATUS_NO_MEMORY;

    Export->Import->Hint = 0;
    RtlCopyMemory(Export->Import->Name, Name->Buffer, Name->Length);
    Export->Import->Name[Name->Length] = ANSI_NULL;
    Export->Thunk.u1.AddressOfData = 0;
    return STATUS_SUCCESS;
}

static
VOID
LdrpFreeExportName(
    _Inout_ PLDRP_EXPORT_NAME Export)
{
    if (Export->Import != NULL && Export->Import != (PIMAGE_IMPORT_BY_NAME)Export->Inline)
        RtlFreeHeap(RtlGetProcessHeap(), 0, Export->Import);
}

/* On success the thunk has the address. LookupOnly: nothing is loaded for a forwarder, which gives STATUS_RETRY. */
static
NTSTATUS
LdrpSnapExport(
    _In_ PVOID ImageBase,
    _Inout_ PLDRP_EXPORT_NAME Export,
    _In_opt_ PWSTR DllPath,
    _In_ BOOLEAN LookupOnly,
    _In_opt_ PLDR_DATA_TABLE_ENTRY StaticImporter,
    _In_ PVOID ForwarderOwner)
{
    PIMAGE_EXPORT_DIRECTORY Directory;
    ULONG Size;

    Directory = RtlImageDirectoryEntryToData(ImageBase, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    if (Directory == NULL)
        return STATUS_PROCEDURE_NOT_FOUND;
    return LdrpSnapThunk(ImageBase, Export->Import, &Export->Thunk, &Export->Thunk, Directory, Size, FALSE, NULL, DllPath,
                         LookupOnly, StaticImporter, ForwarderOwner);
}

static
NTSTATUS
LdrpEnableExport(
    _In_ PLDRP_EXPORT_NAME Export)
{
#ifdef _M_AMD64
    return LdrpEnableCfgExport((PVOID)Export->Thunk.u1.Function);
#else
    UNREFERENCED_PARAMETER(Export);
    return STATUS_SUCCESS;
#endif
}

/* STATUS_RETRY sends the caller to the lookup that holds the loader lock */
static
NTSTATUS
LdrpLookupProcedureAddress(
    _In_ PVOID BaseAddress,
    _Inout_ PLDRP_EXPORT_NAME Export,
    _In_opt_ PWSTR DllPath,
    _In_ PVOID ForwarderOwner)
{
    const IMAGE_THUNK_DATA Thunk = Export->Thunk;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    BOOLEAN Found, Ready;
    NTSTATUS Status;

    RtlAcquireSRWLockShared(&LdrpModuleDatatableLock);
    Found = LdrpCheckForLoadedDllHandle(BaseAddress, &LdrEntry);
    Ready = Found && LdrpIsModuleReady(LdrEntry);
    RtlReleaseSRWLockShared(&LdrpModuleDatatableLock);
    if (!Found)
        return STATUS_DLL_NOT_FOUND;
    if (!Ready)
        return STATUS_RETRY;

    /* Without the lock the module can go away at any time */
    _SEH2_TRY
    {
        Status = LdrpSnapExport(BaseAddress, Export, DllPath, TRUE, NULL, ForwarderOwner);
        if (NT_SUCCESS(Status))
            Status = LdrpEnableExport(Export);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = STATUS_RETRY;
    }
    _SEH2_END;

    if (Status == STATUS_RETRY)
        Export->Thunk = Thunk;
    return Status;
}

/* A forwarder can have loaded a DLL: that one is the last in the initialization order */
static
NTSTATUS
LdrpInitializeForwardedDll(VOID)
{
    PLIST_ENTRY Head = &NtCurrentPeb()->Ldr->InInitializationOrderModuleList;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    NTSTATUS Result;

    LdrEntry = CONTAINING_RECORD(Head->Blink, LDR_DATA_TABLE_ENTRY, InInitializationOrderLinks);
    if (IsListEmpty(Head) || LdrpIsModuleReady(LdrEntry))
        return STATUS_SUCCESS;

    _SEH2_TRY
    {
        Result = LdrpRunInitializeRoutines(NULL);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (!NT_SUCCESS(Result))
    {
        DPRINT1("Initialization routine failed with 0x%08x\n", Result);
        LdrUnloadDll(LdrEntry->DllBase);
    }
    return Result;
}

/* The caller holds the loader lock, or the process has a single thread yet */
static
NTSTATUS
LdrpFindProcedureAddress(
    _In_ PVOID BaseAddress,
    _Inout_ PLDRP_EXPORT_NAME Export,
    _In_ BOOLEAN ExecuteInit,
    _In_opt_ PWSTR DllPath,
    _In_opt_ PLDR_DATA_TABLE_ENTRY StaticImporter,
    _In_ PVOID ForwarderOwner)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    NTSTATUS Status;

    if (!LdrpCheckForLoadedDllHandle(BaseAddress, &LdrEntry))
    {
        DPRINT1("Invalid base address %p\n", BaseAddress);
        return STATUS_DLL_NOT_FOUND;
    }

    Status = LdrpSnapExport(LdrEntry->DllBase, Export, DllPath, FALSE, StaticImporter, ForwarderOwner);
    if (NT_SUCCESS(Status) && ExecuteInit)
        Status = LdrpInitializeForwardedDll();
    if (NT_SUCCESS(Status) && StaticImporter == NULL)
        Status = LdrpEnableExport(Export);
    return Status;
}

NTSTATUS
NTAPI
LdrpGetProcedureAddress(
    _In_ PVOID BaseAddress,
    _In_opt_ _When_(Ordinal == 0, _Notnull_) PANSI_STRING Name,
    _In_opt_ _When_(Name == NULL, _In_range_(>, 0)) ULONG Ordinal,
    _Out_ PVOID *ProcedureAddress,
    _In_ BOOLEAN ExecuteInit,
    _In_opt_ PWSTR DllPath,
    _In_opt_ PLDR_DATA_TABLE_ENTRY StaticImporter,
    _In_ PVOID ForwarderOwner)
{
    LDRP_EXPORT_NAME Export;
    NTSTATUS Status;

    if (ShowSnaps)
        DPRINT1("LDR: LdrGetProcedureAddress of %Z, ordinal %lx\n", Name, Ordinal);

    Status = LdrpInitializeExportName(Name, Ordinal, &Export);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_RETRY;
    if (StaticImporter == NULL && !LdrpInLdrInit && !ShowSnaps && !LdrpOwnsLoaderLock())
        Status = LdrpLookupProcedureAddress(BaseAddress, &Export, DllPath, ForwarderOwner);

    if (Status == STATUS_RETRY)
    {
        if (!LdrpInLdrInit)
            RtlEnterCriticalSection(&LdrpLoaderLock);
        _SEH2_TRY
        {
            Status = LdrpFindProcedureAddress(BaseAddress, &Export, ExecuteInit, DllPath, StaticImporter, ForwarderOwner);
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!LdrpInLdrInit)
            RtlLeaveCriticalSection(&LdrpLoaderLock);
    }

    LdrpFreeExportName(&Export);
    if (NT_SUCCESS(Status))
        *ProcedureAddress = (PVOID)Export.Thunk.u1.Function;
    return Status;
}

NTSTATUS
NTAPI
LdrGetProcedureAddressEx(
    _In_ PVOID BaseAddress,
    _In_opt_ _When_(Ordinal == 0, _Notnull_) PANSI_STRING Name,
    _In_opt_ _When_(Name == NULL, _In_range_(>, 0)) ULONG Ordinal,
    _Out_ PVOID *ProcedureAddress,
    _In_ ULONG Flags)
{
    const BOOLEAN ExecuteInit = !(Flags & LDR_GET_PROCEDURE_ADDRESS_DONT_RECORD_FORWARDER);
    NTSTATUS Status;

    Status = LdrpGetProcedureAddress(BaseAddress, Name, Ordinal, ProcedureAddress, ExecuteInit, NULL, NULL, BaseAddress);
    if (!NT_SUCCESS(Status))
        *ProcedureAddress = NULL;
    return Status;
}

NTSTATUS
NTAPI
LdrGetProcedureAddress(
    _In_ PVOID BaseAddress,
    _In_opt_ _When_(Ordinal == 0, _Notnull_) PANSI_STRING Name,
    _In_opt_ _When_(Name == NULL, _In_range_(>, 0)) ULONG Ordinal,
    _Out_ PVOID *ProcedureAddress)
{
    return LdrGetProcedureAddressEx(BaseAddress, Name, Ordinal, ProcedureAddress, 0);
}

static
BOOLEAN
LdrpIsInImage(
    _In_ ULONG ImageSize,
    _In_ ULONG Rva,
    _In_ ULONG Count,
    _In_ ULONG ElementSize)
{
    return Rva < ImageSize && Count <= (ImageSize - Rva) / ElementSize;
}

/* Reads the export directory and nothing else: a forwarder has no address of its own */
PVOID
NTAPI
RtlFindExportedRoutineByName(
    _In_ PVOID BaseAddress,
    _In_ PCSTR RoutineName)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(BaseAddress);
    ULONG ImageSize, Size, Low = 0, High, Middle, Index, Rva;
    PIMAGE_EXPORT_DIRECTORY Directory;
    PUCHAR Base = BaseAddress;
    PULONG Names;
    int Order;

    Directory = RtlImageDirectoryEntryToData(BaseAddress, TRUE, IMAGE_DIRECTORY_ENTRY_EXPORT, &Size);
    if (Headers == NULL || Directory == NULL || Size < sizeof(*Directory))
        return NULL;
    ImageSize = Headers->OptionalHeader.SizeOfImage;
    if (!LdrpIsInImage(ImageSize, (ULONG)((PUCHAR)Directory - Base), 1, sizeof(*Directory)) ||
        !LdrpIsInImage(ImageSize, Directory->AddressOfNames, Directory->NumberOfNames, sizeof(ULONG)) ||
        !LdrpIsInImage(ImageSize, Directory->AddressOfNameOrdinals, Directory->NumberOfNames, sizeof(USHORT)) ||
        !LdrpIsInImage(ImageSize, Directory->AddressOfFunctions, Directory->NumberOfFunctions, sizeof(ULONG)))
    {
        return NULL;
    }

    Names = (PULONG)(Base + Directory->AddressOfNames);
    High = Directory->NumberOfNames;
    while (Low < High)
    {
        Middle = Low + (High - Low) / 2;
        if (Names[Middle] >= ImageSize)
            return NULL;
        Order = strncmp(RoutineName, (PCSTR)(Base + Names[Middle]), ImageSize - Names[Middle]);
        if (Order < 0)
        {
            High = Middle;
        }
        else if (Order > 0)
        {
            Low = Middle + 1;
        }
        else
        {
            Index = ((PUSHORT)(Base + Directory->AddressOfNameOrdinals))[Middle];
            if (Index >= Directory->NumberOfFunctions)
                return NULL;
            Rva = ((PULONG)(Base + Directory->AddressOfFunctions))[Index];
            if (Rva == 0 || (Base + Rva >= (PUCHAR)Directory && Base + Rva < (PUCHAR)Directory + Size))
                return NULL;
            return Base + Rva;
        }
    }
    return NULL;
}
