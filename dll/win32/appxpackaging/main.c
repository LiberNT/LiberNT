/*
 * PROJECT:     LiberNT Package API
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Entry points and class factories
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "appxpackaging_p.h"

static LONG ModuleReferences;

typedef struct _FACTORY
{
    IAppxFactory IAppxFactory_iface;
    IAppxBundleFactory IAppxBundleFactory_iface;
    LONG References;
} FACTORY, *PFACTORY;

static
HRESULT
FactoryQueryInterface(
    _In_ PFACTORY Factory,
    _In_ REFIID Iid,
    _Outptr_ PVOID *Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IAppxFactory))
    {
        *Object = &Factory->IAppxFactory_iface;
    }
    else if (IsEqualIID(Iid, &IID_IAppxBundleFactory))
    {
        *Object = &Factory->IAppxBundleFactory_iface;
    }
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&Factory->References);
    return S_OK;
}

static
ULONG
FactoryRelease(
    _In_ PFACTORY Factory)
{
    ULONG References = InterlockedDecrement(&Factory->References);

    if (!References)
    {
        HeapFree(GetProcessHeap(), 0, Factory);
        InterlockedDecrement(&ModuleReferences);
    }
    return References;
}

static
PFACTORY
FromFactory(
    _In_ IAppxFactory *iface)
{
    return CONTAINING_RECORD(iface, FACTORY, IAppxFactory_iface);
}

static
PFACTORY
FromBundleFactory(
    _In_ IAppxBundleFactory *iface)
{
    return CONTAINING_RECORD(iface, FACTORY, IAppxBundleFactory_iface);
}

static
HRESULT
WINAPI
Factory_QueryInterface(
    IAppxFactory *iface,
    REFIID Iid,
    void **Object)
{
    return FactoryQueryInterface(FromFactory(iface), Iid, Object);
}

static
ULONG
WINAPI
Factory_AddRef(
    IAppxFactory *iface)
{
    return InterlockedIncrement(&FromFactory(iface)->References);
}

static
ULONG
WINAPI
Factory_Release(
    IAppxFactory *iface)
{
    return FactoryRelease(FromFactory(iface));
}

static
HRESULT
WINAPI
Factory_CreatePackageWriter(
    IAppxFactory *iface,
    IStream *Stream,
    APPX_PACKAGE_SETTINGS *Settings,
    IAppxPackageWriter **Writer)
{
    if (!Stream || !Settings || !Writer)
        return E_POINTER;
    /* TODO: write packages */
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
Factory_CreatePackageReader(
    IAppxFactory *iface,
    IStream *Stream,
    IAppxPackageReader **Reader)
{
    if (!Stream || !Reader)
        return E_POINTER;
    return PackageReaderCreate(Stream, FALSE, (PVOID *)Reader);
}

static
HRESULT
WINAPI
Factory_CreateManifestReader(
    IAppxFactory *iface,
    IStream *Stream,
    IAppxManifestReader **Reader)
{
    IStream *Copy;
    HRESULT hr;

    if (!Stream || !Reader)
        return E_POINTER;
    hr = StreamCopy(Stream, &Copy);
    if (FAILED(hr))
        return hr;
    hr = ManifestReaderCreate(Copy, NULL, NULL, Reader);
    IStream_Release(Copy);
    return hr;
}

static
HRESULT
WINAPI
Factory_CreateBlockMapReader(
    IAppxFactory *iface,
    IStream *Stream,
    IAppxBlockMapReader **Reader)
{
    IStream *Copy;
    HRESULT hr;

    if (!Stream || !Reader)
        return E_POINTER;
    hr = StreamCopy(Stream, &Copy);
    if (FAILED(hr))
        return hr;
    hr = BlockMapReaderCreate(Copy, NULL, NULL, Reader);
    IStream_Release(Copy);
    return hr;
}

static
HRESULT
WINAPI
Factory_CreateValidatedBlockMapReader(
    IAppxFactory *iface,
    IStream *Stream,
    LPCWSTR SignatureFile,
    IAppxBlockMapReader **Reader)
{
    if (!Stream || !SignatureFile || !Reader)
        return E_POINTER;
    /* TODO: check the signature, which has to come before anything is read from the block map */
    return E_NOTIMPL;
}

static const IAppxFactoryVtbl FactoryTable =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreatePackageWriter,
    Factory_CreatePackageReader,
    Factory_CreateManifestReader,
    Factory_CreateBlockMapReader,
    Factory_CreateValidatedBlockMapReader
};

static
HRESULT
WINAPI
BundleFactory_QueryInterface(
    IAppxBundleFactory *iface,
    REFIID Iid,
    void **Object)
{
    return FactoryQueryInterface(FromBundleFactory(iface), Iid, Object);
}

