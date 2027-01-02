/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The paths from a component down to the adapters that it reaches
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct
{
    INetCfgBindingPath Interface;
    LONG References;
    CONFIGURATION *Configuration;
    BINDING_PATH Path;
} PATH_OBJECT;

typedef struct
{
    IEnumNetCfgBindingPath Enumerator;
    LONG References;
    CONFIGURATION *Configuration;
    BINDING_PATH *First;
    BINDING_PATH **End;
    BINDING_PATH *Next;
} PATH_ENUMERATOR;

static
PATH_OBJECT *
FromPath(
    _In_ INetCfgBindingPath *Interface)
{
    return CONTAINING_RECORD(Interface, PATH_OBJECT, Interface);
}

static
PATH_ENUMERATOR *
FromEnumerator(
    _In_ IEnumNetCfgBindingPath *Interface)
{
    return CONTAINING_RECORD(Interface, PATH_ENUMERATOR, Enumerator);
}

/* A lightweight filter binds to the adapters of its media types, and nothing binds to a filter */
BOOL
FindBinding(
    _In_ const COMPONENT *Upper,
    _In_ const COMPONENT *Lower,
    _Out_opt_ PCWSTR *Name,
    _Out_opt_ SIZE_T *Length)
{
    PCWSTR Media = Upper->Texts[TextFilterMedia], Range = Lower->Texts[TextUpperRange];

    if (IsAdapterClass(&Upper->ClassGuid) || Lower->Texts[TextFilterMedia] != NULL)
        return FALSE;
    if (Media == NULL)
        return FindSharedName(Upper->Texts[TextLowerRange], Range, Name, Length);

    return IsAdapterClass(&Lower->ClassGuid) && FindSharedName(Media, Lower->Texts[TextLowerRange], NULL, NULL) &&
           FindSharedName(Range, Range, Name, Length);
}

static
BOOL
IsOnPath(
    _In_ const BINDING_PATH *Path,
    _In_ const COMPONENT *Component)
{
    ULONG Index = 0;

    while (Index < Path->Depth && Path->Components[Index] != Component)
        Index++;
    return Index < Path->Depth;
}

static
HRESULT
KeepPath(
    _Inout_ PATH_ENUMERATOR *Enumerator,
    _In_ const BINDING_PATH *Path)
{
    BINDING_PATH *Copy = CoTaskMemAlloc(sizeof(*Copy));

    if (Copy == NULL)
        return E_OUTOFMEMORY;

    *Copy = *Path;
    Copy->Next = NULL;
    *Enumerator->End = Copy;
    Enumerator->End = &Copy->Next;
    return S_OK;
}

/* Goes down to every adapter that the path reaches, and keeps the paths with the component on them */
static
HRESULT
ExtendPath(
    _Inout_ PATH_ENUMERATOR *Enumerator,
    _In_ const COMPONENT *Component,
    _Inout_ BINDING_PATH *Path)
{
    static const GUID *const Order[] =
    {
        &GUID_DEVCLASS_NET, &GUID_DEVCLASS_NETTRANS, &GUID_DEVCLASS_NETCLIENT, &GUID_DEVCLASS_NETSERVICE
    };
    const COMPONENT *Last = Path->Components[Path->Depth - 1];
    COMPONENT *Lower, *First = Enumerator->Configuration->Components;
    HRESULT hr = S_OK;
    ULONG Index;

    if (IsAdapterClass(&Last->ClassGuid))
        return Path->Depth > 1 && IsOnPath(Path, Component) ? KeepPath(Enumerator, Path) : S_OK;
    if (Path->Depth == MAX_BINDING_DEPTH)
        return S_OK;

    for (Index = 0; Index < ARRAYSIZE(Order); Index++)
    {
        for (Lower = NextComponent(First, Order[Index]); Lower != NULL && SUCCEEDED(hr);
             Lower = NextComponent(Lower->Next, Order[Index]))
        {
            if (IsOnPath(Path, Lower) || !FindBinding(Last, Lower, NULL, NULL))
                continue;
            Path->Components[Path->Depth++] = Lower;
            hr = ExtendPath(Enumerator, Component, Path);
            Path->Depth--;
        }
    }
    return hr;
}

