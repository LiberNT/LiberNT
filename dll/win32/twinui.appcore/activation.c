/*
 * PROJECT:     LiberNT twinui.appcore.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ApplicationActivationManager, which starts the applications of packages
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <shobjidl.h>
#include "activation.h"

static const CLSID CLSID_PackageFileVerb = { 0xBFEC0C93, 0x0B7D, 0x4F2C, { 0xB0, 0x9C, 0xAF, 0xFF, 0xC4, 0xBD, 0xAE, 0x78 } };
static const CLSID CLSID_PackageProtocolVerb = { 0xA56A841F, 0xE974, 0x45C1, { 0x80, 0x01, 0x7E, 0x3F, 0x8A, 0x08, 0x59, 0x17 } };

typedef struct _ACTIVATION_MANAGER
{
    IApplicationActivationManager IApplicationActivationManager_iface;
    LONG References;
} ACTIVATION_MANAGER, *PACTIVATION_MANAGER;

LONG ModuleUses;

static
PACTIVATION_MANAGER
ManagerFromInterface(
    _In_ IApplicationActivationManager *This)
{
    return CONTAINING_RECORD(This, ACTIVATION_MANAGER, IApplicationActivationManager_iface);
}

static
HRESULT
STDMETHODCALLTYPE
ManagerQueryInterface(
    IApplicationActivationManager *This,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IApplicationActivationManager))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    IApplicationActivationManager_AddRef(This);
    *Object = This;
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
ManagerAddRef(
    IApplicationActivationManager *This)
{
    return InterlockedIncrement(&ManagerFromInterface(This)->References);
}

static
ULONG
STDMETHODCALLTYPE
ManagerRelease(
    IApplicationActivationManager *This)
{
    PACTIVATION_MANAGER Manager = ManagerFromInterface(This);
    LONG References = InterlockedDecrement(&Manager->References);

    if (!References)
    {
        HeapFree(GetProcessHeap(), 0, Manager);
        InterlockedDecrement(&ModuleUses);
    }
    return References;
}

/* TODO: Windows 11 shows an error and a splash screen, unless AO_NOERRORUI and AO_NOSPLASHSCREEN ask it not to */
static
HRESULT
STDMETHODCALLTYPE
ManagerActivateApplication(
    IApplicationActivationManager *This,
    LPCWSTR ApplicationUserModelId,
    LPCWSTR Arguments,
    ACTIVATEOPTIONS Options,
    DWORD *ProcessId)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Options);

    if (!ApplicationUserModelId || !ProcessId)
        return HRESULT_FROM_WIN32(RPC_X_NULL_REF_POINTER);
    return LntActivateApplication(ApplicationUserModelId, Arguments, ProcessId);
}

/* TODO: activation for files and protocols */
static
HRESULT
STDMETHODCALLTYPE
ManagerActivateForFile(
    IApplicationActivationManager *This,
    LPCWSTR ApplicationUserModelId,
    IShellItemArray *Items,
    LPCWSTR Verb,
    DWORD *ProcessId)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(ApplicationUserModelId);
    UNREFERENCED_PARAMETER(Items);
    UNREFERENCED_PARAMETER(Verb);
    UNREFERENCED_PARAMETER(ProcessId);
    return E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
ManagerActivateForProtocol(
    IApplicationActivationManager *This,
    LPCWSTR ApplicationUserModelId,
    IShellItemArray *Items,
    DWORD *ProcessId)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(ApplicationUserModelId);
    UNREFERENCED_PARAMETER(Items);
    UNREFERENCED_PARAMETER(ProcessId);
    return E_NOTIMPL;
}

static IApplicationActivationManagerVtbl ManagerVtbl =
{
    ManagerQueryInterface,
    ManagerAddRef,
    ManagerRelease,
    ManagerActivateApplication,
    ManagerActivateForFile,
    ManagerActivateForProtocol
};

static IClassFactory Factory, FileVerbFactory, ProtocolVerbFactory;

static
HRESULT
STDMETHODCALLTYPE
FactoryQueryInterface(
    IClassFactory *This,
    REFIID Iid,
    void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualGUID(Iid, &IID_IUnknown) && !IsEqualGUID(Iid, &IID_IClassFactory))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    IClassFactory_AddRef(This);
    *Object = This;
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
FactoryAddRef(
    IClassFactory *This)
{
    UNREFERENCED_PARAMETER(This);
    InterlockedIncrement(&ModuleUses);
    return 2;
}

static
ULONG
STDMETHODCALLTYPE
FactoryRelease(
    IClassFactory *This)
{
    UNREFERENCED_PARAMETER(This);
    InterlockedDecrement(&ModuleUses);
    return 1;
}

static
HRESULT
STDMETHODCALLTYPE
FactoryCreateInstance(
    IClassFactory *This,
    IUnknown *Outer,
    REFIID Iid,
    void **Object)
{
    PACTIVATION_MANAGER Manager;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    if (This != &Factory)
        return CreatePackageVerb(This == &ProtocolVerbFactory, Iid, Object);
    Manager = HeapAlloc(GetProcessHeap(), 0, sizeof(*Manager));
    if (!Manager)
        return E_OUTOFMEMORY;
    Manager->IApplicationActivationManager_iface.lpVtbl = &ManagerVtbl;
    Manager->References = 1;
    InterlockedIncrement(&ModuleUses);
    hr = IApplicationActivationManager_QueryInterface(&Manager->IApplicationActivationManager_iface, Iid, Object);
    IApplicationActivationManager_Release(&Manager->IApplicationActivationManager_iface);
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
FactoryLockServer(
    IClassFactory *This,
    BOOL Lock)
{
    UNREFERENCED_PARAMETER(This);
    if (Lock)
        InterlockedIncrement(&ModuleUses);
    else
        InterlockedDecrement(&ModuleUses);
    return S_OK;
}

static IClassFactoryVtbl FactoryVtbl =
{
    FactoryQueryInterface,
    FactoryAddRef,
    FactoryRelease,
    FactoryCreateInstance,
    FactoryLockServer
};

static IClassFactory Factory = { &FactoryVtbl };
static IClassFactory FileVerbFactory = { &FactoryVtbl };
static IClassFactory ProtocolVerbFactory = { &FactoryVtbl };

HRESULT
WINAPI
DllGetClassObject(
    _In_ REFCLSID Class,
    _In_ REFIID Iid,
    _Outptr_ void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (IsEqualGUID(Class, &CLSID_ApplicationActivationManager))
        return IClassFactory_QueryInterface(&Factory, Iid, Object);
    if (IsEqualGUID(Class, &CLSID_PackageFileVerb))
        return IClassFactory_QueryInterface(&FileVerbFactory, Iid, Object);
    if (IsEqualGUID(Class, &CLSID_PackageProtocolVerb))
        return IClassFactory_QueryInterface(&ProtocolVerbFactory, Iid, Object);
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT
WINAPI
DllCanUnloadNow(VOID)
{
    return ModuleUses ? S_FALSE : S_OK;
}
