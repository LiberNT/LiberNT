/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Processor, memory and boot facts of the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

static ULONG
BasepProcessorType(const SYSTEM_PROCESSOR_INFORMATION *Processor)
{
    switch (Processor->ProcessorArchitecture)
    {
        case PROCESSOR_ARCHITECTURE_INTEL:
            if (Processor->ProcessorLevel == 3)
                return PROCESSOR_INTEL_386;
            if (Processor->ProcessorLevel == 4)
                return PROCESSOR_INTEL_486;
            return PROCESSOR_INTEL_PENTIUM;

        case PROCESSOR_ARCHITECTURE_AMD64:
            return PROCESSOR_AMD_X8664;

        default:
            return 0;
    }
}

static VOID
BasepFillSystemInfo(LPSYSTEM_INFO Info,
                    const SYSTEM_BASIC_INFORMATION *Basic,
                    const SYSTEM_PROCESSOR_INFORMATION *Processor)
{
    ASSERT(Basic->PageSize != 0);
    ASSERT(Basic->MaximumUserModeAddress > Basic->MinimumUserModeAddress);

    Info->wProcessorArchitecture = Processor->ProcessorArchitecture;
    Info->wReserved = 0;
    Info->dwPageSize = Basic->PageSize;
    Info->lpMinimumApplicationAddress = (PVOID)Basic->MinimumUserModeAddress;
    Info->lpMaximumApplicationAddress = (PVOID)Basic->MaximumUserModeAddress;
    Info->dwActiveProcessorMask = Basic->ActiveProcessorsAffinityMask;
    Info->dwNumberOfProcessors = Basic->NumberOfProcessors;
    Info->dwProcessorType = BasepProcessorType(Processor);
    Info->dwAllocationGranularity = Basic->AllocationGranularity;
    Info->wProcessorLevel = Processor->ProcessorLevel;
    Info->wProcessorRevision = Processor->ProcessorRevision;
}

VOID
WINAPI
GetSystemInfo(LPSYSTEM_INFO lpSystemInfo)
{
    SYSTEM_BASIC_INFORMATION Basic;
    SYSTEM_PROCESSOR_INFORMATION Processor;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemBasicInformation, &Basic, sizeof(Basic), NULL);
    if (NT_SUCCESS(Status))
        Status = NtQuerySystemInformation(SystemProcessorInformation, &Processor, sizeof(Processor), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return;
    }
    BasepFillSystemInfo(lpSystemInfo, &Basic, &Processor);
}

static BOOLEAN
BasepIsX86Family(USHORT Architecture)
{
    return Architecture == PROCESSOR_ARCHITECTURE_INTEL || Architecture == PROCESSOR_ARCHITECTURE_AMD64;
}

static BOOLEAN
BasepRunsAmd64(VOID)
{
    SYSTEM_SUPPORTED_PROCESSOR_ARCHITECTURES_INFORMATION Machines[8];
    HANDLE Process = NULL;
    ULONG Index;

    RtlZeroMemory(Machines, sizeof(Machines));
    if (!NT_SUCCESS(NtQuerySystemInformationEx(SystemSupportedProcessorArchitectures2,
                                               &Process, sizeof(Process),
                                               Machines, sizeof(Machines), NULL)))
    {
        return FALSE;
    }

    for (Index = 0; Index < RTL_NUMBER_OF(Machines) && Machines[Index].Machine; Index++)
    {
        if (Machines[Index].Machine == IMAGE_FILE_MACHINE_AMD64 && Machines[Index].UserMode)
            return TRUE;
    }
    return FALSE;
}

VOID
WINAPI
GetNativeSystemInfo(LPSYSTEM_INFO lpSystemInfo)
{
    SYSTEM_BASIC_INFORMATION Basic;
    SYSTEM_PROCESSOR_INFORMATION Processor, Own;
    NTSTATUS Status;

    Status = RtlGetNativeSystemInformation(SystemBasicInformation, &Basic, sizeof(Basic), NULL);
    if (NT_SUCCESS(Status))
        Status = RtlGetNativeSystemInformation(SystemProcessorInformation, &Processor, sizeof(Processor), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return;
    }

    /* An emulated x86 process keeps its own view, on a system that calls itself x64 when it can run x64 programs. */
    if (!BasepIsX86Family(Processor.ProcessorArchitecture) &&
        NT_SUCCESS(NtQuerySystemInformation(SystemProcessorInformation, &Own, sizeof(Own), NULL)) &&
        BasepIsX86Family(Own.ProcessorArchitecture))
    {
        GetSystemInfo(lpSystemInfo);
        if (Own.ProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL && BasepRunsAmd64())
            lpSystemInfo->wProcessorArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
        return;
    }

    BasepFillSystemInfo(lpSystemInfo, &Basic, &Processor);
}

