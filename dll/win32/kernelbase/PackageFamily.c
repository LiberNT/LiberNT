/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Package-family enumeration compatibility
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

#include <windows.h>
#include <appmodel.h>
#include "PackageNames.h"

LONG
WINAPI
FindPackagesByPackageFamily(
    _In_ PCWSTR PackageFamilyName,
    _In_ UINT32 PackageFilters,
    _Inout_ UINT32 *Count,
    _Out_writes_opt_(*Count) PWSTR *PackageFullNames,
    _Inout_ UINT32 *BufferLength,
    _Out_writes_opt_(*BufferLength) WCHAR *Buffer,
    _Out_writes_opt_(*Count) UINT32 *PackageProperties)
{
    UNREFERENCED_PARAMETER(PackageFilters);
    UNREFERENCED_PARAMETER(PackageProperties);

    if (!PackageFamilyName || !Count || !BufferLength ||
        (!PackageFullNames && *Count) || (!Buffer && *BufferLength) ||
        !IsValidPackageFamilyName(PackageFamilyName, lstrlenW(PackageFamilyName)))
    {
        return ERROR_INVALID_PARAMETER;
    }

    *Count = 0;
    *BufferLength = 0;
    return ERROR_SUCCESS;
}

LONG
WINAPI
PackageFamilyNameFromFullName(
    _In_ PCWSTR packageFullName,
    _Inout_ UINT32 *packageFamilyNameLength,
    _Out_writes_opt_(*packageFamilyNameLength) PWSTR packageFamilyName)
{
    PCWSTR Publisher;
    SIZE_T NameLength, PublisherLength;
    UINT32 Required;

    if (!packageFullName || !packageFamilyNameLength || (!packageFamilyName && *packageFamilyNameLength) ||
        !IsValidPackageFullName(packageFullName))
    {
        return ERROR_INVALID_PARAMETER;
    }

    NameLength = wcschr(packageFullName, L'_') - packageFullName;
    Publisher = wcsrchr(packageFullName, L'_');
    PublisherLength = lstrlenW(Publisher);
    Required = (UINT32)(NameLength + PublisherLength + 1);
    if (*packageFamilyNameLength < Required)
    {
        *packageFamilyNameLength = Required;
        return ERROR_INSUFFICIENT_BUFFER;
    }

    CopyMemory(packageFamilyName, packageFullName, NameLength * sizeof(WCHAR));
    CopyMemory(packageFamilyName + NameLength, Publisher, (PublisherLength + 1) * sizeof(WCHAR));
    *packageFamilyNameLength = Required;
    return ERROR_SUCCESS;
}

LONG
WINAPI
ParseApplicationUserModelId(
    _In_ PCWSTR applicationUserModelId,
    _Inout_ UINT32 *packageFamilyNameLength,
    _Out_writes_opt_(*packageFamilyNameLength) PWSTR packageFamilyName,
    _Inout_ UINT32 *packageRelativeApplicationIdLength,
    _Out_writes_opt_(*packageRelativeApplicationIdLength) PWSTR packageRelativeApplicationId)
{
    PCWSTR Separator;
    SIZE_T FamilyLength;
    UINT32 FamilyRequired, ApplicationRequired;

    if (!applicationUserModelId || !packageFamilyNameLength || !packageRelativeApplicationIdLength ||
        (!packageFamilyName && *packageFamilyNameLength) ||
        (!packageRelativeApplicationId && *packageRelativeApplicationIdLength))
    {
        return ERROR_INVALID_PARAMETER;
    }

    if (VerifyApplicationUserModelId(applicationUserModelId) != ERROR_SUCCESS)
        return ERROR_INVALID_PARAMETER;

    Separator = wcschr(applicationUserModelId, L'!');
    FamilyLength = Separator - applicationUserModelId;
    FamilyRequired = (UINT32)FamilyLength + 1;
    ApplicationRequired = (UINT32)lstrlenW(Separator + 1) + 1;

    if (!packageFamilyName || *packageFamilyNameLength < FamilyRequired ||
        !packageRelativeApplicationId || *packageRelativeApplicationIdLength < ApplicationRequired)
    {
        *packageFamilyNameLength = FamilyRequired;
        *packageRelativeApplicationIdLength = ApplicationRequired;
        return ERROR_INSUFFICIENT_BUFFER;
    }

    CopyMemory(packageFamilyName, applicationUserModelId, FamilyLength * sizeof(WCHAR));
    packageFamilyName[FamilyLength] = UNICODE_NULL;
    CopyMemory(packageRelativeApplicationId, Separator + 1, ApplicationRequired * sizeof(WCHAR));
    *packageFamilyNameLength = FamilyRequired;
    *packageRelativeApplicationIdLength = ApplicationRequired;
    return ERROR_SUCCESS;
}

HRESULT
WINAPI
AddDependencyToProcessPackageGraph(
    _In_ PCWSTR PackageFamilyName,
    _In_opt_ PVOID Reserved1,
    _In_opt_ PVOID Reserved2,
    _In_opt_ PVOID Reserved3)
{
    UNREFERENCED_PARAMETER(PackageFamilyName);
    UNREFERENCED_PARAMETER(Reserved1);
    UNREFERENCED_PARAMETER(Reserved2);
    UNREFERENCED_PARAMETER(Reserved3);

    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

HRESULT
WINAPI
AppXGetPackageSid(
    _In_ PCWSTR PackageFullName,
    _Out_ PSID *PackageSid)
{
    UNREFERENCED_PARAMETER(PackageFullName);
    UNREFERENCED_PARAMETER(PackageSid);

    return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

VOID
WINAPI
AppXFreeMemory(
    _In_opt_ PVOID Memory)
{
    if (Memory)
        HeapFree(GetProcessHeap(), 0, Memory);
}

HMODULE
WINAPI
LoadPackagedLibrary(
    _In_ LPCWSTR lpwLibFileName,
    _Reserved_ DWORD Reserved)
{
    UNREFERENCED_PARAMETER(lpwLibFileName);
    UNREFERENCED_PARAMETER(Reserved);

    SetLastError(APPMODEL_ERROR_NO_PACKAGE);
    return NULL;
}
