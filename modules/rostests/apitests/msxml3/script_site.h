/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Site that gives a document its page address and script policy
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <servprov.h>
#include <urlmon.h>

static PCWSTR SiteAddress = L"http://site.example/page.htm";
static BOOL AllowScripts;

static HRESULT SiteQuery(REFIID Iid, void **Object);

static HRESULT WINAPI
Provider_QueryInterface(IServiceProvider *This, REFIID Iid, void **Object)
{
    return SiteQuery(Iid, Object);
}

static ULONG WINAPI
Provider_AddRef(IServiceProvider *This)
{
    return 2;
}

static ULONG WINAPI
Provider_Release(IServiceProvider *This)
{
    return 1;
}

static HRESULT WINAPI
Provider_QueryService(IServiceProvider *This, REFGUID Service, REFIID Iid, void **Object)
{
    if (IsEqualGUID(Iid, &IID_IInternetHostSecurityManager))
        return SiteQuery(Iid, Object);
    *Object = NULL;
    return E_NOINTERFACE;
}

static IServiceProviderVtbl ProviderVtbl =
{
    Provider_QueryInterface, Provider_AddRef, Provider_Release, Provider_QueryService
};
static IServiceProvider SiteProvider = { &ProviderVtbl };

static HRESULT WINAPI
Client_QueryInterface(IOleClientSite *This, REFIID Iid, void **Object)
{
    return SiteQuery(Iid, Object);
}

static ULONG WINAPI
Client_AddRef(IOleClientSite *This)
{
    return 2;
}

static ULONG WINAPI
Client_Release(IOleClientSite *This)
{
    return 1;
}

static HRESULT WINAPI
Client_SaveObject(IOleClientSite *This)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Client_GetMoniker(IOleClientSite *This, DWORD Assign, DWORD Which, IMoniker **Moniker)
{
    return CreateURLMoniker(NULL, SiteAddress, Moniker);
}

static HRESULT WINAPI
Client_GetContainer(IOleClientSite *This, IOleContainer **Container)
{
    *Container = NULL;
    return E_NOINTERFACE;
}

static HRESULT WINAPI
Client_ShowObject(IOleClientSite *This)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Client_OnShowWindow(IOleClientSite *This, BOOL Show)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
Client_RequestNewObjectLayout(IOleClientSite *This)
{
    return E_NOTIMPL;
}

static IOleClientSiteVtbl ClientVtbl =
{
    Client_QueryInterface, Client_AddRef, Client_Release, Client_SaveObject, Client_GetMoniker,
    Client_GetContainer, Client_ShowObject, Client_OnShowWindow, Client_RequestNewObjectLayout
};
static IOleClientSite SiteClient = { &ClientVtbl };

static HRESULT WINAPI
Manager_QueryInterface(IInternetHostSecurityManager *This, REFIID Iid, void **Object)
{
    return SiteQuery(Iid, Object);
}

static ULONG WINAPI
Manager_AddRef(IInternetHostSecurityManager *This)
{
    return 2;
}

static ULONG WINAPI
Manager_Release(IInternetHostSecurityManager *This)
{
    return 1;
}

static HRESULT WINAPI
Manager_GetSecurityId(IInternetHostSecurityManager *This, BYTE *Id, DWORD *Size, DWORD_PTR Reserved)
{
    IInternetSecurityManager *Manager;
    HRESULT hr = CoInternetCreateSecurityManager(NULL, &Manager, 0);

    if (FAILED(hr))
        return hr;
    hr = IInternetSecurityManager_GetSecurityId(Manager, SiteAddress, Id, Size, Reserved);
    IInternetSecurityManager_Release(Manager);
    return hr;
}

static HRESULT WINAPI
Manager_ProcessUrlAction(IInternetHostSecurityManager *This, DWORD Action, BYTE *Policy, DWORD Size,
                         BYTE *Context, DWORD ContextSize, DWORD Flags, DWORD Reserved)
{
    BOOL Allow = AllowScripts && Action >= URLACTION_SCRIPT_MIN && Action <= URLACTION_SCRIPT_MAX;

    if (Size >= sizeof(DWORD))
        *(DWORD *)Policy = Allow ? URLPOLICY_ALLOW : URLPOLICY_DISALLOW;
    return Allow ? S_OK : S_FALSE;
}

static HRESULT WINAPI
Manager_QueryCustomPolicy(IInternetHostSecurityManager *This, REFGUID Key, BYTE **Policy, DWORD *Size,
                          BYTE *Context, DWORD ContextSize, DWORD Reserved)
{
    *Policy = CoTaskMemAlloc(sizeof(DWORD));
    if (!*Policy)
        return E_OUTOFMEMORY;
    *Size = sizeof(DWORD);
    *(DWORD *)*Policy = URLPOLICY_DISALLOW;
    return S_OK;
}

static IInternetHostSecurityManagerVtbl ManagerVtbl =
{
    Manager_QueryInterface, Manager_AddRef, Manager_Release, Manager_GetSecurityId,
    Manager_ProcessUrlAction, Manager_QueryCustomPolicy
};
static IInternetHostSecurityManager SiteManager = { &ManagerVtbl };

static HRESULT
SiteQuery(REFIID Iid, void **Object)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IServiceProvider))
        *Object = &SiteProvider;
    else if (IsEqualGUID(Iid, &IID_IOleClientSite))
        *Object = &SiteClient;
    else if (IsEqualGUID(Iid, &IID_IInternetHostSecurityManager))
        *Object = &SiteManager;
    else
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    return S_OK;
}
