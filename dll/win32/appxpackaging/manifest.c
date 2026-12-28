/*
 * PROJECT:     LiberNT Package API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Package manifests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackaging_p.h"

#define FULL_NAME_SIZE 128
#define FAMILY_NAME_SIZE 65
#define APPLICATION_ID_SIZE 66
/* From APPX_PACKAGE_ARCHITECTURE2, which later interfaces return */
#define ARCHITECTURE_X86_ON_ARM64 14

typedef struct _PACKAGE_ID_OBJECT
{
    COM_OBJECT Object;
    const APPX_IDENTITY *Identity;
} PACKAGE_ID_OBJECT, *PPACKAGE_ID_OBJECT;

typedef struct _MANIFEST_READER
{
    COM_OBJECT Object;
    IStream *Stream;
    const APPX_MANIFEST *Manifest;
    PAPPX_MANIFEST Parsed;
} MANIFEST_READER, *PMANIFEST_READER;

typedef struct _MANIFEST_PART
{
    COM_OBJECT Object;
    const APPX_MANIFEST *Manifest;
    ULONG Index;
} MANIFEST_PART, *PMANIFEST_PART;

static
const APPX_IDENTITY *
FromPackageId(
    _In_ IAppxManifestPackageId *iface)
{
    return ((PPACKAGE_ID_OBJECT)iface)->Identity;
}

static
HRESULT
WINAPI
PackageId_GetName(
    IAppxManifestPackageId *iface,
    LPWSTR *Name)
{
    return StringReturn(FromPackageId(iface)->Name, Name);
}

static
HRESULT
WINAPI
PackageId_GetArchitecture(
    IAppxManifestPackageId *iface,
    APPX_PACKAGE_ARCHITECTURE *Architecture)
{
    static const struct
    {
        PCWSTR Name;
        ULONG Value;
    } Architectures[] =
    {
        { L"x86", APPX_PACKAGE_ARCHITECTURE_X86 },
        { L"x64", APPX_PACKAGE_ARCHITECTURE_X64 },
        { L"arm", APPX_PACKAGE_ARCHITECTURE_ARM },
        { L"arm64", APPX_PACKAGE_ARCHITECTURE_ARM64 },
        { L"x86a64", ARCHITECTURE_X86_ON_ARM64 },
        { L"neutral", APPX_PACKAGE_ARCHITECTURE_NEUTRAL },
    };
    ULONG Index;

    if (!Architecture)
        return E_POINTER;
    for (Index = 0; wcscmp(Architectures[Index].Name, FromPackageId(iface)->Architecture); Index++)
        assert(Index + 1 < ARRAYSIZE(Architectures));
    *Architecture = Architectures[Index].Value;
    return S_OK;
}

static
HRESULT
WINAPI
PackageId_GetPublisher(
    IAppxManifestPackageId *iface,
    LPWSTR *Publisher)
{
    return StringReturn(FromPackageId(iface)->Publisher, Publisher);
}

static
HRESULT
WINAPI
PackageId_GetVersion(
    IAppxManifestPackageId *iface,
    UINT64 *Version)
{
    if (!Version)
        return E_POINTER;
    *Version = FromPackageId(iface)->Version;
    return S_OK;
}

static
HRESULT
WINAPI
PackageId_GetResourceId(
    IAppxManifestPackageId *iface,
    LPWSTR *ResourceId)
{
    return StringReturn(FromPackageId(iface)->ResourceId, ResourceId);
}

static
HRESULT
WINAPI
PackageId_ComparePublisher(
    IAppxManifestPackageId *iface,
    LPCWSTR Other,
    BOOL *Same)
{
    if (!Other || !Same)
        return E_POINTER;
    *Same = !wcscmp(FromPackageId(iface)->Publisher, Other);
    return S_OK;
}

