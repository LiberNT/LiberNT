/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A class of network components: finds, lists and installs its members
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* An INF file has no room for a longer identifier */
#define MAX_COMPONENT_ID 200

typedef struct
{
    INetCfgClass Class;
    INetCfgClassSetup Setup;
    LONG References;
    GUID ClassGuid;
    CONFIGURATION *Configuration;
} COMPONENT_CLASS;

static
COMPONENT_CLASS *
FromClass(
    _In_ INetCfgClass *Interface)
{
    return CONTAINING_RECORD(Interface, COMPONENT_CLASS, Class);
}

static
COMPONENT_CLASS *
FromSetup(
    _In_ INetCfgClassSetup *Interface)
{
    return CONTAINING_RECORD(Interface, COMPONENT_CLASS, Setup);
}

/* A component of another software class is there as well, a second installation would double it */
static
COMPONENT *
FindSoftware(
    _In_ const CONFIGURATION *Configuration,
    _In_ PCWSTR ComponentId)
{
    COMPONENT *Component = FindComponent(Configuration, &GUID_DEVCLASS_NETTRANS, ComponentId);

    if (Component == NULL)
        Component = FindComponent(Configuration, &GUID_DEVCLASS_NETSERVICE, ComponentId);
    return Component != NULL ? Component : FindComponent(Configuration, &GUID_DEVCLASS_NETCLIENT, ComponentId);
}

static
HRESULT
ReturnComponent(
    _In_ COMPONENT *Found,
    _Out_opt_ INetCfgComponent **Component)
{
    if (Component != NULL)
    {
        *Component = &Found->Component;
        INetCfgComponent_AddRef(*Component);
    }
    return S_OK;
}

