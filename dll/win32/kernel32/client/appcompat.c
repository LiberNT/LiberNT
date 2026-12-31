/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shim data of new processes, install mode and state of COM+
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>
#include <libernt/compat_undoc.h>

#define NDEBUG
#include <debug.h>

typedef BOOL
(WINAPI *PAPPHELP_CHECK_RUN_APP_EX)(
    _In_ HANDLE File,
    _In_opt_ PVOID Reserved1,
    _In_opt_ PVOID Reserved2,
    _In_opt_z_ PCWSTR Path,
    _In_opt_ PVOID Environment,
    _In_opt_ PVOID Reserved3,
    _In_ USHORT Machine,
    _Inout_opt_ PULONG Reason,
    _Out_ PVOID *Query,
    _Out_opt_ PULONG QuerySize,
    _Out_opt_ PVOID *SxsData,
    _Out_opt_ PULONG SxsDataSize,
    _Out_opt_ PULONG FusionFlags,
    _Out_opt_ PULONG64 Flags,
    _Out_opt_ PULONG Matched);

typedef BOOL
(WINAPI *PSDB_PACK_APP_COMPAT_DATA)(
    _In_opt_ PVOID Database,
    _In_ PVOID Query,
    _Outptr_ PVOID *Data,
    _Out_ PULONG Size);

static RTL_RUN_ONCE ApphelpOnce = RTL_RUN_ONCE_INIT;
static PVOID ApphelpCheckRunAppExEncoded, SdbPackAppCompatDataEncoded;

static
ULONG
NTAPI
BasepLoadApphelp(
    _Inout_ PRTL_RUN_ONCE Once,
    _Inout_opt_ PVOID Parameter,
    _Inout_opt_ PVOID *Context)
{
    ANSI_STRING CheckName = RTL_CONSTANT_STRING("ApphelpCheckRunAppEx"), PackName = RTL_CONSTANT_STRING("SdbPackAppCompatData");
    WCHAR PathBuffer[MAX_PATH + sizeof("\\apphelp.dll")];
    UNICODE_STRING Path;
    PVOID Module, Check, Pack;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Once);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);

    Status = RtlStringCchPrintfW(PathBuffer, RTL_NUMBER_OF(PathBuffer), L"%wZ\\apphelp.dll", &BaseWindowsSystemDirectory);
    if (!NT_SUCCESS(Status))
        return FALSE;
    RtlInitUnicodeString(&Path, PathBuffer);
    Status = LdrLoadDll(NULL, NULL, &Path, &Module);
    if (!NT_SUCCESS(Status))
        return FALSE;
    if (!NT_SUCCESS(LdrGetProcedureAddress(Module, &CheckName, 0, &Check)) ||
        !NT_SUCCESS(LdrGetProcedureAddress(Module, &PackName, 0, &Pack)))
    {
        LdrUnloadDll(Module);
        return FALSE;
    }
    ApphelpCheckRunAppExEncoded = RtlEncodeSystemPointer(Check);
    SdbPackAppCompatDataEncoded = RtlEncodeSystemPointer(Pack);
    return TRUE;
}

/* The policy "Turn off Application Compatibility Engine" */
static
BOOLEAN
BasepIsShimEngineOff(VOID)
{
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\Software\\Policies\\Microsoft\\Windows\\AppCompat");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"DisableEngine");
    OBJECT_ATTRIBUTES Attributes = RTL_CONSTANT_OBJECT_ATTRIBUTES(&KeyName, OBJ_CASE_INSENSITIVE);
    union
    {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        UCHAR Bytes[FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(ULONG)];
    } Buffer;
    ULONG Size;
    HANDLE Key;
    NTSTATUS Status;

    if (SharedUserData->SafeBootMode)
        return TRUE;
    if (!NT_SUCCESS(NtOpenKey(&Key, KEY_QUERY_VALUE, &Attributes)))
        return FALSE;
    Status = NtQueryValueKey(Key, &ValueName, KeyValuePartialInformation, &Buffer, sizeof(Buffer), &Size);
    NtClose(Key);
    return NT_SUCCESS(Status) && Buffer.Value.Type == REG_DWORD && Buffer.Value.DataLength == sizeof(ULONG) &&
           *(PULONG)Buffer.Value.Data == 1;
}

