/*
 * PROJECT:     LiberNT network configuration
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The configuration object with its write lock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

/* TODO: Calls from several threads at a time are not kept apart */

static
CONFIGURATION *
FromConfiguration(
    _In_ INetCfg *Interface)
{
    return CONTAINING_RECORD(Interface, CONFIGURATION, Configuration);
}

static
CONFIGURATION *
FromLock(
    _In_ INetCfgLock *Interface)
{
    return CONTAINING_RECORD(Interface, CONFIGURATION, Lock);
}

static
CONFIGURATION *
FromReconfiguration(
    _In_ INetCfgPnpReconfigCallback *Interface)
{
    return CONTAINING_RECORD(Interface, CONFIGURATION, Reconfiguration);
}

static
HRESULT
STDMETHODCALLTYPE
Configuration_QueryInterface(
    INetCfg *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);

    if (Object == NULL)
        return E_POINTER;

    if (IsEqualIID(InterfaceId, &IID_IUnknown) || IsEqualIID(InterfaceId, &IID_INetCfg))
    {
        *Object = &Configuration->Configuration;
    }
    else if (IsEqualIID(InterfaceId, &IID_INetCfgLock))
    {
        *Object = &Configuration->Lock;
    }
    else if (IsEqualIID(InterfaceId, &IID_INetCfgPnpReconfigCallback))
    {
        *Object = &Configuration->Reconfiguration;
    }
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }

    INetCfg_AddRef(Interface);
    return S_OK;
}

static
ULONG
STDMETHODCALLTYPE
Configuration_AddRef(
    INetCfg *Interface)
{
    return InterlockedIncrement(&FromConfiguration(Interface)->References);
}

static
ULONG
STDMETHODCALLTYPE
Configuration_Release(
    INetCfg *Interface)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);
    ULONG References = InterlockedDecrement(&Configuration->References);

    if (References == 0)
    {
        /* A notify object may still take and give back a reference while it goes away */
        Configuration->References = 1;
        FreeComponents(Configuration);
        CoTaskMemFree(Configuration->LockHolder);
        CoTaskMemFree(Configuration);
    }
    return References;
}

static
HRESULT
STDMETHODCALLTYPE
Configuration_Initialize(
    INetCfg *Interface,
    PVOID Reserved)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);
    HRESULT hr;

    if (Configuration->Initialized)
        return NETCFG_E_ALREADY_INITIALIZED;

    hr = ReadComponents(Configuration);
    Configuration->Initialized = SUCCEEDED(hr);
    return hr;
}

static
HRESULT
STDMETHODCALLTYPE
Configuration_Uninitialize(
    INetCfg *Interface)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);
    COMPONENT *Component;

    if (!Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    Configuration->Initialized = FALSE;
    for (Component = Configuration->Components; Component != NULL; Component = Component->Next)
        ReleaseNotifyObject(Component);
    return S_OK;
}

static
HRESULT
ApplyComponent(
    _In_ CONFIGURATION *Configuration,
    _In_ COMPONENT *Component)
{
    HRESULT hr = INetCfgComponentControl_ApplyRegistryChanges(Component->Control);

    if (FAILED(hr))
        return hr;
    return INetCfgComponentControl_ApplyPnpChanges(Component->Control, &Configuration->Reconfiguration);
}

/* Goes on after a component that fails, and tells of the first one */
static
HRESULT
STDMETHODCALLTYPE
Configuration_Apply(
    INetCfg *Interface)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);
    HRESULT Result = S_OK, hr;
    COMPONENT *Component;

    if (!Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    for (Component = Configuration->Components; Component != NULL; Component = Component->Next)
    {
        if (!Component->bChanged || Component->Control == NULL)
            continue;

        hr = ApplyComponent(Configuration, Component);
        Component->bChanged = FAILED(hr);
        if (FAILED(hr) ? SUCCEEDED(Result) : (hr == NETCFG_S_REBOOT && Result == S_OK))
            Result = hr;
    }
    return Result;
}

static
HRESULT
STDMETHODCALLTYPE
Configuration_Cancel(
    INetCfg *Interface)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);
    COMPONENT *Component;

    if (!Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    for (Component = Configuration->Components; Component != NULL; Component = Component->Next)
    {
        if (Component->bChanged && Component->Control != NULL)
            INetCfgComponentControl_CancelChanges(Component->Control);
        Component->bChanged = FALSE;
    }
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Configuration_EnumComponents(
    INetCfg *Interface,
    const GUID *ClassGuid,
    IEnumNetCfgComponent **Enumerator)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);

    if (Enumerator == NULL)
        return E_POINTER;
    if (!Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    *Enumerator = NULL;
    if (ClassGuid != NULL && !IsComponentClass(ClassGuid))
        return E_INVALIDARG;
    return CreateComponentEnumerator(Configuration, ClassGuid, Enumerator);
}

static
HRESULT
STDMETHODCALLTYPE
Configuration_FindComponent(
    INetCfg *Interface,
    LPCWSTR ComponentId,
    INetCfgComponent **Component)
{
    CONFIGURATION *Configuration = FromConfiguration(Interface);
    COMPONENT *Found;

    if (ComponentId == NULL)
        return E_POINTER;
    if (!Configuration->Initialized)
        return NETCFG_E_NOT_INITIALIZED;

    Found = FindComponent(Configuration, NULL, ComponentId);
    if (Component != NULL)
    {
        *Component = Found != NULL ? &Found->Component : NULL;
        if (Found != NULL)
            INetCfgComponent_AddRef(*Component);
    }
    return Found != NULL ? S_OK : S_FALSE;
}