SIZE_T
WINAPI
GetLargePageMinimum(VOID)
{
    return SharedUserData->LargePageMinimum;
}

BOOL
WINAPI
IsProcessorFeaturePresent(DWORD ProcessorFeature)
{
    return RtlIsProcessorFeaturePresent(ProcessorFeature);
}

BOOL
WINAPI
GetSystemRegistryQuota(PDWORD pdwQuotaAllowed, PDWORD pdwQuotaUsed)
{
    SYSTEM_REGISTRY_QUOTA_INFORMATION Quota;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemRegistryQuotaInformation, &Quota, sizeof(Quota), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    if (pdwQuotaAllowed)
        *pdwQuotaAllowed = Quota.RegistryQuotaAllowed;
    if (pdwQuotaUsed)
        *pdwQuotaUsed = Quota.RegistryQuotaUsed;
    return TRUE;
}

BOOL
WINAPI
GetSystemFileCacheSize(PSIZE_T lpMinimumFileCacheSize, PSIZE_T lpMaximumFileCacheSize, PDWORD lpFlags)
{
    SYSTEM_FILECACHE_INFORMATION Cache;
    NTSTATUS Status;

    Status = NtQuerySystemInformation(SystemFileCacheInformationEx, &Cache, sizeof(Cache), NULL);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    *lpMinimumFileCacheSize = Cache.MinimumWorkingSet;
    *lpMaximumFileCacheSize = Cache.MaximumWorkingSet;
    *lpFlags = Cache.Flags;
    return TRUE;
}

BOOL
WINAPI
SetSystemFileCacheSize(SIZE_T MinimumFileCacheSize, SIZE_T MaximumFileCacheSize, DWORD Flags)
{
    const DWORD MaximumBits = FILE_CACHE_MAX_HARD_ENABLE | FILE_CACHE_MAX_HARD_DISABLE;
    const DWORD MinimumBits = FILE_CACHE_MIN_HARD_ENABLE | FILE_CACHE_MIN_HARD_DISABLE;
    SYSTEM_FILECACHE_INFORMATION Cache;
    NTSTATUS Status;

    if ((Flags & ~(MaximumBits | MinimumBits)) ||
        (Flags & MaximumBits) == MaximumBits ||
        (Flags & MinimumBits) == MinimumBits)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    RtlZeroMemory(&Cache, sizeof(Cache));
    Cache.MinimumWorkingSet = MinimumFileCacheSize;
    Cache.MaximumWorkingSet = MaximumFileCacheSize;
    Cache.Flags = Flags;
    Status = NtSetSystemInformation(SystemFileCacheInformationEx, &Cache, sizeof(Cache));
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
GetLogicalProcessorInformation(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION Buffer, PDWORD ReturnLength)
{
    NTSTATUS Status;

    if (!ReturnLength)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    Status = NtQuerySystemInformation(SystemLogicalProcessorInformation, Buffer, *ReturnLength, ReturnLength);
    if (!NT_SUCCESS(Status))
    {
        BaseSetLastNTError(Status == STATUS_INFO_LENGTH_MISMATCH ? STATUS_BUFFER_TOO_SMALL : Status);
        return FALSE;
    }
    return TRUE;
}

BOOL
WINAPI
GetOsSafeBootMode(PDWORD Flags)
{
    if (!Flags)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    *Flags = SharedUserData->SafeBootMode;
    return TRUE;
}

/* TODO: the package state functions are not implemented */
HRESULT
WINAPI
OpenStateExplicit(PVOID Arg1, PVOID Arg2)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    return E_NOTIMPL;
}

HRESULT
WINAPI
CloseState(PVOID StateHandle)
{
    UNREFERENCED_PARAMETER(StateHandle);
    return E_NOTIMPL;
}

HRESULT
WINAPI
GetStateSettingsFolder(PVOID Arg1, PVOID Arg2, PVOID Arg3)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);
    return E_NOTIMPL;
}