/* STATUS_ACCESS_DENIED: the compatibility engine does not let the program run */
static
NTSTATUS
BasepAskShimEngine(
    _In_ HANDLE File,
    _In_ PCWSTR Path,
    _In_opt_ PWSTR Environment,
    _In_ USHORT Machine,
    _Inout_ PVOID *ShimData,
    _Inout_ PULONG ShimDataSize,
    _Inout_ PVOID *SxsData,
    _Inout_ PULONG SxsDataSize,
    _Inout_ PULONG FusionFlags)
{
    PAPPHELP_CHECK_RUN_APP_EX CheckRunApp;
    PSDB_PACK_APP_COMPAT_DATA PackData;
    ULONG Reason = 0, QuerySize = 0, Matched = 0;
    ULONG64 Flags = 0;
    PVOID Query = NULL;
    NTSTATUS Status = STATUS_SUCCESS;

    /* Programs run without shims where the engine cannot be loaded */
    if (!NT_SUCCESS(RtlRunOnceExecuteOnce(&ApphelpOnce, BasepLoadApphelp, NULL, NULL)))
        return STATUS_SUCCESS;
    CheckRunApp = RtlDecodeSystemPointer(ApphelpCheckRunAppExEncoded);
    PackData = RtlDecodeSystemPointer(SdbPackAppCompatDataEncoded);

    if (!CheckRunApp(File, NULL, NULL, Path, Environment, NULL, Machine, &Reason, &Query, &QuerySize, SxsData, SxsDataSize,
                     FusionFlags, &Flags, &Matched))
    {
        Status = STATUS_ACCESS_DENIED;
    }
    else if (Matched && Query && !PackData(NULL, Query, ShimData, ShimDataSize))
    {
        *ShimData = NULL;
        *ShimDataSize = 0;
    }
    RtlFreeHeap(RtlGetProcessHeap(), 0, Query);
    return Status;
}

/* A process always gets shim data, empty when there is nothing to shim. BasepFreeAppCompatData frees the results */
NTSTATUS
BasepBuildShimData(
    _In_ HANDLE File,
    _In_ PCWSTR Path,
    _In_opt_ PWSTR Environment,
    _In_ USHORT Machine,
    _Outptr_ PVOID *ShimData,
    _Out_ PULONG ShimDataSize,
    _Outptr_result_maybenull_ PVOID *SxsData,
    _Out_ PULONG SxsDataSize,
    _Out_ PULONG FusionFlags)
{
    ReactOS_ShimData *Empty;
    NTSTATUS Status;

    *ShimData = *SxsData = NULL;
    *ShimDataSize = *SxsDataSize = *FusionFlags = 0;
    if (!BasepIsShimEngineOff())
    {
        Status = BasepAskShimEngine(File, Path, Environment, Machine, ShimData, ShimDataSize, SxsData, SxsDataSize, FusionFlags);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    if (*ShimData)
    {
        ASSERT(*ShimDataSize != 0);
        return STATUS_SUCCESS;
    }

    Empty = RtlAllocateHeap(RtlGetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Empty));
    if (!Empty)
        return STATUS_NO_MEMORY;
    Empty->dwSize = sizeof(*Empty);
    Empty->dwMagic = REACTOS_SHIMDATA_MAGIC;
    *ShimData = Empty;
    *ShimDataSize = sizeof(*Empty);
    return STATUS_SUCCESS;
}

VOID
WINAPI
BasepFreeAppCompatData(
    _In_opt_ PVOID ShimData,
    _In_opt_ PVOID SxsData)
{
    RtlFreeHeap(RtlGetProcessHeap(), 0, ShimData);
    RtlFreeHeap(RtlGetProcessHeap(), 0, SxsData);
}

ULONG
WINAPI
GetComPlusPackageInstallStatus(VOID)
{
    return SharedUserData->ComPlusPackage;
}

BOOL
WINAPI
SetComPlusPackageInstallStatus(
    _In_ ULONG ComPlusPackage)
{
    NTSTATUS Status = STATUS_INVALID_PARAMETER;

    if (ComPlusPackage <= 1)
        Status = NtSetSystemInformation(SystemComPlusPackage, &ComPlusPackage, sizeof(ComPlusPackage));
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

/* A system without the Remote Desktop Session Host role is always in execute mode */
BOOL
WINAPI
SetTermsrvAppInstallMode(
    _In_ BOOL bState)
{
    UNREFERENCED_PARAMETER(bState);
    return FALSE;
}

BOOL
WINAPI
TermsrvAppInstallMode(VOID)
{
    return FALSE;
}