static
HRESULT
STDMETHODCALLTYPE
Configuration_QueryNetCfgClass(
    INetCfg *Interface,
    const GUID *ClassGuid,
    REFIID InterfaceId,
    PVOID *Object)
{
    return INetCfgClass_Constructor(NULL, InterfaceId, Object, ClassGuid, Interface);
}

static
HRESULT
STDMETHODCALLTYPE
Lock_QueryInterface(
    INetCfgLock *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    return INetCfg_QueryInterface(&FromLock(Interface)->Configuration, InterfaceId, Object);
}

static
ULONG
STDMETHODCALLTYPE
Lock_AddRef(
    INetCfgLock *Interface)
{
    return INetCfg_AddRef(&FromLock(Interface)->Configuration);
}

static
ULONG
STDMETHODCALLTYPE
Lock_Release(
    INetCfgLock *Interface)
{
    return INetCfg_Release(&FromLock(Interface)->Configuration);
}

/* The lock is a state of this configuration. Nobody else can hold it, so there is nothing to wait for */
static
HRESULT
STDMETHODCALLTYPE
Lock_AcquireWriteLock(
    INetCfgLock *Interface,
    DWORD Timeout,
    LPCWSTR Description,
    LPWSTR *OtherHolder)
{
    CONFIGURATION *Configuration = FromLock(Interface);
    LPWSTR Holder;
    HRESULT hr;

    if (Description == NULL)
        return E_POINTER;
    if (Configuration->Initialized)
        return NETCFG_E_ALREADY_INITIALIZED;

    hr = CopyText(Description, &Holder);
    if (FAILED(hr))
        return hr;

    CoTaskMemFree(Configuration->LockHolder);
    Configuration->LockHolder = Holder;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Lock_ReleaseWriteLock(
    INetCfgLock *Interface)
{
    CONFIGURATION *Configuration = FromLock(Interface);

    CoTaskMemFree(Configuration->LockHolder);
    Configuration->LockHolder = NULL;
    return S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Lock_IsWriteLocked(
    INetCfgLock *Interface,
    LPWSTR *Holder)
{
    const CONFIGURATION *Configuration = FromLock(Interface);

    if (Holder != NULL)
        *Holder = NULL;
    if (Configuration->LockHolder == NULL)
        return S_FALSE;
    return Holder != NULL ? CopyText(Configuration->LockHolder, Holder) : S_OK;
}

static
HRESULT
STDMETHODCALLTYPE
Reconfiguration_QueryInterface(
    INetCfgPnpReconfigCallback *Interface,
    REFIID InterfaceId,
    PVOID *Object)
{
    return INetCfg_QueryInterface(&FromReconfiguration(Interface)->Configuration, InterfaceId, Object);
}

static
ULONG
STDMETHODCALLTYPE
Reconfiguration_AddRef(
    INetCfgPnpReconfigCallback *Interface)
{
    return INetCfg_AddRef(&FromReconfiguration(Interface)->Configuration);
}

static
ULONG
STDMETHODCALLTYPE
Reconfiguration_Release(
    INetCfgPnpReconfigCallback *Interface)
{
    return INetCfg_Release(&FromReconfiguration(Interface)->Configuration);
}

static
HRESULT
STDMETHODCALLTYPE
Reconfiguration_SendPnpReconfig(
    INetCfgPnpReconfigCallback *Interface,
    NCPNP_RECONFIG_LAYER Layer,
    LPCWSTR Upper,
    LPCWSTR Lower,
    PVOID Data,
    DWORD Size)
{
    if (Layer != NCRL_NDIS && Layer != NCRL_TDI)
        return E_INVALIDARG;
    if (Upper == NULL || Lower == NULL)
        return E_POINTER;

    /* TODO: The driver is not told that its configuration has changed */
    return E_NOTIMPL;
}

static INetCfgVtbl ConfigurationFunctions =
{
    Configuration_QueryInterface,
    Configuration_AddRef,
    Configuration_Release,
    Configuration_Initialize,
    Configuration_Uninitialize,
    Configuration_Apply,
    Configuration_Cancel,
    Configuration_EnumComponents,
    Configuration_FindComponent,
    Configuration_QueryNetCfgClass
};

static INetCfgLockVtbl LockFunctions =
{
    Lock_QueryInterface,
    Lock_AddRef,
    Lock_Release,
    Lock_AcquireWriteLock,
    Lock_ReleaseWriteLock,
    Lock_IsWriteLocked
};

static INetCfgPnpReconfigCallbackVtbl ReconfigurationFunctions =
{
    Reconfiguration_QueryInterface,
    Reconfiguration_AddRef,
    Reconfiguration_Release,
    Reconfiguration_SendPnpReconfig
};

HRESULT
WINAPI
INetCfg_Constructor(
    IUnknown *Outer,
    REFIID InterfaceId,
    LPVOID *Object)
{
    CONFIGURATION *Configuration;
    HRESULT hr;

    if (Object == NULL)
        return E_POINTER;

    *Object = NULL;
    Configuration = CoTaskMemAlloc(sizeof(*Configuration));
    if (Configuration == NULL)
        return E_OUTOFMEMORY;

    ZeroMemory(Configuration, sizeof(*Configuration));
    Configuration->Configuration.lpVtbl = &ConfigurationFunctions;
    Configuration->Lock.lpVtbl = &LockFunctions;
    Configuration->Reconfiguration.lpVtbl = &ReconfigurationFunctions;
    Configuration->References = 1;

    hr = INetCfg_QueryInterface(&Configuration->Configuration, InterfaceId, Object);
    INetCfg_Release(&Configuration->Configuration);
    return hr;
}