/* Below a component are the paths that start at it, above it are all that go through it */
static
HRESULT
FindPaths(
    _Inout_ PATH_ENUMERATOR *Enumerator,
    _In_ COMPONENT *Component,
    _In_ DWORD Flags)
{
    static const GUID *const Order[] = { &GUID_DEVCLASS_NETCLIENT, &GUID_DEVCLASS_NETSERVICE, &GUID_DEVCLASS_NETTRANS };
    COMPONENT *Owner, *First = Enumerator->Configuration->Components;
    BINDING_PATH Path;
    HRESULT hr = S_OK;
    ULONG Index;

    Path.Next = NULL;
    Path.Depth = 1;
    if (Flags == EBP_BELOW)
    {
        Path.Components[0] = Component;
        return ExtendPath(Enumerator, Component, &Path);
    }

    for (Index = 0; Index < ARRAYSIZE(Order); Index++)
    {
        for (Owner = NextComponent(First, Order[Index]); Owner != NULL && SUCCEEDED(hr);
             Owner = NextComponent(Owner->Next, Order[Index]))
        {
            Path.Components[0] = Owner;
            hr = ExtendPath(Enumerator, Component, &Path);
        }
    }
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
Path_QueryInterface(
    INetCfgBindingPath *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    if (Object == NULL)
        return E_POINTER;

    *Object = NULL;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_INetCfgBindingPath))
        return E_NOINTERFACE;

    *Object = Interface;
    INetCfgBindingPath_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Path_AddRef(
    INetCfgBindingPath *Interface)
{
    return InterlockedIncrement(&FromPath(Interface)->References);
}

static
ULONG
STDMETHODCALLTYPE
Path_Release(
    INetCfgBindingPath *Interface)
{
    PATH_OBJECT *Path = FromPath(Interface);
    ULONG References = InterlockedDecrement(&Path->References);

    if (References == 0)
    {
        INetCfg_Release(&Path->Configuration->Configuration);
        CoTaskMemFree(Path);
    }
    return References;
}

