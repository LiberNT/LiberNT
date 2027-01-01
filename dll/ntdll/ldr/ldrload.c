/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loading a DLL with its imports, or taking another reference to a loaded one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>

#define NDEBUG
#include <debug.h>

typedef VOID (NTAPI *PSE_DLL_LOADED)(PLDR_DATA_TABLE_ENTRY LdrEntry);

static
NTSTATUS
LdrpSnapNewDll(
    _In_opt_ PWSTR DllPath,
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if ((LdrEntry->Flags & (LDRP_IMAGE_DLL | LDRP_COR_IMAGE)) == LDRP_IMAGE_DLL)
        Status = LdrpWalkImportDescriptor(DllPath, LdrEntry);

    if (!NT_SUCCESS(Status))
    {
        LdrEntry->EntryPoint = NULL;
    }
    else if ((LdrEntry->Flags & (LDRP_IMAGE_DLL | LDRP_LOAD_NOTIFICATIONS_SENT)) == LDRP_IMAGE_DLL)
    {
        LdrpSendDllNotifications(LdrEntry, LDR_DLL_NOTIFICATION_REASON_LOADED);
        LdrEntry->Flags |= LDRP_LOAD_NOTIFICATIONS_SENT;
    }

    /* Unloading finds the module in this list, also one whose imports are missing */
    InsertTailList(&NtCurrentPeb()->Ldr->InInitializationOrderModuleList, &LdrEntry->InInitializationOrderLinks);
    return Status;
}

static
NTSTATUS
LdrpInitializeNewDll(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry)
{
    if (g_ShimsEnabled)
    {
        LdrEntry->Flags |= LDRP_SHIM_ENGINE_CALLOUT_SENT;
        ((PSE_DLL_LOADED)RtlDecodeSystemPointer(g_pfnSE_DllLoaded))(LdrEntry);
    }
    return LdrpRunInitializeRoutines(NULL);
}

static
NTSTATUS
LdrpLoadNewDll(
    _In_ BOOLEAN Redirected,
    _In_opt_ PWSTR DllPath,
    _In_opt_ PULONG DllCharacteristics,
    _In_z_ PWSTR DllName,
    _In_ BOOLEAN CallInit,
    _In_ LDR_DLL_LOAD_REASON LoadReason,
    _In_opt_ PLDR_DATA_TABLE_ENTRY Importer,
    _Out_ PVOID *BaseAddress)
{
    const BOOLEAN HoldEntry = LoadReason == LoadReasonDynamicLoad;
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    NTSTATUS Status;
    PVOID DllBase;

    Status = LdrpMapDll(DllPath, DllPath, DllName, DllCharacteristics, Importer, LoadReason, Redirected, &LdrEntry);
    if (!NT_SUCCESS(Status))
        return Status;
    DllBase = LdrEntry->DllBase;

    /* The caller wants the image for its data */
    if (DllCharacteristics != NULL && (*DllCharacteristics & IMAGE_FILE_EXECUTABLE_IMAGE))
    {
        LdrEntry->EntryPoint = NULL;
        LdrEntry->Flags &= ~LDRP_IMAGE_DLL;
    }

    LdrpReferenceModule(LdrEntry, FALSE);
    if (HoldEntry)
        InterlockedIncrement((PLONG)&LdrEntry->ReferenceCount);
    Status = LdrpSnapNewDll(DllPath, LdrEntry);
    if (NT_SUCCESS(Status) && CallInit && LdrpLdrDatabaseIsSetup)
        Status = LdrpInitializeNewDll(LdrEntry);
    if (HoldEntry)
        InterlockedDecrement((PLONG)&LdrEntry->ReferenceCount);

    if (!NT_SUCCESS(Status))
    {
        if (ShowSnaps)
            DbgPrint("LDR: Unloading %ws because its imports or an init routine failed; status = 0x%08lx\n", DllName, Status);
        LdrUnloadDll(DllBase);
        return Status;
    }
    *BaseAddress = DllBase;
    return Status;
}

static
NTSTATUS
LdrpReferenceExistingDll(
    _In_ PLDR_DATA_TABLE_ENTRY LdrEntry,
    _In_ BOOLEAN CallInit,
    _Out_ PVOID *BaseAddress)
{
    const PVOID DllBase = LdrEntry->DllBase;
    NTSTATUS Status = STATUS_SUCCESS;

#if defined(_M_ARM64)
    if (ChpeIsChpeProcess() && !ChpeRegisterImageCodeRanges(DllBase))
        DPRINT1("LDR: CHPE failed to register existing image code ranges for %wZ\n", &LdrEntry->BaseDllName);
#endif

    if (!LdrpReferenceModule(LdrEntry, FALSE))
        return STATUS_DLL_NOT_FOUND;

    if (CallInit && LdrpLdrDatabaseIsSetup)
        Status = LdrpInitializePendingModule(LdrEntry);
    if (NT_SUCCESS(Status))
        *BaseAddress = DllBase;
    else
        LdrUnloadDll(DllBase);
    return Status;
}

/* LdrLoadDll and the serialized forwarder lookup own the loader lock. The shim engine is loaded before there is
 * a second thread. BaseAddress is only written on success. */
NTSTATUS
NTAPI
LdrpLoadDll(
    _In_ BOOLEAN Redirected,
    _In_opt_ PWSTR DllPath,
    _In_opt_ PULONG DllCharacteristics,
    _In_ PUNICODE_STRING DllName,
    _Out_ PVOID *BaseAddress,
    _In_ BOOLEAN CallInit,
    _In_ LDR_DLL_LOAD_REASON LoadReason,
    _In_opt_ PLDR_DATA_TABLE_ENTRY Importer)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    LDRP_NAME_BUFFER Complete;
    PVOID DllBase;
    NTSTATUS Status;

    ASSERT(LdrpInLdrInit || LdrpOwnsLoaderLock());

    LdrpInitializeNameBuffer(&Complete);
    Status = LdrpCompleteDllName(DllName, &Complete);
    if (NT_SUCCESS(Status))
    {
        /* A null ends the name of the file, so it ends that of the module as well */
        Complete.Name.Length = (USHORT)(wcslen(Complete.Name.Buffer) * sizeof(WCHAR));

        if (ShowSnaps)
            DPRINT1("LDR: LdrLoadDll, loading %wZ from %ws\n", &Complete.Name, DllPath != NULL ? DllPath : L"");

        if (LdrpCheckForLoadedDll(DllPath, &Complete.Name, FALSE, Redirected, &LdrEntry))
        {
            Status = LdrpReferenceExistingDll(LdrEntry, CallInit, &DllBase);
        }
        else
        {
            Status = LdrpLoadNewDll(Redirected, DllPath, DllCharacteristics, Complete.Name.Buffer, CallInit, LoadReason,
                                    Importer, &DllBase);
        }
    }
    LdrpFreeNameBuffer(&Complete);
    if (NT_SUCCESS(Status))
        *BaseAddress = DllBase;
    return Status;
}
