/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The interfaces between the components of a binding path
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    INetCfgBindingInterface Interface;
    LONG References;
    COMPONENT *Upper;
    COMPONENT *Lower;
} INTERFACE_OBJECT;

typedef struct
{
    IEnumNetCfgBindingInterface Enumerator;
    LONG References;
    CONFIGURATION *Configuration;
    BINDING_PATH Path;
    ULONG Next;
} INTERFACE_ENUMERATOR;

static
INTERFACE_OBJECT *
FromInterfaceObject(
    _In_ INetCfgBindingInterface *Interface)
{
    return CONTAINING_RECORD(Interface, INTERFACE_OBJECT, Interface);
}

static
INTERFACE_ENUMERATOR *
FromEnumerator(
    _In_ IEnumNetCfgBindingInterface *Interface)
{
    return CONTAINING_RECORD(Interface, INTERFACE_ENUMERATOR, Enumerator);
}

static
HRESULT
STDMETHODCALLTYPE
Interface_QueryInterface(
    INetCfgBindingInterface *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    if (Object == NULL)
        return E_POINTER;

    *Object = NULL;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_INetCfgBindingInterface))
        return E_NOINTERFACE;

    *Object = Interface;
    INetCfgBindingInterface_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Interface_AddRef(
    INetCfgBindingInterface *Interface)
{
    return InterlockedIncrement(&FromInterfaceObject(Interface)->References);
}

static
ULONG
STDMETHODCALLTYPE
Interface_Release(
    INetCfgBindingInterface *Interface)
{
    INTERFACE_OBJECT *Binding = FromInterfaceObject(Interface);
    ULONG References = InterlockedDecrement(&Binding->References);

    if (References == 0)
    {
        INetCfg_Release(&Binding->Upper->Configuration->Configuration);
        CoTaskMemFree(Binding);
    }
    return References;
}

static
HRESULT
STDMETHODCALLTYPE
Interface_GetName(
    INetCfgBindingInterface *Interface,
    LPWSTR *Name)
{
    const INTERFACE_OBJECT *Binding = FromInterfaceObject(Interface);
    SIZE_T Length;
    PCWSTR Shared;

    if (Name == NULL)
        return E_POINTER;

    *Name = NULL;
    if (!FindBinding(Binding->Upper, Binding->Lower, &Shared, &Length))
        return E_UNEXPECTED;

    *Name = CoTaskMemAlloc((Length + 1) * sizeof(WCHAR));
    if (*Name == NULL)
        return E_OUTOFMEMORY;

    CopyMemory(*Name, Shared, Length * sizeof(WCHAR));
    (*Name)[Length] = UNICODE_NULL;
    return S_OK;
}

static
HRESULT
ReturnComponent(
    _In_ COMPONENT *Component,
    _Out_opt_ INetCfgComponent **Interface)
{
    if (Interface == NULL)
        return E_POINTER;

    *Interface = &Component->Component;
    INetCfgComponent_AddRef(*Interface);
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Interface_GetUpperComponent(
    INetCfgBindingInterface *Interface,
    INetCfgComponent **Component)
{
    return ReturnComponent(FromInterfaceObject(Interface)->Upper, Component);
}

static
HRESULT
STDMETHODCALLTYPE
Interface_GetLowerComponent(
    INetCfgBindingInterface *Interface,
    INetCfgComponent **Component)
{
    return ReturnComponent(FromInterfaceObject(Interface)->Lower, Component);
}

static INetCfgBindingInterfaceVtbl InterfaceFunctions =
{
    Interface_QueryInterface,
    Interface_AddRef,
    Interface_Release,
    Interface_GetName,
    Interface_GetUpperComponent,
    Interface_GetLowerComponent
};

static
HRESULT
CreateInterface(
    _In_ COMPONENT *Upper,
    _In_ COMPONENT *Lower,
    _Out_ INetCfgBindingInterface **Interface)
{
    INTERFACE_OBJECT *New = CoTaskMemAlloc(sizeof(*New));

    *Interface = NULL;
    if (New == NULL)
        return E_OUTOFMEMORY;

    New->Interface.lpVtbl = &InterfaceFunctions;
    New->References = 1;
    New->Upper = Upper;
    New->Lower = Lower;
    INetCfg_AddRef(&Upper->Configuration->Configuration);
    *Interface = &New->Interface;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_QueryInterface(
    IEnumNetCfgBindingInterface *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    if (Object == NULL)
        return E_POINTER;

    *Object = NULL;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IEnumNetCfgBindingInterface))
        return E_NOINTERFACE;

    *Object = Interface;
    IEnumNetCfgBindingInterface_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Enumerator_AddRef(
    IEnumNetCfgBindingInterface *Interface)
{
    return InterlockedIncrement(&FromEnumerator(Interface)->References);
}

static
ULONG
STDMETHODCALLTYPE
Enumerator_Release(
    IEnumNetCfgBindingInterface *Interface)
{
    INTERFACE_ENUMERATOR *Enumerator = FromEnumerator(Interface);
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
    IEnumNetCfgBindingInterface *Interface,
    ULONG Count,
    INetCfgBindingInterface **Interfaces,
    ULONG *Fetched)
{
    INTERFACE_ENUMERATOR *Enumerator = FromEnumerator(Interface);
    COMPONENT **Components = &Enumerator->Path.Components[Enumerator->Next];
    ULONG Index, Left = Enumerator->Path.Depth - 1 - Enumerator->Next;
    HRESULT hr = S_OK;

    if (Interfaces == NULL || (Fetched == NULL && Count > 1))
        return E_POINTER;

    for (Index = 0; Index < Count; Index++)
        Interfaces[Index] = NULL;
    for (Index = 0; Index < Count && Index < Left; Index++)
    {
        hr = CreateInterface(Components[Index], Components[Index + 1], &Interfaces[Index]);
        if (FAILED(hr))
            break;
    }

    while (FAILED(hr) && Index != 0)
    {
        Index--;
        INetCfgBindingInterface_Release(Interfaces[Index]);
        Interfaces[Index] = NULL;
    }

    Enumerator->Next += Index;
    if (Fetched != NULL)
        *Fetched = Index;
    if (FAILED(hr))
        return hr;
    return Index == Count ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Skip(
    IEnumNetCfgBindingInterface *Interface,
    ULONG Count)
{
    INTERFACE_ENUMERATOR *Enumerator = FromEnumerator(Interface);
    ULONG Left = Enumerator->Path.Depth - 1 - Enumerator->Next;

    Enumerator->Next += min(Count, Left);
    return Count <= Left ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Reset(
    IEnumNetCfgBindingInterface *Interface)
{
    FromEnumerator(Interface)->Next = 0;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Clone(
    IEnumNetCfgBindingInterface *Interface,
    IEnumNetCfgBindingInterface **Copy)
{
    return E_NOTIMPL;
}

static IEnumNetCfgBindingInterfaceVtbl EnumeratorFunctions =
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
CreateInterfaceEnumerator(
    _In_ CONFIGURATION *Configuration,
    _In_ const BINDING_PATH *Path,
    _Out_ IEnumNetCfgBindingInterface **Enumerator)
{
    INTERFACE_ENUMERATOR *New = CoTaskMemAlloc(sizeof(*New));

    *Enumerator = NULL;
    if (New == NULL)
        return E_OUTOFMEMORY;

    New->Enumerator.lpVtbl = &EnumeratorFunctions;
    New->References = 1;
    New->Configuration = Configuration;
    New->Path = *Path;
    New->Next = 0;
    INetCfg_AddRef(&Configuration->Configuration);
    *Enumerator = &New->Enumerator;
    return S_OK;
}