static
HRESULT
GetFamilyName(
    _In_ const APPX_IDENTITY *Identity,
    _Out_writes_(FAMILY_NAME_SIZE) PWSTR FamilyName)
{
    UINT32 Length = FAMILY_NAME_SIZE;
    PACKAGE_ID Id = { 0 };

    Id.name = (PWSTR)Identity->Name;
    Id.publisher = (PWSTR)Identity->Publisher;
    return HRESULT_FROM_WIN32(PackageFamilyNameFromId(&Id, &Length, FamilyName));
}

static
HRESULT
WINAPI
PackageId_GetPackageFullName(
    IAppxManifestPackageId *iface,
    LPWSTR *FullName)
{
    WCHAR FamilyName[FAMILY_NAME_SIZE], Text[FULL_NAME_SIZE];
    const APPX_IDENTITY *Identity = FromPackageId(iface);
    HRESULT hr;

    if (!FullName)
        return E_POINTER;
    hr = GetFamilyName(Identity, FamilyName);
    if (FAILED(hr))
        return hr;
    hr = StringCchPrintfW(Text, ARRAYSIZE(Text), L"%s_%hu.%hu.%hu.%hu_%s_%s%s", Identity->Name, (USHORT)(Identity->Version >> 48),
                          (USHORT)(Identity->Version >> 32), (USHORT)(Identity->Version >> 16), (USHORT)Identity->Version,
                          Identity->Architecture, Identity->ResourceId ? Identity->ResourceId : L"", wcsrchr(FamilyName, L'_'));
    return SUCCEEDED(hr) ? StringReturn(Text, FullName) : hr;
}

static
HRESULT
WINAPI
PackageId_GetPackageFamilyName(
    IAppxManifestPackageId *iface,
    LPWSTR *FamilyName)
{
    WCHAR Text[FAMILY_NAME_SIZE];
    HRESULT hr;

    if (!FamilyName)
        return E_POINTER;
    hr = GetFamilyName(FromPackageId(iface), Text);
    return SUCCEEDED(hr) ? StringReturn(Text, FamilyName) : hr;
}

static const IAppxManifestPackageIdVtbl PackageIdTable =
{
    OBJECT_METHODS(IAppxManifestPackageId),
    PackageId_GetName,
    PackageId_GetArchitecture,
    PackageId_GetPublisher,
    PackageId_GetVersion,
    PackageId_GetResourceId,
    PackageId_ComparePublisher,
    PackageId_GetPackageFullName,
    PackageId_GetPackageFamilyName
};

HRESULT
PackageIdCreate(
    _In_ const APPX_IDENTITY *Identity,
    _In_ PVOID Owner,
    _Outptr_ IAppxManifestPackageId **PackageId)
{
    PPACKAGE_ID_OBJECT New;

    if (!PackageId)
        return E_POINTER;
    New = ObjectCreate(sizeof(*New), &PackageIdTable, &IID_IAppxManifestPackageId, Owner);
    if (!New)
        return E_OUTOFMEMORY;
    New->Identity = Identity;
    *PackageId = (IAppxManifestPackageId *)New;
    return S_OK;
}

static
HRESULT
WINAPI
Properties_GetBoolValue(
    IAppxManifestProperties *iface,
    LPCWSTR Name,
    BOOL *Value)
{
    const APPX_MANIFEST *Manifest = ((PMANIFEST_PART)iface)->Manifest;

    if (!Name || !Value)
        return E_POINTER;
    if (!_wcsicmp(Name, L"Framework"))
        *Value = Manifest->Framework;
    else if (!_wcsicmp(Name, L"ResourcePackage"))
        *Value = Manifest->ResourcePackage;
    else
        return E_INVALIDARG;
    return S_OK;
}

static
HRESULT
WINAPI
Properties_GetStringValue(
    IAppxManifestProperties *iface,
    LPCWSTR Name,
    LPWSTR *Value)
{
    const APPX_MANIFEST *Manifest = ((PMANIFEST_PART)iface)->Manifest;

    if (!Name || !Value)
        return E_POINTER;
    if (!_wcsicmp(Name, L"DisplayName"))
        return StringReturn(Manifest->DisplayName, Value);
    if (!_wcsicmp(Name, L"PublisherDisplayName"))
        return StringReturn(Manifest->PublisherDisplayName, Value);
    if (!_wcsicmp(Name, L"Logo"))
        return StringReturn(Manifest->Logo, Value);
    if (!_wcsicmp(Name, L"Description"))
        return StringReturn(Manifest->Description, Value);
    return E_INVALIDARG;
}