static
HRESULT
STDMETHODCALLTYPE
Path_IsSamePathAs(
    INetCfgBindingPath *Interface,
    INetCfgBindingPath *Other)
{
    LPWSTR Token = NULL, OtherToken = NULL;
    HRESULT hr;

    if (Other == NULL)
        return E_POINTER;

    hr = INetCfgBindingPath_GetPathToken(Interface, &Token);
    if (SUCCEEDED(hr))
        hr = INetCfgBindingPath_GetPathToken(Other, &OtherToken);
    if (SUCCEEDED(hr))
        hr = _wcsicmp(Token, OtherToken) == 0 ? S_OK : S_FALSE;

    CoTaskMemFree(Token);
    CoTaskMemFree(OtherToken);
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
Path_IsSubPathOf(
    INetCfgBindingPath *Interface,
    INetCfgBindingPath *Other)
{
    /* TODO: Whether one path is a part of another one */
    return E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
Path_IsEnabled(
    INetCfgBindingPath *Interface)
{
    /* TODO: A path cannot be disabled, so every one is enabled */
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Path_Enable(
    INetCfgBindingPath *Interface,
    BOOL Enable)
{
    /* TODO: A path cannot be disabled */
    return E_NOTIMPL;
}

/* An adapter is named by its device, because two of them can have the same component identifier */
static
PCWSTR
PathName(
    _In_ const COMPONENT *Component)
{
    PCWSTR Name = Component->Texts[IsAdapterClass(&Component->ClassGuid) ? TextDeviceId : TextId];

    return Name != NULL ? Name : L"";
}

static
HRESULT
STDMETHODCALLTYPE
Path_GetPathToken(
    INetCfgBindingPath *Interface,
    LPWSTR *Token)
{
    static const WCHAR Arrow[] = L"->";
    const BINDING_PATH *Path = &FromPath(Interface)->Path;
    SIZE_T Length = 1;
    ULONG Index;

    if (Token == NULL)
        return E_POINTER;

    for (Index = 0; Index < Path->Depth; Index++)
        Length += wcslen(PathName(Path->Components[Index])) + ARRAYSIZE(Arrow) - 1;
    *Token = CoTaskMemAlloc(Length * sizeof(WCHAR));
    if (*Token == NULL)
        return E_OUTOFMEMORY;

    wcscpy(*Token, PathName(Path->Components[0]));
    for (Index = 1; Index < Path->Depth; Index++)
    {
        wcscat(*Token, Arrow);
        wcscat(*Token, PathName(Path->Components[Index]));
    }
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Path_GetOwner(
    INetCfgBindingPath *Interface,
    INetCfgComponent **Component)
{
    if (Component == NULL)
        return E_POINTER;

    *Component = &FromPath(Interface)->Path.Components[0]->Component;
    INetCfgComponent_AddRef(*Component);
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Path_GetDepth(
    INetCfgBindingPath *Interface,
    ULONG *Depth)
{
    if (Depth == NULL)
        return E_POINTER;

    *Depth = FromPath(Interface)->Path.Depth;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Path_EnumBindingInterfaces(
    INetCfgBindingPath *Interface,
    IEnumNetCfgBindingInterface **Interfaces)
{
    PATH_OBJECT *Path = FromPath(Interface);

    if (Interfaces == NULL)
        return E_POINTER;
    return CreateInterfaceEnumerator(Path->Configuration, &Path->Path, Interfaces);
}

static INetCfgBindingPathVtbl PathFunctions =
{
    Path_QueryInterface,
    Path_AddRef,
    Path_Release,
    Path_IsSamePathAs,
    Path_IsSubPathOf,
    Path_IsEnabled,
    Path_Enable,
    Path_GetPathToken,
    Path_GetOwner,
    Path_GetDepth,
    Path_EnumBindingInterfaces
};

static
HRESULT
CreatePath(
    _In_ CONFIGURATION *Configuration,
    _In_ const BINDING_PATH *Path,
    _Out_ INetCfgBindingPath **Interface)
{
    PATH_OBJECT *New = CoTaskMemAlloc(sizeof(*New));

    *Interface = NULL;
    if (New == NULL)
        return E_OUTOFMEMORY;

    New->Interface.lpVtbl = &PathFunctions;
    New->References = 1;
    New->Configuration = Configuration;
    New->Path = *Path;
    INetCfg_AddRef(&Configuration->Configuration);
    *Interface = &New->Interface;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_QueryInterface(
    IEnumNetCfgBindingPath *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    if (Object == NULL)
        return E_POINTER;

    *Object = NULL;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IEnumNetCfgBindingPath))
        return E_NOINTERFACE;

    *Object = Interface;
    IEnumNetCfgBindingPath_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Enumerator_AddRef(
    IEnumNetCfgBindingPath *Interface)
{
    return InterlockedIncrement(&FromEnumerator(Interface)->References);
}

static
ULONG
STDMETHODCALLTYPE
Enumerator_Release(
    IEnumNetCfgBindingPath *Interface)
{
    PATH_ENUMERATOR *Enumerator = FromEnumerator(Interface);
    ULONG References = InterlockedDecrement(&Enumerator->References);
    BINDING_PATH *Path;

    if (References == 0)
    {
        while ((Path = Enumerator->First) != NULL)
        {
            Enumerator->First = Path->Next;
            CoTaskMemFree(Path);
        }
        INetCfg_Release(&Enumerator->Configuration->Configuration);
        CoTaskMemFree(Enumerator);
    }
    return References;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Next(
    IEnumNetCfgBindingPath *Interface,
    ULONG Count,
    INetCfgBindingPath **Paths,
    ULONG *Fetched)
{
    PATH_ENUMERATOR *Enumerator = FromEnumerator(Interface);
    BINDING_PATH *Next = Enumerator->Next;
    HRESULT hr = S_OK;
    ULONG Index;

    if (Paths == NULL || (Fetched == NULL && Count > 1))
        return E_POINTER;

    for (Index = 0; Index < Count; Index++)
        Paths[Index] = NULL;
    for (Index = 0; Index < Count && Next != NULL; Index++)
    {
        hr = CreatePath(Enumerator->Configuration, Next, &Paths[Index]);
        if (FAILED(hr))
            break;
        Next = Next->Next;
    }

    /* Without memory nothing is given out, and the next call starts at the same path */
    if (FAILED(hr))
    {
        while (Index != 0)
        {
            Index--;
            INetCfgBindingPath_Release(Paths[Index]);
            Paths[Index] = NULL;
        }
        Next = Enumerator->Next;
    }

    Enumerator->Next = Next;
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
    IEnumNetCfgBindingPath *Interface,
    ULONG Count)
{
    PATH_ENUMERATOR *Enumerator = FromEnumerator(Interface);

    for (; Count != 0 && Enumerator->Next != NULL; Count--)
        Enumerator->Next = Enumerator->Next->Next;
    return Count == 0 ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Reset(
    IEnumNetCfgBindingPath *Interface)
{
    PATH_ENUMERATOR *Enumerator = FromEnumerator(Interface);

    Enumerator->Next = Enumerator->First;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Enumerator_Clone(
    IEnumNetCfgBindingPath *Interface,
    IEnumNetCfgBindingPath **Copy)
{
    return E_NOTIMPL;
}

static IEnumNetCfgBindingPathVtbl EnumeratorFunctions =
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
CreatePathEnumerator(
    _In_ COMPONENT *Component,
    _In_ DWORD Flags,
    _Out_ IEnumNetCfgBindingPath **Enumerator)
{
    PATH_ENUMERATOR *New = CoTaskMemAlloc(sizeof(*New));
    HRESULT hr;

    *Enumerator = NULL;
    if (New == NULL)
        return E_OUTOFMEMORY;

    New->Enumerator.lpVtbl = &EnumeratorFunctions;
    New->References = 1;
    New->Configuration = Component->Configuration;
    New->First = NULL;
    New->End = &New->First;
    INetCfg_AddRef(&New->Configuration->Configuration);

    hr = FindPaths(New, Component, Flags);
    New->Next = New->First;
    if (FAILED(hr))
    {
        IEnumNetCfgBindingPath_Release(&New->Enumerator);
        return hr;
    }
    *Enumerator = &New->Enumerator;
    return S_OK;
}
