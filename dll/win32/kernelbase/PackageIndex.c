/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queries about the packages of the current user
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <appmodel.h>
#include <strsafe.h>
#include <appxindex.h>
#include "PackageNames.h"

static
LONG
ListFamily(
    _In_ PCWSTR Family,
    _Outptr_ PAPPX_NAME_LIST *List)
{
    WCHAR Sid[APPX_INDEX_NAME_SIZE], Other[APPX_FAMILY_NAME_SIZE];
    PAPPX_NAME_LIST Names;
    ULONG Index, Kept = 0;
    LONG Error;

    *List = NULL;
    Error = AppxIndexCurrentUser(Sid);
    if (Error == ERROR_SUCCESS)
        Error = AppxIndexListUser(Sid, &Names);
    if (Error != ERROR_SUCCESS)
        return Error;
    for (Index = 0; Index < Names->Count; Index++)
    {
        if (!AppxNameFamily(Names->Names[Index], Other) || CompareStringOrdinal(Family, -1, Other, -1, TRUE) != CSTR_EQUAL)
            continue;
        if (Kept != Index)
            CopyMemory(Names->Names[Kept], Names->Names[Index], sizeof(Names->Names[0]));
        Kept++;
    }
    Names->Count = Kept;
    *List = Names;
    return ERROR_SUCCESS;
}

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
    PAPPX_NAME_LIST Names = NULL;
    UINT32 Length = 0, Size;
    ULONG Index;
    LONG Error;

    if (!PackageFamilyName || !Count || !BufferLength ||
        (!PackageFullNames && *Count) || (!Buffer && *BufferLength) ||
        !IsValidPackageFamilyName(PackageFamilyName, lstrlenW(PackageFamilyName)))
    {
        return ERROR_INVALID_PARAMETER;
    }

    /* The index holds main packages only, which either of these filters selects */
    if (PackageFilters & (PACKAGE_FILTER_HEAD | PACKAGE_FILTER_DIRECT))
    {
        Error = ListFamily(PackageFamilyName, &Names);
        if (Error != ERROR_SUCCESS)
            return Error;
    }
    for (Index = 0; Names && Index < Names->Count; Index++)
        Length += lstrlenW(Names->Names[Index]) + 1;

    Index = Names ? Names->Count : 0;
    Error = *Count < Index || *BufferLength < Length ? ERROR_INSUFFICIENT_BUFFER : ERROR_SUCCESS;
    *Count = Index;
    *BufferLength = Length;
    if (Error == ERROR_SUCCESS)
    {
        for (Index = 0; Index < *Count; Index++)
        {
            Size = lstrlenW(Names->Names[Index]) + 1;
            CopyMemory(Buffer, Names->Names[Index], Size * sizeof(WCHAR));
            PackageFullNames[Index] = Buffer;
            Buffer += Size;
            if (PackageProperties)
                PackageProperties[Index] = 0;
        }
    }
    AppxIndexFree(Names);
    return Error;
}

LONG
WINAPI
GetPackagesByPackageFamily(
    _In_ PCWSTR PackageFamilyName,
    _Inout_ UINT32 *Count,
    _Out_writes_opt_(*Count) PWSTR *PackageFullNames,
    _Inout_ UINT32 *BufferLength,
    _Out_writes_opt_(*BufferLength) WCHAR *Buffer)
{
    return FindPackagesByPackageFamily(PackageFamilyName, PACKAGE_FILTER_HEAD, Count, PackageFullNames, BufferLength,
                                       Buffer, NULL);
}

LONG
WINAPI
GetPackagePathByFullName(
    _In_ PCWSTR PackageFullName,
    _Inout_ UINT32 *PathLength,
    _Out_writes_opt_(*PathLength) PWSTR Path)
{
    WCHAR Sid[APPX_INDEX_NAME_SIZE];
    UINT32 Required;
    PWSTR Folder;
    LONG Error;

    if (!PackageFullName || !PathLength || (!Path && *PathLength) || !IsValidPackageFullName(PackageFullName))
        return ERROR_INVALID_PARAMETER;

    Error = AppxIndexCurrentUser(Sid);
    if (Error != ERROR_SUCCESS)
        return Error;
    if (!AppxIndexHasUser(Sid, PackageFullName))
        return ERROR_NOT_FOUND;
    Error = AppxIndexReadString(PackageFullName, APPX_VALUE_PATH, &Folder);
    if (Error != ERROR_SUCCESS)
        return Error == ERROR_FILE_NOT_FOUND || Error == ERROR_KEY_DELETED ? ERROR_NOT_FOUND : Error;

    Required = lstrlenW(Folder) + 1;
    if (*PathLength < Required)
        Error = ERROR_INSUFFICIENT_BUFFER;
    else
        CopyMemory(Path, Folder, Required * sizeof(WCHAR));
    *PathLength = Required;
    AppxIndexFree(Folder);
    return Error;
}

LONG
WINAPI
GetPackagePath(
    _In_ const PACKAGE_ID *PackageId,
    _Reserved_ UINT32 Reserved,
    _Inout_ UINT32 *PathLength,
    _Out_writes_opt_(*PathLength) PWSTR Path)
{
    static const PCWSTR Architectures[] =
        { L"x86", NULL, NULL, NULL, NULL, L"arm", NULL, NULL, NULL, L"x64", NULL, L"neutral", L"arm64", NULL, L"x86a64" };
    WCHAR FullName[APPX_INDEX_NAME_SIZE];
    WCHAR Derived[PUBLISHER_ID_LENGTH + 1] = { 0 };
    PCWSTR Architecture, PublisherId;

    UNREFERENCED_PARAMETER(Reserved);

    if (!PackageId || !PackageId->name || (!PackageId->publisherId && !PackageId->publisher))
    {
        return ERROR_INVALID_PARAMETER;
    }
    if (PackageId->processorArchitecture < ARRAYSIZE(Architectures))
        Architecture = Architectures[PackageId->processorArchitecture];
    else
        Architecture = PackageId->processorArchitecture == PROCESSOR_ARCHITECTURE_UNKNOWN ? L"unknown" : NULL;
    PublisherId = PackageId->publisherId;
    if (!PublisherId)
    {
        if (!PackageId->publisher[0])
            return ERROR_INVALID_PARAMETER;
        ComputePublisherId(PackageId->publisher, Derived);
        PublisherId = Derived;
    }
    if (!Architecture ||
        FAILED(StringCchPrintfW(FullName, ARRAYSIZE(FullName), L"%s_%u.%u.%u.%u_%s_%s_%s", PackageId->name,
                                       PackageId->version.Major, PackageId->version.Minor, PackageId->version.Build,
                                       PackageId->version.Revision, Architecture,
                                       PackageId->resourceId ? PackageId->resourceId : L"", PublisherId)))
    {
        return ERROR_INVALID_PARAMETER;
    }
    return GetPackagePathByFullName(FullName, PathLength, Path);
}
