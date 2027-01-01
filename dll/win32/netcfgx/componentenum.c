/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Lists the components of a configuration, all of them or those of one class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    IEnumNetCfgComponent Enumerator;
    LONG References;
    CONFIGURATION *Configuration;
    BOOL AllClasses;
    GUID ClassGuid;
    COMPONENT *Next;
} COMPONENT_ENUMERATOR;

static
COMPONENT_ENUMERATOR *
FromEnumerator(
    _In_ IEnumNetCfgComponent *Interface)
{
    return CONTAINING_RECORD(Interface, COMPONENT_ENUMERATOR, Enumerator);
}

static
COMPONENT *
TakeNext(
    _Inout_ COMPONENT_ENUMERATOR *Enumerator)
{
    COMPONENT *Component = NextComponent(Enumerator->Next, Enumerator->AllClasses ? NULL : &Enumerator->ClassGuid);

    Enumerator->Next = Component != NULL ? Component->Next : NULL;
    return Component;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_QueryInterface(
    IEnumNetCfgComponent *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    if (Object == NULL)
        return E_POINTER;

    *Object = NULL;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IEnumNetCfgComponent))
        return E_NOINTERFACE;

    *Object = Interface;
    IEnumNetCfgComponent_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Enumerator_AddRef(
    IEnumNetCfgComponent *Interface)
{
    return InterlockedIncrement(&FromEnumerator(Interface)->References);
}

static
ULONG
STDMETHODCALLTYPE
Enumerator_Release(
    IEnumNetCfgComponent *Interface)
{
    COMPONENT_ENUMERATOR *Enumerator = FromEnumerator(Interface);
    ULONG References = InterlockedDecrement(&Enumerator->References);

    if (References == 0)
    {
        INetCfg_Release(&Enumerator->Configuration->Configuration);
        CoTaskMemFree(Enumerator);
    }
    return References;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Next(
    IEnumNetCfgComponent *Interface,
    ULONG Count,
    INetCfgComponent **Components,
    ULONG *Fetched)
{
    COMPONENT_ENUMERATOR *Enumerator = FromEnumerator(Interface);
    COMPONENT *Component;
    ULONG Index;

    if (Components == NULL || (Fetched == NULL && Count > 1))
        return E_POINTER;

    for (Index = 0; Index < Count; Index++)
        Components[Index] = NULL;
    if (!Enumerator->Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    for (Index = 0; Index < Count; Index++)
    {
        Component = TakeNext(Enumerator);
        if (Component == NULL)
            break;
        Components[Index] = &Component->Component;
        INetCfgComponent_AddRef(Components[Index]);
    }
    if (Fetched != NULL)
        *Fetched = Index;
    return Index == Count ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Skip(
    IEnumNetCfgComponent *Interface,
    ULONG Count)
{
    COMPONENT_ENUMERATOR *Enumerator = FromEnumerator(Interface);

    if (!Enumerator->Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    while (Count != 0 && TakeNext(Enumerator) != NULL)
        Count--;
    return Count == 0 ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Reset(
    IEnumNetCfgComponent *Interface)
{
    COMPONENT_ENUMERATOR *Enumerator = FromEnumerator(Interface);

    Enumerator->Next = Enumerator->Configuration->Components;
    return S_OK;
}

/* The interface has the function, but nobody offers a copy */
static
HRESULT
STDMETHODCALLTYPE
Enumerator_Clone(
    IEnumNetCfgComponent *Interface,
    IEnumNetCfgComponent **Copy)
{
    return E_NOTIMPL;
}

static IEnumNetCfgComponentVtbl EnumeratorFunctions =
{
    Enumerator_QueryInterface,
    Enumerator_AddRef,
    Enumerator_Release,
    Enumerator_Next,
    Enumerator_Skip,
    Enumerator_Reset,
    Enumerator_Clone
};

HRESULT
CreateComponentEnumerator(
    _In_ CONFIGURATION *Configuration,
    _In_opt_ const GUID *ClassGuid,
    _Out_ IEnumNetCfgComponent **Enumerator)
{
    COMPONENT_ENUMERATOR *New = CoTaskMemAlloc(sizeof(*New));

    *Enumerator = NULL;
    if (New == NULL)
        return E_OUTOFMEMORY;

    ZeroMemory(New, sizeof(*New));
    New->Enumerator.lpVtbl = &EnumeratorFunctions;
    New->References = 1;
    New->Configuration = Configuration;
    New->AllClasses = ClassGuid == NULL;
    if (ClassGuid != NULL)
        New->ClassGuid = *ClassGuid;
    New->Next = Configuration->Components;
    INetCfg_AddRef(&Configuration->Configuration);
    *Enumerator = &New->Enumerator;
    return S_OK;
}