static const IAppxManifestPropertiesVtbl PropertiesTable =
{
    OBJECT_METHODS(IAppxManifestProperties),
    Properties_GetBoolValue,
    Properties_GetStringValue
};

static
const APPX_DEPENDENCY *
FromDependency(
    _In_ IAppxManifestPackageDependency *iface)
{
    PMANIFEST_PART Part = (PMANIFEST_PART)iface;

    return &Part->Manifest->Dependencies[Part->Index];
}

static
HRESULT
WINAPI
Dependency_GetName(
    IAppxManifestPackageDependency *iface,
    LPWSTR *Name)
{
    return StringReturn(FromDependency(iface)->Name, Name);
}

static
HRESULT
WINAPI
Dependency_GetPublisher(
    IAppxManifestPackageDependency *iface,
    LPWSTR *Publisher)
{
    return StringReturn(FromDependency(iface)->Publisher, Publisher);
}

static
HRESULT
WINAPI
Dependency_GetMinVersion(
    IAppxManifestPackageDependency *iface,
    UINT64 *Version)
{
    if (!Version)
        return E_POINTER;
    *Version = FromDependency(iface)->MinVersion;
    return S_OK;
}

static const IAppxManifestPackageDependencyVtbl DependencyTable =
{
    OBJECT_METHODS(IAppxManifestPackageDependency),
    Dependency_GetName,
    Dependency_GetPublisher,
    Dependency_GetMinVersion
};

static
HRESULT
WINAPI
Application_GetStringValue(
    IAppxManifestApplication *iface,
    LPCWSTR Name,
    LPWSTR *Value)
{
    static const struct
    {
        PCWSTR Name;
        APPX_APPLICATION_VALUE Value;
    } Names[] =
    {
        { L"Id", AppxApplicationId },
        { L"Executable", AppxApplicationExecutable },
        { L"EntryPoint", AppxApplicationEntryPoint },
        { L"StartPage", AppxApplicationStartPage },
        { L"DisplayName", AppxApplicationDisplayName },
        { L"Description", AppxApplicationDescription },
        { L"BackgroundColor", AppxApplicationBackgroundColor },
        { L"ForegroundText", AppxApplicationForegroundText },
        { L"AppListEntry", AppxApplicationAppListEntry },
        { L"VisualGroup", AppxApplicationVisualGroup },
        { L"Logo", AppxApplicationSquare150x150Logo },
        { L"Square150x150Logo", AppxApplicationSquare150x150Logo },
        { L"SmallLogo", AppxApplicationSquare44x44Logo },
        { L"Square30x30Logo", AppxApplicationSquare44x44Logo },
        { L"Square44x44Logo", AppxApplicationSquare44x44Logo },
        { L"ShortName", AppxApplicationShortName },
        { L"WideLogo", AppxApplicationWide310x150Logo },
        { L"Wide310x150Logo", AppxApplicationWide310x150Logo },
        { L"Square70x70Logo", AppxApplicationSquare70x70Logo },
        { L"Square71x71Logo", AppxApplicationSquare71x71Logo },
        { L"Square310x310Logo", AppxApplicationSquare310x310Logo },
        { L"DefaultSize", AppxApplicationDefaultSize },
        { L"LockScreenLogo", AppxApplicationLockScreenLogo },
        { L"LockScreenNotification", AppxApplicationLockScreenNotification },
        { L"MinWidth", AppxApplicationMinWidth },
    };
    PMANIFEST_PART Part = (PMANIFEST_PART)iface;
    PCWSTR Text;
    ULONG Index;

    if (!Name || !Value)
        return E_POINTER;
    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        if (_wcsicmp(Name, Names[Index].Name))
            continue;
        Text = Part->Manifest->Applications[Part->Index].Values[Names[Index].Value];
        if (!Text && Names[Index].Value == AppxApplicationForegroundText)
            Text = L"light";
        return StringReturn(Text, Value);
    }
    return E_INVALIDARG;
}

