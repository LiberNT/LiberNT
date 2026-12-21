/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Package claims of a token
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

NTSTATUS
NTAPI
RtlQueryPackageClaims(
    _In_ HANDLE TokenHandle,
    _Out_writes_bytes_to_opt_(*PackageSize, *PackageSize) PWSTR PackageFullName,
    _Inout_opt_ PSIZE_T PackageSize,
    _Out_writes_bytes_to_opt_(*AppIdSize, *AppIdSize) PWSTR AppId,
    _Inout_opt_ PSIZE_T AppIdSize,
    _Out_opt_ LPGUID DynamicId,
    _Out_opt_ PVOID PackageClaim,
    _Out_opt_ PULONG64 AttributesPresent)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"WIN://SYSAPPID");
    ULONG Needed = 0;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(PackageFullName);
    UNREFERENCED_PARAMETER(PackageSize);
    UNREFERENCED_PARAMETER(AppId);
    UNREFERENCED_PARAMETER(AppIdSize);
    UNREFERENCED_PARAMETER(DynamicId);
    UNREFERENCED_PARAMETER(PackageClaim);

    if (AttributesPresent != NULL)
        *AttributesPresent = 0;

    Status = NtQuerySecurityAttributesToken(TokenHandle, &Name, 1, NULL, 0, &Needed);
    if (!NT_SUCCESS(Status) && Status != STATUS_BUFFER_TOO_SMALL)
        return Status;

    /* TODO: the package full name, application identifier, dynamic identifier and claim of a packaged token; such a token is answered as not packaged */
    return STATUS_NOT_FOUND;
}
