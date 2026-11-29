/*
 * PROJECT:     LiberNT WFP kernel client
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     fwpkclnt.sys export surface, forwarded to netio
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    return STATUS_SUCCESS;
}

typedef struct _FWPSK_REDIRECT_HANDLE
{
    GUID ProviderGuid;
    ULONG Flags;
} FWPSK_REDIRECT_HANDLE, *PFWPSK_REDIRECT_HANDLE;

#define FWPSK_REDIRECT_TAG 'dRHf'

NTSTATUS
NTAPI
FwpsRedirectHandleCreate0(
    _In_ const GUID *ProviderGuid,
    _Reserved_ UINT32 Flags,
    _Out_ HANDLE *RedirectHandle)
{
    PFWPSK_REDIRECT_HANDLE Object;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(Flags);

    *RedirectHandle = NULL;

    Object = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Object), FWPSK_REDIRECT_TAG);
    if (Object == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Object->ProviderGuid = *ProviderGuid;
    Object->Flags = Flags;

    *RedirectHandle = (HANDLE)Object;
    return STATUS_SUCCESS;
}

VOID
NTAPI
FwpsRedirectHandleDestroy0(
    _In_ HANDLE RedirectHandle)
{
    PAGED_CODE();

    if (RedirectHandle != NULL)
    {
        ExFreePoolWithTag(RedirectHandle, FWPSK_REDIRECT_TAG);
    }
}