static
ULONG
WINAPI
BundleFactory_AddRef(
    IAppxBundleFactory *iface)
{
    return InterlockedIncrement(&FromBundleFactory(iface)->References);
}

static
ULONG
WINAPI
BundleFactory_Release(
    IAppxBundleFactory *iface)
{
    return FactoryRelease(FromBundleFactory(iface));
}

static
HRESULT
WINAPI
BundleFactory_CreateBundleWriter(
    IAppxBundleFactory *iface,
    IStream *Stream,
    UINT64 Version,
    IAppxBundleWriter **Writer)
{
    if (!Stream || !Writer)
        return E_POINTER;
    /* TODO: write bundles */
    return E_NOTIMPL;
}

static
HRESULT
WINAPI
BundleFactory_CreateBundleReader(
    IAppxBundleFactory *iface,
    IStream *Stream,
    IAppxBundleReader **Reader)
{
    if (!Stream || !Reader)
        return E_POINTER;
    return PackageReaderCreate(Stream, TRUE, (PVOID *)Reader);
}

static
HRESULT
WINAPI
BundleFactory_CreateBundleManifestReader(
    IAppxBundleFactory *iface,
    IStream *Stream,
    IAppxBundleManifestReader **Reader)
{
    IStream *Copy;
    HRESULT hr;

    if (!Stream || !Reader)
        return E_POINTER;
    hr = StreamCopy(Stream, &Copy);
    if (FAILED(hr))
        return hr;
    hr = BundleManifestReaderCreate(Copy, NULL, NULL, Reader);
    IStream_Release(Copy);
    return hr;
}

static const IAppxBundleFactoryVtbl BundleFactoryTable =
{
    BundleFactory_QueryInterface,
    BundleFactory_AddRef,
    BundleFactory_Release,
    BundleFactory_CreateBundleWriter,
    BundleFactory_CreateBundleReader,
    BundleFactory_CreateBundleManifestReader
};

static
HRESULT
WINAPI
ClassFactory_QueryInterface(
    IClassFactory *iface,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    *Object = iface;
    IClassFactory_AddRef(iface);
    return S_OK;
}

static
ULONG
WINAPI
ClassFactory_AddRef(
    IClassFactory *iface)
{
    InterlockedIncrement(&ModuleReferences);
    return 2;
}

static
ULONG
WINAPI
ClassFactory_Release(
    IClassFactory *iface)
{
    InterlockedDecrement(&ModuleReferences);
    return 1;
}

static
HRESULT
WINAPI
ClassFactory_CreateInstance(
    IClassFactory *iface,
    IUnknown *Outer,
    REFIID Iid,
    void **Object)
{
    PFACTORY Factory;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    Factory = HeapAlloc(GetProcessHeap(), 0, sizeof(*Factory));
    if (!Factory)
        return E_OUTOFMEMORY;
    Factory->IAppxFactory_iface.lpVtbl = (IAppxFactoryVtbl *)&FactoryTable;
    Factory->IAppxBundleFactory_iface.lpVtbl = (IAppxBundleFactoryVtbl *)&BundleFactoryTable;
    Factory->References = 1;
    InterlockedIncrement(&ModuleReferences);
    hr = FactoryQueryInterface(Factory, Iid, Object);
    FactoryRelease(Factory);
    return hr;
}

static
HRESULT
WINAPI
ClassFactory_LockServer(
    IClassFactory *iface,
    BOOL Lock)
{
    if (Lock)
        InterlockedIncrement(&ModuleReferences);
    else
        InterlockedDecrement(&ModuleReferences);
    return S_OK;
}

static const IClassFactoryVtbl ClassFactoryTable =
{
    ClassFactory_QueryInterface,
    ClassFactory_AddRef,
    ClassFactory_Release,
    ClassFactory_CreateInstance,
    ClassFactory_LockServer
};

static IClassFactory ClassFactory = { (IClassFactoryVtbl *)&ClassFactoryTable };

VOID
ModuleReference(
    _In_ LONG Change)
{
    InterlockedExchangeAdd(&ModuleReferences, Change);
}

HRESULT
WINAPI
DllGetClassObject(
    _In_ REFCLSID Clsid,
    _In_ REFIID Iid,
    _Outptr_ PVOID *Object)
{
    if (!IsEqualCLSID(Clsid, &CLSID_AppxFactory) && !IsEqualCLSID(Clsid, &CLSID_AppxBundleFactory))
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&ClassFactory, Iid, Object);
}

HRESULT
WINAPI
DllCanUnloadNow(VOID)
{
    return ModuleReferences || AppxCountStreams() ? S_FALSE : S_OK;
}