static
HRESULT
WINAPI
Application_GetAppUserModelId(
    IAppxManifestApplication *iface,
    LPWSTR *AppUserModelId)
{
    PMANIFEST_PART Part = (PMANIFEST_PART)iface;
    PCWSTR Id = Part->Manifest->Applications[Part->Index].Values[AppxApplicationId];
    WCHAR Text[FAMILY_NAME_SIZE + APPLICATION_ID_SIZE];
    HRESULT hr;

    if (!AppUserModelId)
        return E_POINTER;
    hr = GetFamilyName(&Part->Manifest->Identity, Text);
    if (SUCCEEDED(hr))
        hr = StringCchCatW(Text, ARRAYSIZE(Text), L"!");
    if (SUCCEEDED(hr))
        hr = StringCchCatW(Text, ARRAYSIZE(Text), Id ? Id : L"");
    return SUCCEEDED(hr) ? StringReturn(Text, AppUserModelId) : hr;
}

static const IAppxManifestApplicationVtbl ApplicationTable =
{
    OBJECT_METHODS(IAppxManifestApplication),
    Application_GetStringValue,
    Application_GetAppUserModelId
};

static
HRESULT
CreatePart(
    _In_ PCOM_OBJECT Owner,
    _In_ const VOID *Table,
    _In_ const IID *Iid,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    PMANIFEST_PART New;

    if (!Item)
        return E_POINTER;
    New = ObjectCreate(sizeof(*New), Table, Iid, Owner);
    if (!New)
        return E_OUTOFMEMORY;
    New->Manifest = CONTAINING_RECORD(Owner, MANIFEST_READER, Object)->Manifest;
    New->Index = Index;
    *Item = New;
    return S_OK;
}

static
HRESULT
CreateDependency(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    return CreatePart(Owner, &DependencyTable, &IID_IAppxManifestPackageDependency, Index, Item);
}

static
HRESULT
CreateApplication(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    return CreatePart(Owner, &ApplicationTable, &IID_IAppxManifestApplication, Index, Item);
}

static
HRESULT
CreateLanguage(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    return StringReturn(CONTAINING_RECORD(Owner, MANIFEST_READER, Object)->Manifest->Languages[Index], (PWSTR *)Item);
}

static
HRESULT
CreateDeviceCapability(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    return StringReturn(CONTAINING_RECORD(Owner, MANIFEST_READER, Object)->Manifest->DeviceCapabilities[Index], (PWSTR *)Item);
}

static
PMANIFEST_READER
FromReader(
    _In_ IAppxManifestReader *iface)
{
    return (PMANIFEST_READER)iface;
}

static
HRESULT
WINAPI
Reader_GetPackageId(
    IAppxManifestReader *iface,
    IAppxManifestPackageId **PackageId)
{
    return PackageIdCreate(&FromReader(iface)->Manifest->Identity, iface, PackageId);
}

static
HRESULT
WINAPI
Reader_GetProperties(
    IAppxManifestReader *iface,
    IAppxManifestProperties **Properties)
{
    return CreatePart(&FromReader(iface)->Object, &PropertiesTable, &IID_IAppxManifestProperties, 0, (PVOID *)Properties);
}

static
HRESULT
WINAPI
Reader_GetPackageDependencies(
    IAppxManifestReader *iface,
    IAppxManifestPackageDependenciesEnumerator **Dependencies)
{
    return EnumeratorCreate(iface, &IID_IAppxManifestPackageDependenciesEnumerator, FromReader(iface)->Manifest->DependencyCount,
                            CreateDependency, (PVOID *)Dependencies);
}

