/*
 * PROJECT:     LiberNT Win32 Base API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Secure memory cache callbacks and scattered physical page mappings
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <k32.h>

#define NDEBUG
#include <debug.h>

static BOOL
BasepStatusResult(NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return TRUE;
    BaseSetLastNTError(Status);
    return FALSE;
}

BOOL
WINAPI
AddSecureMemoryCacheCallback(PSECURE_MEMORY_CACHE_CALLBACK pfnCallBack)
{
    return BasepStatusResult(RtlRegisterSecureMemoryCacheCallback((PRTL_SECURE_MEMORY_CACHE_CALLBACK)pfnCallBack));
}

BOOL
WINAPI
RemoveSecureMemoryCacheCallback(PSECURE_MEMORY_CACHE_CALLBACK pfnCallBack)
{
    return BasepStatusResult(RtlDeregisterSecureMemoryCacheCallback((PRTL_SECURE_MEMORY_CACHE_CALLBACK)pfnCallBack));
}

BOOL
WINAPI
MapUserPhysicalPagesScatter(PVOID *VirtualAddresses, ULONG_PTR NumberOfPages, PULONG_PTR PageArray)
{
    return BasepStatusResult(NtMapUserPhysicalPagesScatter(VirtualAddresses, NumberOfPages, PageArray));
}
