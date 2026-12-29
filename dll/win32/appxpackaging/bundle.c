/*
 * PROJECT:     LiberNT Package API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Bundle manifests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackaging_p.h"

typedef struct _BUNDLE_MANIFEST_READER
{
    COM_OBJECT Object;
    IStream *Stream;
    const APPX_BUNDLE_MANIFEST *Manifest;
    PAPPX_BUNDLE_MANIFEST Parsed;
} BUNDLE_MANIFEST_READER, *PBUNDLE_MANIFEST_READER;

typedef struct _PACKAGE_INFO_OBJECT
{
    COM_OBJECT Object;
    const APPX_BUNDLE_PACKAGE *Package;
} PACKAGE_INFO_OBJECT, *PPACKAGE_INFO_OBJECT;

typedef struct _RESOURCE_OBJECT
{
    COM_OBJECT Object;
    const APPX_BUNDLE_RESOURCE *Resource;
} RESOURCE_OBJECT, *PRESOURCE_OBJECT;

static
HRESULT
WINAPI
Resource_GetLanguage(
    IAppxManifestQualifiedResource *iface,
    LPWSTR *Language)
{
    return StringReturn(((PRESOURCE_OBJECT)iface)->Resource->Language, Language);
}

static
HRESULT
WINAPI
Resource_GetScale(
    IAppxManifestQualifiedResource *iface,
    UINT32 *Scale)
{
    if (!Scale)
        return E_POINTER;
    *Scale = ((PRESOURCE_OBJECT)iface)->Resource->Scale;
    return S_OK;
}

static
HRESULT
WINAPI
Resource_GetDXFeatureLevel(
    IAppxManifestQualifiedResource *iface,
    DX_FEATURE_LEVEL *Level)
{
    if (!Level)
        return E_POINTER;
    *Level = ((PRESOURCE_OBJECT)iface)->Resource->FeatureLevel;
    return S_OK;
}

static const IAppxManifestQualifiedResourceVtbl ResourceTable =
{
    OBJECT_METHODS(IAppxManifestQualifiedResource),
    Resource_GetLanguage,
    Resource_GetScale,
    Resource_GetDXFeatureLevel
};

static
HRESULT
CreateResource(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    PRESOURCE_OBJECT New;

    New = ObjectCreate(sizeof(*New), &ResourceTable, &IID_IAppxManifestQualifiedResource, Owner);
    if (!New)
        return E_OUTOFMEMORY;
    New->Resource = &CONTAINING_RECORD(Owner, PACKAGE_INFO_OBJECT, Object)->Package->Resources[Index];
    *Item = New;
    return S_OK;
}

static
const APPX_BUNDLE_PACKAGE *
FromPackageInfo(
    _In_ IAppxBundleManifestPackageInfo *iface)
{
    return ((PPACKAGE_INFO_OBJECT)iface)->Package;
}

static
HRESULT
WINAPI
PackageInfo_GetPackageType(
    IAppxBundleManifestPackageInfo *iface,
    APPX_BUNDLE_PAYLOAD_PACKAGE_TYPE *Type)
{
    if (!Type)
        return E_POINTER;
    *Type = FromPackageInfo(iface)->Resource ? APPX_BUNDLE_PAYLOAD_PACKAGE_TYPE_RESOURCE : APPX_BUNDLE_PAYLOAD_PACKAGE_TYPE_APPLICATION;
    return S_OK;
}

static
HRESULT
WINAPI
PackageInfo_GetPackageId(
    IAppxBundleManifestPackageInfo *iface,
    IAppxManifestPackageId **PackageId)
{
    return PackageIdCreate(&FromPackageInfo(iface)->Identity, iface, PackageId);
}

static
HRESULT
WINAPI
PackageInfo_GetFileName(
    IAppxBundleManifestPackageInfo *iface,
    LPWSTR *Name)
{
    return StringReturn(FromPackageInfo(iface)->FileName, Name);
}

static
HRESULT
WINAPI
PackageInfo_GetOffset(
    IAppxBundleManifestPackageInfo *iface,
    UINT64 *Offset)
{
    if (!Offset)
        return E_POINTER;
    *Offset = FromPackageInfo(iface)->Offset;
    return S_OK;
}

static
HRESULT
WINAPI
PackageInfo_GetSize(
    IAppxBundleManifestPackageInfo *iface,
    UINT64 *Size)
{
    if (!Size)
        return E_POINTER;
    *Size = FromPackageInfo(iface)->Size;
    return S_OK;
}

static
HRESULT
WINAPI
PackageInfo_GetResources(
    IAppxBundleManifestPackageInfo *iface,
    IAppxManifestQualifiedResourcesEnumerator **Resources)
{
    return EnumeratorCreate(iface, &IID_IAppxManifestQualifiedResourcesEnumerator, FromPackageInfo(iface)->ResourceCount,
                            CreateResource, (PVOID *)Resources);
}

static const IAppxBundleManifestPackageInfoVtbl PackageInfoTable =
{
    OBJECT_METHODS(IAppxBundleManifestPackageInfo),
    PackageInfo_GetPackageType,
    PackageInfo_GetPackageId,
    PackageInfo_GetFileName,
    PackageInfo_GetOffset,
    PackageInfo_GetSize,
    PackageInfo_GetResources
};

static
HRESULT
CreatePackageInfo(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    PPACKAGE_INFO_OBJECT New;

    New = ObjectCreate(sizeof(*New), &PackageInfoTable, &IID_IAppxBundleManifestPackageInfo, Owner);
    if (!New)
        return E_OUTOFMEMORY;
    New->Package = &CONTAINING_RECORD(Owner, BUNDLE_MANIFEST_READER, Object)->Manifest->Packages[Index];
    *Item = New;
    return S_OK;
}

static
PBUNDLE_MANIFEST_READER
FromReader(
    _In_ IAppxBundleManifestReader *iface)
{
    return (PBUNDLE_MANIFEST_READER)iface;
}

static
HRESULT
WINAPI
Reader_GetPackageId(
    IAppxBundleManifestReader *iface,
    IAppxManifestPackageId **PackageId)
{
    return PackageIdCreate(&FromReader(iface)->Manifest->Identity, iface, PackageId);
}

static
HRESULT
WINAPI
Reader_GetPackageInfoItems(
    IAppxBundleManifestReader *iface,
    IAppxBundleManifestPackageInfoEnumerator **Items)
{
    return EnumeratorCreate(iface, &IID_IAppxBundleManifestPackageInfoEnumerator, FromReader(iface)->Manifest->PackageCount,
                            CreatePackageInfo, (PVOID *)Items);
}

static
HRESULT
WINAPI
Reader_GetStream(
    IAppxBundleManifestReader *iface,
    IStream **Stream)
{
    return StreamReopen(FromReader(iface)->Stream, Stream);
}

static const IAppxBundleManifestReaderVtbl ReaderTable =
{
    OBJECT_METHODS(IAppxBundleManifestReader),
    Reader_GetPackageId,
    Reader_GetPackageInfoItems,
    Reader_GetStream
};

static
VOID
ReaderDestroy(
    _Inout_ PVOID Object)
{
    PBUNDLE_MANIFEST_READER Reader = Object;

    AppxBundleManifestFree(Reader->Parsed);
    IStream_Release(Reader->Stream);
}

HRESULT
BundleManifestReaderCreate(
    _In_ IStream *Stream,
    _In_opt_ const APPX_BUNDLE_MANIFEST *Manifest,
    _In_opt_ PVOID Owner,
    _Outptr_ IAppxBundleManifestReader **Reader)
{
    PAPPX_BUNDLE_MANIFEST Parsed = NULL;
    PBUNDLE_MANIFEST_READER New;
    HRESULT hr;

    if (!Manifest)
    {
        hr = AppxBundleManifestParse(Stream, &Parsed);
        if (FAILED(hr))
            return hr;
        Manifest = Parsed;
    }
    New = ObjectCreate(sizeof(*New), &ReaderTable, &IID_IAppxBundleManifestReader, Owner);
    if (!New)
    {
        AppxBundleManifestFree(Parsed);
        return E_OUTOFMEMORY;
    }
    New->Object.Destroy = ReaderDestroy;
    New->Stream = Stream;
    IStream_AddRef(Stream);
    New->Manifest = Manifest;
    New->Parsed = Parsed;
    *Reader = (IAppxBundleManifestReader *)New;
    return S_OK;
}
