/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application compatibility: the cache of known programs and the data of a process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "windef.h"
#include "winbase.h"
#include "winternl.h"

/* TODO: the layout of the data is unknown, so it is empty */
#define APPCOMPAT_PROCESS_DATA_SIZE 4544

BOOL
WINAPI
BaseInitAppcompatCacheSupport(VOID)
{
    return TRUE;
}

BOOL
WINAPI
BaseCleanupAppcompatCacheSupport(
    _In_ BOOL Write)
{
    UNREFERENCED_PARAMETER(Write);
    return TRUE;
}

BOOL
WINAPI
BaseFlushAppcompatCache(VOID)
{
    return TRUE;
}

BOOL
WINAPI
BaseDumpAppcompatCache(VOID)
{
    return TRUE;
}

/* No program is known in advance, so every new process is checked */
BOOL
WINAPI
BaseCheckAppcompatCache(
    _In_opt_ PCWSTR Name,
    _In_opt_ HANDLE File,
    _In_opt_ PCWSTR Environment,
    _Out_opt_ PULONG Reason)
{
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(File);
    UNREFERENCED_PARAMETER(Environment);
    UNREFERENCED_PARAMETER(Reason);
    return FALSE;
}

BOOL
WINAPI
BaseUpdateAppcompatCache(
    _In_opt_ PCWSTR Name,
    _In_opt_ HANDLE File,
    _In_ BOOL Remove)
{
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(File);
    return Remove != FALSE;
}

/* TODO: report the policy that turns the engine off once the kernel keeps its value from the start of the system */
BOOL
WINAPI
BaseIsAppcompatInfrastructureDisabled(VOID)
{
    return FALSE;
}

DWORD
WINAPI
BaseReadAppCompatDataForProcess(
    _In_ HANDLE Process,
    _Outptr_ PVOID *Data,
    _Reserved_ PVOID Reserved)
{
    PROCESS_BASIC_INFORMATION Basic;
    PVOID ShimData, Buffer;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Reserved);
    if (!Process || !Data)
        return ERROR_INVALID_PARAMETER;

    Status = NtQueryInformationProcess(Process, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    if (NT_SUCCESS(Status))
        Status = NtReadVirtualMemory(Process, &Basic.PebBaseAddress->ShimData, &ShimData, sizeof(ShimData), NULL);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    Buffer = RtlAllocateHeap(GetProcessHeap(), HEAP_ZERO_MEMORY, APPCOMPAT_PROCESS_DATA_SIZE);
    if (!Buffer)
        return ERROR_NOT_ENOUGH_MEMORY;
    *Data = Buffer;
    return ERROR_SUCCESS;
}

VOID
WINAPI
BaseFreeAppCompatDataForProcess(
    _In_opt_ PVOID Data)
{
    RtlFreeHeap(GetProcessHeap(), 0, Data);
}
