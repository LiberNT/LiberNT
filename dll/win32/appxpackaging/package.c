/*
 * PROJECT:     LiberNT Package API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Packages, bundles and the files in them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "appxpackaging_p.h"

typedef struct _PACKAGE_READER
{
    COM_OBJECT Object;
    PAPPX_PACKAGE Package;
    ULONG PayloadCount;
    const APPX_PACKAGE_FILE **Payload;
} PACKAGE_READER, *PPACKAGE_READER;

typedef struct _FILE_OBJECT
{
    COM_OBJECT Object;
    PAPPX_PACKAGE Package;
    const APPX_PACKAGE_FILE *File;
} FILE_OBJECT, *PFILE_OBJECT;

static
PFILE_OBJECT
FromFile(
    _In_ IAppxFile *iface)
{
    return (PFILE_OBJECT)iface;
}

static
HRESULT
WINAPI
File_GetCompressionOption(
    IAppxFile *iface,
    APPX_COMPRESSION_OPTION *Option)
{
    if (!Option)
        return E_POINTER;
    *Option = FromFile(iface)->File->Compressed ? APPX_COMPRESSION_OPTION_NORMAL : APPX_COMPRESSION_OPTION_NONE;
    return S_OK;
}

static
HRESULT
WINAPI
File_GetContentType(
    IAppxFile *iface,
    LPWSTR *ContentType)
{
    return StringReturn(FromFile(iface)->File->ContentType, ContentType);
}

static
HRESULT
WINAPI
File_GetName(
    IAppxFile *iface,
    LPWSTR *Name)
{
    return StringReturn(FromFile(iface)->File->Name, Name);
}

static
HRESULT
WINAPI
File_GetSize(
    IAppxFile *iface,
    UINT64 *Size)
{
    if (!Size)
        return E_POINTER;
    *Size = FromFile(iface)->File->Size;
    return S_OK;
}

static
HRESULT
WINAPI
File_GetStream(
    IAppxFile *iface,
    IStream **Stream)
{
    PFILE_OBJECT File = FromFile(iface);
    PAPPX_PACKAGE Nested;
    HRESULT hr;

    if (!Stream)
        return E_POINTER;
    if (File->File->Bundled)
    {
        hr = AppxPackageOpenNested(File->Package, File->File, &Nested);
        if (FAILED(hr))
            return hr;
        AppxPackageRelease(Nested);
    }
    return AppxPackageOpenFile(File->Package, File->File, Stream);
}

static const IAppxFileVtbl FileTable =
{
    OBJECT_METHODS(IAppxFile),
    File_GetCompressionOption,
    File_GetContentType,
    File_GetName,
    File_GetSize,
    File_GetStream
};

static
HRESULT
FileCreate(
    _In_ PPACKAGE_READER Reader,
    _In_ const APPX_PACKAGE_FILE *File,
    _Outptr_ PVOID *Item)
{
    PFILE_OBJECT New;

    New = ObjectCreate(sizeof(*New), &FileTable, &IID_IAppxFile, Reader);
    if (!New)
        return E_OUTOFMEMORY;
    New->Package = Reader->Package;
    New->File = File;
    *Item = New;
    return S_OK;
}

static
HRESULT
CreatePayloadFile(
    _In_ PCOM_OBJECT Owner,
    _In_ ULONG Index,
    _Outptr_ PVOID *Item)
{
    PPACKAGE_READER Reader = CONTAINING_RECORD(Owner, PACKAGE_READER, Object);

    return FileCreate(Reader, Reader->Payload[Index], Item);
}

static
HRESULT
GetFootprintFile(
    _In_ PPACKAGE_READER Reader,
    _In_reads_(Count) const PCWSTR *Names,
    _In_ ULONG Count,
    _In_ ULONG Type,
    _Outptr_ IAppxFile **File)
{
    const APPX_PACKAGE_FILE *Found;

    if (!File)
        return E_POINTER;
    if (Type >= Count)
        return E_INVALIDARG;
    Found = AppxPackageFindFile(Reader->Package, Names[Type]);
    return Found && Found->ContentType ? FileCreate(Reader, Found, (PVOID *)File) : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

static
BOOL
IsPayload(
    _In_ const APPX_PACKAGE_FILE *File,
    _In_ BOOL Bundle)
{
    if (Bundle)
        return File->Bundled != NULL;
    return File->Map && _wcsicmp(File->Name, APPX_FILE_MANIFEST);
}

static
HRESULT
GetPayloadFile(
    _In_ PPACKAGE_READER Reader,
    _In_ PCWSTR Name,
    _Outptr_ IAppxFile **File)
{
    const APPX_PACKAGE_FILE *Found;

    if (!Name || !File)
        return E_POINTER;
    Found = AppxPackageFindFile(Reader->Package, Name);
    if (!Found || !IsPayload(Found, AppxPackageGetBundleManifest(Reader->Package) != NULL))
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    return FileCreate(Reader, Found, (PVOID *)File);
}

static
HRESULT
GetBlockMap(
    _In_ PPACKAGE_READER Reader,
    _Outptr_ IAppxBlockMapReader **BlockMap)
{
    IStream *Stream;
    HRESULT hr;

    if (!BlockMap)
        return E_POINTER;
    hr = AppxPackageOpenFile(Reader->Package, AppxPackageFindFile(Reader->Package, APPX_FILE_BLOCK_MAP), &Stream);
    if (FAILED(hr))
        return hr;
    hr = BlockMapReaderCreate(Stream, AppxPackageGetBlockMap(Reader->Package), Reader, BlockMap);
    IStream_Release(Stream);
    return hr;
}

static
HRESULT
WINAPI
PackageReader_GetBlockMap(
    IAppxPackageReader *iface,
    IAppxBlockMapReader **BlockMap)
{
    return GetBlockMap((PPACKAGE_READER)iface, BlockMap);
}

static
HRESULT
WINAPI
PackageReader_GetFootprintFile(
    IAppxPackageReader *iface,
    APPX_FOOTPRINT_FILE_TYPE Type,
    IAppxFile **File)
{
    static const PCWSTR Names[] =
    {
        APPX_FILE_MANIFEST, APPX_FILE_BLOCK_MAP, APPX_FILE_SIGNATURE, APPX_FILE_CODE_INTEGRITY, L"AppxContentGroupMap.xml"
    };

    return GetFootprintFile((PPACKAGE_READER)iface, Names, ARRAYSIZE(Names), Type, File);
}

static
HRESULT
WINAPI
PackageReader_GetPayloadFile(
    IAppxPackageReader *iface,
    LPCWSTR Name,
    IAppxFile **File)
{
    return GetPayloadFile((PPACKAGE_READER)iface, Name, File);
}

static
HRESULT
WINAPI
PackageReader_GetPayloadFiles(
    IAppxPackageReader *iface,
    IAppxFilesEnumerator **Files)
{
    return EnumeratorCreate(iface, &IID_IAppxFilesEnumerator, ((PPACKAGE_READER)iface)->PayloadCount, CreatePayloadFile, (PVOID *)Files);
}

static
HRESULT
WINAPI
PackageReader_GetManifest(
    IAppxPackageReader *iface,
    IAppxManifestReader **Manifest)
{
    PPACKAGE_READER Reader = (PPACKAGE_READER)iface;
    IStream *Stream;
    HRESULT hr;

    if (!Manifest)
        return E_POINTER;
    hr = AppxPackageOpenFile(Reader->Package, AppxPackageFindFile(Reader->Package, APPX_FILE_MANIFEST), &Stream);
    if (FAILED(hr))
        return hr;
    hr = ManifestReaderCreate(Stream, AppxPackageGetManifest(Reader->Package), Reader, Manifest);
    IStream_Release(Stream);
    return hr;
}

static const IAppxPackageReaderVtbl PackageReaderTable =
{
    OBJECT_METHODS(IAppxPackageReader),
    PackageReader_GetBlockMap,
    PackageReader_GetFootprintFile,
    PackageReader_GetPayloadFile,
    PackageReader_GetPayloadFiles,
    PackageReader_GetManifest
};

static
HRESULT
WINAPI
BundleReader_GetFootprintFile(
    IAppxBundleReader *iface,
    APPX_BUNDLE_FOOTPRINT_FILE_TYPE Type,
    IAppxFile **File)
{
    static const PCWSTR Names[] = { APPX_FILE_BUNDLE_MANIFEST, APPX_FILE_BLOCK_MAP, APPX_FILE_SIGNATURE };

    return GetFootprintFile((PPACKAGE_READER)iface, Names, ARRAYSIZE(Names), Type, File);
}

static
HRESULT
WINAPI
BundleReader_GetBlockMap(
    IAppxBundleReader *iface,
    IAppxBlockMapReader **BlockMap)
{
    return GetBlockMap((PPACKAGE_READER)iface, BlockMap);
}

static
HRESULT
WINAPI
BundleReader_GetManifest(
    IAppxBundleReader *iface,
    IAppxBundleManifestReader **Manifest)
{
    PPACKAGE_READER Reader = (PPACKAGE_READER)iface;
    IStream *Stream;
    HRESULT hr;

    if (!Manifest)
        return E_POINTER;
    hr = AppxPackageOpenFile(Reader->Package, AppxPackageFindFile(Reader->Package, APPX_FILE_BUNDLE_MANIFEST), &Stream);
    if (FAILED(hr))
        return hr;
    hr = BundleManifestReaderCreate(Stream, AppxPackageGetBundleManifest(Reader->Package), Reader, Manifest);
    IStream_Release(Stream);
    return hr;
}

static
HRESULT
WINAPI
BundleReader_GetPayloadPackages(
    IAppxBundleReader *iface,
    IAppxFilesEnumerator **Packages)
{
    return EnumeratorCreate(iface, &IID_IAppxFilesEnumerator, ((PPACKAGE_READER)iface)->PayloadCount, CreatePayloadFile, (PVOID *)Packages);
}

static
HRESULT
WINAPI
BundleReader_GetPayloadPackage(
    IAppxBundleReader *iface,
    LPCWSTR Name,
    IAppxFile **Package)
{
    return GetPayloadFile((PPACKAGE_READER)iface, Name, Package);
}

static const IAppxBundleReaderVtbl BundleReaderTable =
{
    OBJECT_METHODS(IAppxBundleReader),
    BundleReader_GetFootprintFile,
    BundleReader_GetBlockMap,
    BundleReader_GetManifest,
    BundleReader_GetPayloadPackages,
    BundleReader_GetPayloadPackage
};

static
VOID
ReaderDestroy(
    _Inout_ PVOID Object)
{
    PPACKAGE_READER Reader = Object;

    HeapFree(GetProcessHeap(), 0, Reader->Payload);
    AppxPackageRelease(Reader->Package);
}

HRESULT
PackageReaderCreate(
    _In_ IStream *Stream,
    _In_ BOOL Bundle,
    _Outptr_ PVOID *Reader)
{
    const APPX_PACKAGE_FILE *File;
    PPACKAGE_READER New;
    ULONG Index, Count;
    HRESULT hr;

    New = ObjectCreate(sizeof(*New), Bundle ? (const VOID *)&BundleReaderTable : (const VOID *)&PackageReaderTable,
                       Bundle ? &IID_IAppxBundleReader : &IID_IAppxPackageReader, NULL);
    if (!New)
        return E_OUTOFMEMORY;
    New->Object.Destroy = ReaderDestroy;
    hr = AppxPackageOpenStream(Stream, Bundle, &New->Package);
    if (SUCCEEDED(hr))
    {
        Count = AppxPackageCountFiles(New->Package);
        New->Payload = HeapAlloc(GetProcessHeap(), 0, Count * sizeof(*New->Payload));
        if (!New->Payload)
            hr = E_OUTOFMEMORY;
        for (Index = 0; New->Payload && Index < Count; Index++)
        {
            File = AppxPackageGetFile(New->Package, Index);
            if (IsPayload(File, Bundle))
                New->Payload[New->PayloadCount++] = File;
        }
    }
    if (FAILED(hr))
        ObjectRelease(New);
    else
        *Reader = New;
    return hr;
}
