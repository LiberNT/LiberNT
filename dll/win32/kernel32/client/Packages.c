/*
 * PROJECT:     ReactOS Win32 Base API
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Packaged application queries
 * COPYRIGHT:   Adapted from Wine dlls/kernelbase/version.c
 */

#include "k32_api.h"
#include <appmodel.h>

LONG
WINAPI
GetPackagesByPackageFamily(
    _In_ PCWSTR packageFamilyName,
    _Inout_ UINT32 *count,
    _Out_writes_opt_(*count) PWSTR *packageFullNames,
    _Inout_ UINT32 *bufferLength,
    _Out_writes_opt_(*bufferLength) WCHAR *buffer)
{
    UNREFERENCED_PARAMETER(packageFamilyName);
    UNREFERENCED_PARAMETER(packageFullNames);
    UNREFERENCED_PARAMETER(buffer);

    if (!count || !bufferLength)
        return ERROR_INVALID_PARAMETER;

    *count = 0;
    *bufferLength = 0;
    return ERROR_SUCCESS;
}

LONG
WINAPI
GetPackagePathByFullName(
    _In_ PCWSTR packageFullName,
    _Inout_ UINT32 *pathLength,
    _Out_writes_opt_(*pathLength) PWSTR path)
{
    UNREFERENCED_PARAMETER(path);

    if (!packageFullName || !pathLength)
        return ERROR_INVALID_PARAMETER;

    return APPMODEL_ERROR_NO_PACKAGE;
}

LONG
WINAPI
GetPackageApplicationIds(
    _In_ PACKAGE_INFO_REFERENCE packageInfoReference,
    _Inout_ UINT32 *bufferLength,
    _Out_writes_bytes_opt_(*bufferLength) BYTE *buffer,
    _Out_opt_ UINT32 *count)
{
    UNREFERENCED_PARAMETER(bufferLength);
    UNREFERENCED_PARAMETER(buffer);
    UNREFERENCED_PARAMETER(count);

    if (!packageInfoReference)
        return ERROR_INVALID_PARAMETER;

    /* TODO: resolve package references once a package repository exists */
    return ERROR_INVALID_PARAMETER;
}

/* Public symbols: GetSystemMetadataPathForPackage@12 (kernel.appcore); the Windows App SDK framework imports it. */
LONG
WINAPI
GetSystemMetadataPathForPackage(
    _In_opt_ PVOID Arg1,
    _In_opt_ PVOID Arg2,
    _In_opt_ PVOID Arg3)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);

    /* TODO: report the package's system metadata folder once a package repository exists; its parameters are
     * undocumented */
    return APPMODEL_ERROR_NO_PACKAGE;
}

/* Public symbols: GetEffectivePackageStatusForUserSid@12 (kernel.appcore). */
LONG
WINAPI
GetEffectivePackageStatusForUserSid(
    _In_opt_ PVOID Arg1,
    _In_opt_ PVOID Arg2,
    _In_opt_ PVOID Arg3)
{
    UNREFERENCED_PARAMETER(Arg1);
    UNREFERENCED_PARAMETER(Arg2);
    UNREFERENCED_PARAMETER(Arg3);

    /* TODO: report a package's status for a user once a package repository exists; its parameters are
     * undocumented */
    return APPMODEL_ERROR_NO_PACKAGE;
}