static
HRESULT
WINAPI
Reader_GetCapabilities(
    IAppxManifestReader *iface,
    APPX_CAPABILITIES *Capabilities)
{
    if (!Capabilities)
        return E_POINTER;
    *Capabilities = FromReader(iface)->Manifest->Capabilities;
    return S_OK;
}

static
HRESULT
WINAPI
Reader_GetResources(
    IAppxManifestReader *iface,
    IAppxManifestResourcesEnumerator **Resources)
{
    return EnumeratorCreate(iface, &IID_IAppxManifestResourcesEnumerator, FromReader(iface)->Manifest->LanguageCount,
                            CreateLanguage, (PVOID *)Resources);
}

static
HRESULT
WINAPI
Reader_GetDeviceCapabilities(
    IAppxManifestReader *iface,
    IAppxManifestDeviceCapabilitiesEnumerator **Capabilities)
{
    return EnumeratorCreate(iface, &IID_IAppxManifestDeviceCapabilitiesEnumerator, FromReader(iface)->Manifest->DeviceCapabilityCount,
                            CreateDeviceCapability, (PVOID *)Capabilities);
}

static
HRESULT
WINAPI
Reader_GetPrerequisite(
    IAppxManifestReader *iface,
    LPCWSTR Name,
    UINT64 *Value)
{
    if (!Name || !Value)
        return E_POINTER;
    if (!_wcsicmp(Name, L"OSMinVersion"))
        *Value = FromReader(iface)->Manifest->MinVersion;
    else if (!_wcsicmp(Name, L"OSMaxVersionTested"))
        *Value = FromReader(iface)->Manifest->MaxVersionTested;
    else
        return E_INVALIDARG;
    return S_OK;
}

static
HRESULT
WINAPI
Reader_GetApplications(
    IAppxManifestReader *iface,
    IAppxManifestApplicationsEnumerator **Applications)
{
    return EnumeratorCreate(iface, &IID_IAppxManifestApplicationsEnumerator, FromReader(iface)->Manifest->ApplicationCount,
                            CreateApplication, (PVOID *)Applications);
}

static
HRESULT
WINAPI
Reader_GetStream(
    IAppxManifestReader *iface,
    IStream **Stream)
{
    return StreamReopen(FromReader(iface)->Stream, Stream);
}

static const IAppxManifestReaderVtbl ReaderTable =
{
    OBJECT_METHODS(IAppxManifestReader),
    Reader_GetPackageId,
    Reader_GetProperties,
    Reader_GetPackageDependencies,
    Reader_GetCapabilities,
    Reader_GetResources,
    Reader_GetDeviceCapabilities,
    Reader_GetPrerequisite,
    Reader_GetApplications,
    Reader_GetStream
};

static
VOID
ReaderDestroy(
    _Inout_ PVOID Object)
{
    PMANIFEST_READER Reader = Object;

    AppxManifestFree(Reader->Parsed);
    IStream_Release(Reader->Stream);
}

HRESULT
ManifestReaderCreate(
    _In_ IStream *Stream,
    _In_opt_ const APPX_MANIFEST *Manifest,
    _In_opt_ PVOID Owner,
    _Outptr_ IAppxManifestReader **Reader)
{
    PAPPX_MANIFEST Parsed = NULL;
    PMANIFEST_READER New;
    HRESULT hr;

    if (!Manifest)
    {
        hr = AppxManifestParse(Stream, &Parsed);
        if (FAILED(hr))
            return hr;
        Manifest = Parsed;
    }
    New = ObjectCreate(sizeof(*New), &ReaderTable, &IID_IAppxManifestReader, Owner);
    if (!New)
    {
        AppxManifestFree(Parsed);
        return E_OUTOFMEMORY;
    }
    New->Object.Destroy = ReaderDestroy;
    New->Stream = Stream;
    IStream_AddRef(Stream);
    New->Manifest = Manifest;
    New->Parsed = Parsed;
    *Reader = (IAppxManifestReader *)New;
    return S_OK;
}
