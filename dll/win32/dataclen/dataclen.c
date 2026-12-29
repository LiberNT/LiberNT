/*
 * PROJECT:     LiberNT Data Driven Disk Cleaner
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Entry points and class factory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "dataclen.h"

DEFINE_GUID(CLSID_DataDrivenCleaner, 0xC0E13E61, 0x0CC6, 0x11D1, 0xBB, 0xB6, 0x00, 0x60, 0x97, 0x8B, 0x2A, 0xE6);
DEFINE_GUID(CLSID_TemporaryFilesCleaner, 0x0B2C35D2, 0xC8BC, 0x4470, 0xBF, 0xC0, 0xD6, 0xBB, 0x12, 0x35, 0xE5, 0xCE);
DEFINE_GUID(CLSID_ChkdskTexts, 0x60F6E464, 0x4DEF, 0x11D2, 0xB2, 0xD9, 0x00, 0xC0, 0x4F, 0x8E, 0xEC, 0x8C);
DEFINE_GUID(CLSID_TemporaryFilesTexts, 0x60F6E465, 0x4DEF, 0x11D2, 0xB2, 0xD9, 0x00, 0xC0, 0x4F, 0x8E, 0xEC, 0x8C);

typedef struct _FACTORY
{
    IClassFactory Interface;
    const CLSID *Clsid;
    HRESULT (*Create)(UINT Context, REFIID Iid, PVOID *Object);
    UINT Context;
} FACTORY, *PFACTORY;

HINSTANCE Instance;
LONG ObjectCount;

static HRESULT STDMETHODCALLTYPE
Factory_QueryInterface(IClassFactory *This, REFIID Iid, PVOID *Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IClassFactory))
    {
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
Factory_AddRef(IClassFactory *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE
Factory_Release(IClassFactory *This)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE
Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, PVOID *Object)
{
    PFACTORY Factory = CONTAINING_RECORD(This, FACTORY, Interface);

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (Outer)
        return CLASS_E_NOAGGREGATION;
    return Factory->Create(Factory->Context, Iid, Object);
}

static HRESULT STDMETHODCALLTYPE
Factory_LockServer(IClassFactory *This, BOOL Lock)
{
    if (Lock)
        InterlockedIncrement(&ObjectCount);
    else
        InterlockedDecrement(&ObjectCount);
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static FACTORY Factories[] =
{
    { { (IClassFactoryVtbl *)&FactoryVtbl }, &CLSID_DataDrivenCleaner, CreateCleaner, 0 },
    { { (IClassFactoryVtbl *)&FactoryVtbl }, &CLSID_TemporaryFilesCleaner, CreateCleaner, 0 },
    { { (IClassFactoryVtbl *)&FactoryVtbl }, &CLSID_ChkdskTexts, CreateTextBag, IDS_CHKDSK },
    { { (IClassFactoryVtbl *)&FactoryVtbl }, &CLSID_TemporaryFilesTexts, CreateTextBag, IDS_TEMPORARY },
};

HRESULT WINAPI
DllGetClassObject(REFCLSID Clsid, REFIID Iid, PVOID *Object)
{
    ULONG i;

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    for (i = 0; i < _countof(Factories); i++)
        if (IsEqualCLSID(Clsid, Factories[i].Clsid))
            return IClassFactory_QueryInterface(&Factories[i].Interface, Iid, Object);
    return CLASS_E_CLASSNOTAVAILABLE;
}

HRESULT WINAPI
DllCanUnloadNow(VOID)
{
    return ReadAcquire(&ObjectCount) ? S_FALSE : S_OK;
}

BOOL WINAPI
DllMain(HINSTANCE Module, DWORD Reason, PVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        Instance = Module;
        DisableThreadLibraryCalls(Module);
    }
    return TRUE;
}
