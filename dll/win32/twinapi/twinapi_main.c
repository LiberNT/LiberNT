/*
 * PROJECT:     ReactOS twinapi.dll
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Immersive shell support
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

LONG g_ObjectCount;

typedef struct _CLASS_FACTORY
{
    IClassFactory IClassFactory_iface;
    const CLSID *ClassId;
    HRESULT (*Create)(IUnknown **Object);
} CLASS_FACTORY;

static
HRESULT
WINAPI
ClassFactory_QueryInterface(
    IClassFactory *iface,
    REFIID riid,
    void **ppv)
{
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    *ppv = iface;
    IClassFactory_AddRef(iface);
    return S_OK;
}

static
ULONG
WINAPI
ClassFactory_AddRef(IClassFactory *iface)
{
    InterlockedIncrement(&g_ObjectCount);
    return 2;
}

static
ULONG
WINAPI
ClassFactory_Release(IClassFactory *iface)
{
    InterlockedDecrement(&g_ObjectCount);
    return 1;
}

static
HRESULT
WINAPI
ClassFactory_CreateInstance(
    IClassFactory *iface,
    IUnknown *Outer,
    REFIID riid,
    void **ppv)
{
    CLASS_FACTORY *This = CONTAINING_RECORD(iface, CLASS_FACTORY, IClassFactory_iface);
    IUnknown *Object;
    HRESULT hr;

    *ppv = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;

    hr = This->Create(&Object);
    if (FAILED(hr))
        return hr;

    hr = IUnknown_QueryInterface(Object, riid, ppv);
    IUnknown_Release(Object);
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
        InterlockedIncrement(&g_ObjectCount);
    else
        InterlockedDecrement(&g_ObjectCount);
    return S_OK;
}

static const IClassFactoryVtbl ClassFactory_Vtbl =
{
    ClassFactory_QueryInterface,
    ClassFactory_AddRef,
    ClassFactory_Release,
    ClassFactory_CreateInstance,
    ClassFactory_LockServer,
};

static CLASS_FACTORY g_Factories[] =
{
    { { &ClassFactory_Vtbl }, &CLSID_FrameworkInputPane, FrameworkInputPane_Create },
    { { &ClassFactory_Vtbl }, &CLSID_VirtualDesktopManager, VirtualDesktopManager_Create },
};

BOOL
WINAPI
DllMain(HINSTANCE hinstDLL, DWORD dwReason, LPVOID lpvReserved)
{
    switch (dwReason)
    {
        case DLL_PROCESS_ATTACH:
            DisableThreadLibraryCalls(hinstDLL);
            break;
    }
    return TRUE;
}

HRESULT
WINAPI
TwinApiOrdinal9(VOID)
{

    DPRINT1("TwinApiOrdinal9: stub\n");
    return E_NOTIMPL;
}

HRESULT
WINAPI
DllCanUnloadNow(VOID)
{
    return g_ObjectCount ? S_FALSE : S_OK;
}

HRESULT
WINAPI
DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID *ppv)
{
    for (ULONG i = 0; i < ARRAYSIZE(g_Factories); i++)
    {
        if (IsEqualCLSID(rclsid, g_Factories[i].ClassId))
            return IClassFactory_QueryInterface(&g_Factories[i].IClassFactory_iface, riid, ppv);
    }

    *ppv = NULL;
    return CLASS_E_CLASSNOTAVAILABLE;
}
