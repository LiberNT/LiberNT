/*
 * PROJECT:     LiberNT NT User-Mode Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Loading a DLL by name, and the references and thread calls of a loaded one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>
#include <ldrname.h>

#define NDEBUG
#include <debug.h>

static
NTSTATUS
LdrpLoadDllWithLock(
    _In_opt_ PWSTR SearchPath,
    _In_ PULONG DllCharacteristics,
    _In_ PUNICODE_STRING DllName,
    _In_ BOOLEAN Redirected,
    _Out_ PVOID *BaseAddress)
{
    PUNICODE_STRING Previous;
    ULONG_PTR Cookie;
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    LdrLockLoaderLock(LDR_LOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, NULL, &Cookie);
    Previous = LdrpTopLevelDllBeingLoaded;
    if (Previous != NULL && ShowSnaps)
        DPRINT1("LDR: Recursive DLL load of \"%wZ\" while \"%wZ\" is loaded\n", DllName, Previous);

    _SEH2_TRY
    {
        LdrpTopLevelDllBeingLoaded = DllName;
        Status = LdrpLoadDll(Redirected, SearchPath, DllCharacteristics, DllName, BaseAddress, TRUE, LoadReasonDynamicLoad,
                             NULL);
    }
    _SEH2_FINALLY
    {
        LdrpTopLevelDllBeingLoaded = Previous;
        LdrUnlockLoaderLock(LDR_UNLOCK_LOADER_LOCK_FLAG_RAISE_ON_ERRORS, Cookie);
    }
    _SEH2_END;

    if (!NT_SUCCESS(Status) && Status != STATUS_NO_SUCH_FILE && Status != STATUS_DLL_NOT_FOUND &&
        Status != STATUS_OBJECT_NAME_NOT_FOUND && Status != STATUS_DLL_INIT_FAILED)
    {
        DbgPrintEx(DPFLTR_LDR_ID, DPFLTR_WARNING_LEVEL, "LDR: Loading %wZ failed with status %lx\n", DllName, Status);
    }
    return NT_SUCCESS(Status) ? STATUS_SUCCESS : Status;
}

NTSTATUS
NTAPI
DECLSPEC_HOTPATCH
LdrLoadDll(
    _In_opt_ PWSTR SearchPath,
    _In_opt_ PULONG DllCharacteristics,
    _In_ PUNICODE_STRING DllName,
    _Out_ PVOID *BaseAddress)
{
    ULONG Characteristics = DllCharacteristics != NULL ? *DllCharacteristics : 0;
    BOOLEAN Redirected, ApiSetRedirected;
    UNICODE_STRING Redirection;
    PUNICODE_STRING Target;
    NTSTATUS Status;

    Status = LdrpRedirectDllName(DllName, &Redirection, &Target, &Redirected, &ApiSetRedirected);
    _SEH2_TRY
    {
        /* The host of an API set is a system DLL like any other */
        if (ApiSetRedirected)
            Redirected = FALSE;

        if (NT_SUCCESS(Status) &&
            (LdrpInLdrInit || ShowSnaps || LdrpOwnsLoaderLock() ||
             !LdrpReferenceLoadedDll(SearchPath, Target, Redirected, BaseAddress)))
        {
            Status = LdrpLoadDllWithLock(SearchPath, &Characteristics, Target, Redirected, BaseAddress);
        }
    }
    _SEH2_FINALLY
    {
        if (Redirection.Buffer != NULL)
            RtlFreeUnicodeString(&Redirection);
    }
    _SEH2_END;
    return Status;
}

NTSTATUS
NTAPI
LdrAddRefDll(
    _In_ ULONG Flags,
    _In_ PVOID BaseAddress)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    BOOLEAN Referenced;

    if (Flags & ~LDR_ADDREF_DLL_PIN)
        return STATUS_INVALID_PARAMETER;

    RtlAcquireSRWLockExclusive(&LdrpModuleDatatableLock);
    Referenced = LdrpCheckForLoadedDllHandle(BaseAddress, &LdrEntry) &&
                 LdrpReferenceModuleLocked(LdrEntry, (Flags & LDR_ADDREF_DLL_PIN) != 0);
    RtlReleaseSRWLockExclusive(&LdrpModuleDatatableLock);
    return Referenced ? STATUS_SUCCESS : STATUS_DLL_NOT_FOUND;
}

NTSTATUS
NTAPI
LdrDisableThreadCalloutsForDll(
    _In_ PVOID BaseAddress)
{
    PLDR_DATA_TABLE_ENTRY LdrEntry;
    ULONG_PTR Cookie;
    NTSTATUS Status;

    if (LdrpShutdownInProgress)
        return STATUS_SUCCESS;

    Status = LdrLockLoaderLock(0, NULL, &Cookie);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_DLL_NOT_FOUND;
    if (LdrpCheckForLoadedDllHandle(BaseAddress, &LdrEntry))
    {
        /* The callbacks of the thread local storage are still needed */
        if (LdrEntry->TlsIndex == 0)
            LdrEntry->Flags |= LDRP_DONT_CALL_FOR_THREADS;
        Status = STATUS_SUCCESS;
    }
    LdrUnlockLoaderLock(0, Cookie);
    return Status;
}