static
HRESULT
CheckChange(
    _In_ const COMPONENT_CLASS *Class)
{
    if (!Class->Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;
    return Class->Configuration->LockHolder != NULL ? S_OK : NETCFG_E_NO_WRITE_LOCK;
}

/* On whose behalf a component comes or goes. Only an adapter needs nobody */
static
HRESULT
CheckOwner(
    _In_ const COMPONENT_CLASS *Class,
    _In_opt_ const OBO_TOKEN *Owner)
{
    if (Owner == NULL)
        return IsAdapterClass(&Class->ClassGuid) ? S_OK : E_POINTER;

    switch (Owner->Type)
    {
        case OBO_USER:
            return S_OK;

        case OBO_COMPONENT:
            if (Owner->pncc == NULL)
                return E_POINTER;
            if (FromInterface(Class->Configuration, Owner->pncc) == NULL)
                return HRESULT_FROM_WIN32(ERROR_INVALID_HANDLE);
            return S_OK;

        case OBO_SOFTWARE:
            if (Owner->pszwManufacturer == NULL || Owner->pszwProduct == NULL || Owner->pszwDisplayName == NULL)
                return E_POINTER;
            if (!*Owner->pszwManufacturer || !*Owner->pszwProduct || !*Owner->pszwDisplayName)
                return E_INVALIDARG;
            return S_OK;

        default:
            return E_INVALIDARG;
    }
}

/* Errors of the setup functions have a facility of their own. An identifier that no INF file has is one of them */
static
HRESULT
ResultOfInstallation(
    _In_ DWORD Error)
{
    const DWORD SetupError = APPLICATION_ERROR_MASK | ERROR_SEVERITY_ERROR;

    if (Error == ERROR_NO_MORE_FILES)
        return SPAPI_E_NO_DRIVER_SELECTED;
    if ((Error & SetupError) == SetupError)
        return MAKE_HRESULT(SEVERITY_ERROR, FACILITY_SETUPAPI, HRESULT_CODE(Error));
    return Error != ERROR_SUCCESS ? HRESULT_FROM_WIN32(Error) : E_FAIL;
}

static
HRESULT
STDMETHODCALLTYPE
Class_QueryInterface(
    INetCfgClass *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    COMPONENT_CLASS *Class = FromClass(Interface);

    if (Object == NULL)
        return E_POINTER;

    /* TODO: INetCfgClassSetup2 with UpdateNonEnumeratedComponent */
    if (IsEqualIID(InterfaceId, &IID_IUnknown) || IsEqualIID(InterfaceId, &IID_INetCfgClass))
    {
        *Object = &Class->Class;
    }
    else if (IsEqualIID(InterfaceId, &IID_INetCfgClassSetup))
    {
        *Object = &Class->Setup;
    }
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }

    INetCfgClass_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Class_AddRef(
    INetCfgClass *Interface)
{
    return InterlockedIncrement(&FromClass(Interface)->References);
}

static
ULONG
STDMETHODCALLTYPE
Class_Release(
    INetCfgClass *Interface)
{
    COMPONENT_CLASS *Class = FromClass(Interface);
    ULONG References = InterlockedDecrement(&Class->References);

    if (References == 0)
    {
        INetCfg_Release(&Class->Configuration->Configuration);
        CoTaskMemFree(Class);
    }
    return References;
}

static
HRESULT
STDMETHODCALLTYPE
Class_FindComponent(
    INetCfgClass *Interface,
    LPCWSTR ComponentId,
    INetCfgComponent **Component)
{
    COMPONENT_CLASS *Class = FromClass(Interface);
    COMPONENT *Found;

    if (ComponentId == NULL)
        return E_POINTER;

    if (Component != NULL)
        *Component = NULL;
    if (!Class->Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    Found = FindComponent(Class->Configuration, &Class->ClassGuid, ComponentId);
    return Found != NULL ? ReturnComponent(Found, Component) : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Class_EnumComponents(
    INetCfgClass *Interface,
    IEnumNetCfgComponent **Enumerator)
{
    COMPONENT_CLASS *Class = FromClass(Interface);

    if (Enumerator == NULL)
        return E_POINTER;

    *Enumerator = NULL;
    if (!Class->Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    return CreateComponentEnumerator(Class->Configuration, &Class->ClassGuid, Enumerator);
}

static
HRESULT
STDMETHODCALLTYPE
Setup_QueryInterface(
    INetCfgClassSetup *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    return INetCfgClass_QueryInterface(&FromSetup(Interface)->Class, InterfaceId, Object);
}

static
ULONG
STDMETHODCALLTYPE
Setup_AddRef(
    INetCfgClassSetup *Interface)
{
    return INetCfgClass_AddRef(&FromSetup(Interface)->Class);
}

static
ULONG
STDMETHODCALLTYPE
Setup_Release(
    INetCfgClassSetup *Interface)
{
    return INetCfgClass_Release(&FromSetup(Interface)->Class);
}

static
HRESULT
STDMETHODCALLTYPE
Setup_SelectAndInstall(
    INetCfgClassSetup *Interface,
    HWND Parent,
    OBO_TOKEN *Owner,
    INetCfgComponent **Component)
{
    const COMPONENT_CLASS *Class = FromSetup(Interface);
    HRESULT hr = CheckOwner(Class, Owner);

    if (FAILED(hr))
        return hr;
    if (Component != NULL)
        *Component = NULL;
    hr = CheckChange(Class);
    if (FAILED(hr))
        return hr;

    /* TODO: The dialog that lets the user select a component */
    return E_NOTIMPL;
}

static
HRESULT
STDMETHODCALLTYPE
Setup_Install(
    INetCfgClassSetup *Interface,
    LPCWSTR ComponentId,
    OBO_TOKEN *Owner,
    DWORD SetupFlags,
    DWORD UpgradeFromBuild,
    LPCWSTR AnswerFile,
    LPCWSTR AnswerSections,
    INetCfgComponent **Component)
{
    const COMPONENT_CLASS *Class = FromSetup(Interface);
    COMPONENT *Found;
    HRESULT hr;

    if (ComponentId == NULL)
        return E_POINTER;
    if (Owner == NULL && !IsAdapterClass(&Class->ClassGuid))
        return E_POINTER;
    if (*ComponentId == UNICODE_NULL || (AnswerFile == NULL) != (AnswerSections == NULL) ||
        wcslen(ComponentId) >= MAX_COMPONENT_ID)
    {
        return E_INVALIDARG;
    }
    hr = CheckOwner(Class, Owner);
    if (FAILED(hr))
        return hr;
    if (Component != NULL)
        *Component = NULL;
    hr = CheckChange(Class);
    if (FAILED(hr))
        return hr;

    /* TODO: An adapter needs a device */
    if (IsAdapterClass(&Class->ClassGuid))
        return E_NOTIMPL;

    /* TODO: The owner is not recorded, and the setup flags and the answer file are not passed on */
    Found = FindSoftware(Class->Configuration, ComponentId);
    if (Found == NULL)
    {
        if (!InstallNetworkComponent(ComponentId))
            return ResultOfInstallation(GetLastError());
        hr = ReadComponents(Class->Configuration);
        if (FAILED(hr))
            return hr;
        Found = FindSoftware(Class->Configuration, ComponentId);
        if (Found == NULL)
            return E_UNEXPECTED;
    }
    return ReturnComponent(Found, Component);
}

static
HRESULT
STDMETHODCALLTYPE
Setup_DeInstall(
    INetCfgClassSetup *Interface,
    INetCfgComponent *Component,
    OBO_TOKEN *Owner,
    LPWSTR *References)
{
    const COMPONENT_CLASS *Class = FromSetup(Interface);
    const COMPONENT *Removed;
    HRESULT hr;

    if (Component == NULL)
        return E_POINTER;
    hr = CheckOwner(Class, Owner);
    if (FAILED(hr))
        return hr;
    if (References != NULL)
        *References = NULL;
    hr = CheckChange(Class);
    if (FAILED(hr))
        return hr;

    Removed = FromInterface(Class->Configuration, Component);
    if (Removed == NULL)
        return E_INVALIDARG;
    hr = CheckComponent(Removed);
    if (FAILED(hr))
        return hr;

    /* TODO: The removal of an adapter, and the names of the owners that still need the component */
    if (IsAdapterClass(&Removed->ClassGuid))
        return E_NOTIMPL;
    if (!RemoveNetworkComponent(Removed))
        return ResultOfInstallation(GetLastError());
    return ReadComponents(Class->Configuration);
}

static INetCfgClassVtbl ClassFunctions =
{
    Class_QueryInterface,
    Class_AddRef,
    Class_Release,
    Class_FindComponent,
    Class_EnumComponents
};

static INetCfgClassSetupVtbl SetupFunctions =
{
    Setup_QueryInterface,
    Setup_AddRef,
    Setup_Release,
    Setup_SelectAndInstall,
    Setup_Install,
    Setup_DeInstall
};

HRESULT
WINAPI
INetCfgClass_Constructor(
    IUnknown *Outer,
    REFIID InterfaceId,
    LPVOID *Object,
    const GUID *ClassGuid,
    INetCfg *Interface)
{
    CONFIGURATION *Configuration = CONTAINING_RECORD(Interface, CONFIGURATION, Configuration);
    COMPONENT_CLASS *Class;
    HRESULT hr;

    if (ClassGuid == NULL || Object == NULL)
        return E_POINTER;

    *Object = NULL;
    if (!IsComponentClass(ClassGuid))
        return E_INVALIDARG;
    if (!Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    Class = CoTaskMemAlloc(sizeof(*Class));
    if (Class == NULL)
        return E_OUTOFMEMORY;

    Class->Class.lpVtbl = &ClassFunctions;
    Class->Setup.lpVtbl = &SetupFunctions;
    Class->References = 1;
    Class->ClassGuid = *ClassGuid;
    Class->Configuration = Configuration;
    INetCfg_AddRef(Interface);

    hr = INetCfgClass_QueryInterface(&Class->Class, InterfaceId, Object);
    INetCfgClass_Release(&Class->Class);
    return hr;
}
