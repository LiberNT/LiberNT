/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Imports that are resolved when they are first used
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <delayloadhandler.h>

#define NDEBUG
#include <debug.h>

/* The descriptor has addresses relative to the image that imports */
static
PVOID
LdrpDelayRvaToAddress(
    _In_ PVOID ParentBase,
    _In_ ULONG Rva)
{
    return (PUCHAR)ParentBase + Rva;
}

static
NTSTATUS
LdrpLoadDelayedDll(
    _In_ PCSTR DllName,
    _Inout_ PVOID *ModuleHandle)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    if (*ModuleHandle != NULL)
        return STATUS_SUCCESS;
    if (!RtlCreateUnicodeStringFromAsciiz(&Name, DllName))
        return STATUS_NO_MEMORY;
    Status = LdrLoadDll(NULL, NULL, &Name, ModuleHandle);
    RtlFreeUnicodeString(&Name);
    return Status;
}

static
VOID
LdrpDescribeDelayedImport(
    _In_ PVOID ParentBase,
    _In_ PIMAGE_THUNK_DATA NameThunk,
    _Out_ PDELAYLOAD_PROC_DESCRIPTOR Import)
{
    PIMAGE_IMPORT_BY_NAME ByName;

    Import->ImportDescribedByName = !IMAGE_SNAP_BY_ORDINAL(NameThunk->u1.Ordinal);
    if (Import->ImportDescribedByName)
    {
        ByName = LdrpDelayRvaToAddress(ParentBase, (ULONG)NameThunk->u1.AddressOfData);
        Import->Description.Name = (PCSTR)ByName->Name;
    }
    else
    {
        Import->Description.Ordinal = IMAGE_ORDINAL(NameThunk->u1.Ordinal);
    }
}

static
NTSTATUS
LdrpGetDelayedImport(
    _In_ PVOID ModuleHandle,
    _In_ const DELAYLOAD_PROC_DESCRIPTOR *Import,
    _Out_ PVOID *Address)
{
    ANSI_STRING Name;

    if (!Import->ImportDescribedByName)
        return LdrGetProcedureAddress(ModuleHandle, NULL, Import->Description.Ordinal, Address);
    RtlInitAnsiString(&Name, Import->Description.Name);
    return LdrGetProcedureAddress(ModuleHandle, &Name, 0, Address);
}

/* Without a hook an import that is not there stays unresolved and gives NULL */
PVOID
NTAPI
LdrResolveDelayLoadedAPI(
    _In_ PVOID ParentBase,
    _In_ PCIMAGE_DELAYLOAD_DESCRIPTOR Descriptor,
    _In_opt_ PDELAYLOAD_FAILURE_DLL_CALLBACK DllHook,
    _In_opt_ PDELAYLOAD_FAILURE_SYSTEM_ROUTINE SystemHook,
    _In_ PIMAGE_THUNK_DATA ThunkAddress,
    _In_ ULONG Flags)
{
    PIMAGE_THUNK_DATA AddressTable = LdrpDelayRvaToAddress(ParentBase, Descriptor->ImportAddressTableRVA);
    PIMAGE_THUNK_DATA NameTable = LdrpDelayRvaToAddress(ParentBase, Descriptor->ImportNameTableRVA);
    PVOID *ModuleHandle = LdrpDelayRvaToAddress(ParentBase, Descriptor->ModuleHandleRVA);
    DELAYLOAD_INFO Information;
    PVOID Address = NULL;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Flags);

    RtlZeroMemory(&Information, sizeof(Information));
    Information.Size = sizeof(Information);
    Information.DelayloadDescriptor = Descriptor;
    Information.ThunkAddress = ThunkAddress;
    Information.TargetDllName = LdrpDelayRvaToAddress(ParentBase, Descriptor->DllNameRVA);
    LdrpDescribeDelayedImport(ParentBase, &NameTable[ThunkAddress - AddressTable], &Information.TargetApiDescriptor);

    Status = LdrpLoadDelayedDll(Information.TargetDllName, ModuleHandle);
    if (NT_SUCCESS(Status))
        Status = LdrpGetDelayedImport(*ModuleHandle, &Information.TargetApiDescriptor, &Address);
    if (NT_SUCCESS(Status))
    {
        ThunkAddress->u1.Function = (ULONG_PTR)Address;
        return Address;
    }

    Information.TargetModuleBase = *ModuleHandle;
    Information.LastError = Status;
    if (DllHook != NULL)
        return DllHook(DELAYLOAD_GPA_FAILURE, &Information);
    if (SystemHook == NULL)
        return NULL;
    if (Information.TargetApiDescriptor.ImportDescribedByName)
        return SystemHook(Information.TargetDllName, Information.TargetApiDescriptor.Description.Name);
    return SystemHook(Information.TargetDllName, (PCSTR)(ULONG_PTR)Information.TargetApiDescriptor.Description.Ordinal);
}

NTSTATUS
NTAPI
LdrResolveDelayLoadsFromDll(
    _In_ PVOID ParentBase,
    _In_ PCSTR TargetDllName,
    _In_ ULONG Flags)
{
    PIMAGE_DELAYLOAD_DESCRIPTOR Descriptor, End;
    PIMAGE_THUNK_DATA Thunk;
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Size;

    if (Flags != 0)
        return STATUS_INVALID_PARAMETER;

    Descriptor = RtlImageDirectoryEntryToData(ParentBase, TRUE, IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT, &Size);
    if (Descriptor == NULL)
        return STATUS_DLL_NOT_FOUND;

    End = Descriptor + Size / sizeof(*Descriptor);
    while (Descriptor < End && Descriptor->DllNameRVA != 0 &&
           _stricmp(LdrpDelayRvaToAddress(ParentBase, Descriptor->DllNameRVA), TargetDllName) != 0)
    {
        Descriptor++;
    }
    if (Descriptor == End || Descriptor->DllNameRVA == 0)
        return STATUS_DLL_NOT_FOUND;

    for (Thunk = LdrpDelayRvaToAddress(ParentBase, Descriptor->ImportAddressTableRVA); Thunk->u1.Function != 0; Thunk++)
    {
        if (LdrResolveDelayLoadedAPI(ParentBase, Descriptor, NULL, NULL, Thunk, 0) == NULL)
            Status = STATUS_DELAY_LOAD_FAILED;
    }
    return Status;
}
