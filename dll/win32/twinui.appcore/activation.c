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

HRESULT WINAPI LntActivateApplication(_In_ PCWSTR ApplicationUserModelId, _In_opt_ PCWSTR Arguments, _Out_ DWORD *ProcessId);

typedef struct _ACTIVATION_MANAGER
{
    IApplicationActivationManager IApplicationActivationManager_iface;
    LONG References;
} ACTIVATION_MANAGER, *PACTIVATION_MANAGER;

static LONG Uses;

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
        InterlockedDecrement(&Uses);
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

/* TODO: activation for files and protocols, once packages can register them */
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
    InterlockedIncrement(&Uses);
    return 2;
}

static
ULONG
STDMETHODCALLTYPE
FactoryRelease(
    IClassFactory *This)
{
    UNREFERENCED_PARAMETER(This);
    InterlockedDecrement(&Uses);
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

    UNREFERENCED_PARAMETER(This);
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    Manager = HeapAlloc(GetProcessHeap(), 0, sizeof(*Manager));
    if (!Manager)
        return E_OUTOFMEMORY;
    Manager->IApplicationActivationManager_iface.lpVtbl = &ManagerVtbl;
    Manager->References = 1;
    InterlockedIncrement(&Uses);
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
        InterlockedIncrement(&Uses);
    else
        InterlockedDecrement(&Uses);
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
    if (!IsEqualGUID(Class, &CLSID_ApplicationActivationManager))
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&Factory, Iid, Object);
}

HRESULT
WINAPI
DllCanUnloadNow(VOID)
{
    return Uses ? S_FALSE : S_OK;
}
