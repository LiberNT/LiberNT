/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host security manager of an HTML document
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "lntwebp.h"
#include "secmgr.h"

#include <objsafe.h>
#include <activscp.h>
#include <servprov.h>
#include <cassert>
#include <string>

namespace lntweb
{

static const GUID ConfirmObjectSafetyPolicy = { 0x10200490, 0xfa38, 0x11d0, { 0xac, 0x0e, 0x00, 0xa0, 0xc9, 0x0f, 0xff, 0xc0 } };

bool
ImplementsCategory(REFCLSID Clsid, REFGUID Category)
{
    WCHAR Class[40], Catid[40];
    std::wstring Path;
    HKEY Key;

    if (!StringFromGUID2(Clsid, Class, ARRAYSIZE(Class)) || !StringFromGUID2(Category, Catid, ARRAYSIZE(Catid)))
        return false;
    Path = std::wstring(L"CLSID\\") + Class + L"\\Implemented Categories\\" + Catid;
    if (RegOpenKeyExW(HKEY_CLASSES_ROOT, Path.c_str(), 0, KEY_READ, &Key) != ERROR_SUCCESS)
        return false;
    RegCloseKey(Key);
    return true;
}

static DWORD
ConfirmObjectSafety(const CONFIRMSAFETY &Safety)
{
    IActiveScript *Script = nullptr;
    IObjectSafety *Object = nullptr;
    DWORD Supported = 0, Enabled = 0, Options;
    bool Load = (Safety.dwFlags & CONFIRMSAFETYACTION_LOADOBJECT) != 0;
    HRESULT Status;

    assert(Safety.pUnk);
    /* TODO: an object that is a script engine gets no policy of its own */
    if (SUCCEEDED(Safety.pUnk->QueryInterface(IID_IActiveScript, (void **)&Script)) && Script)
        Script->Release();
    if (FAILED(Safety.pUnk->QueryInterface(IID_IObjectSafety, (void **)&Object)) || !Object)
    {
        if (!ImplementsCategory(Safety.clsid, SafeForScriptingCategory))
            return URLPOLICY_DISALLOW;
        if (Load && !ImplementsCategory(Safety.clsid, SafeForInitializingCategory))
            return URLPOLICY_DISALLOW;
        return URLPOLICY_ALLOW;
    }
    Options = INTERFACESAFE_FOR_UNTRUSTED_CALLER;
    if (SUCCEEDED(Object->GetInterfaceSafetyOptions(IID_IDispatchEx, &Supported, &Enabled)))
        Options |= Supported & INTERFACE_USES_SECURITY_MANAGER;
    Status = Object->SetInterfaceSafetyOptions(IID_IDispatchEx, Options, Options);
    if (FAILED(Status))
    {
        Status = Object->SetInterfaceSafetyOptions(IID_IDispatch, INTERFACESAFE_FOR_UNTRUSTED_CALLER,
                                                   INTERFACESAFE_FOR_UNTRUSTED_CALLER);
    }
    if (SUCCEEDED(Status) && Load)
    {
        Status = Object->SetInterfaceSafetyOptions(IID_IDispatch, INTERFACESAFE_FOR_UNTRUSTED_DATA,
                                                   INTERFACESAFE_FOR_UNTRUSTED_DATA);
    }
    Object->Release();
    return SUCCEEDED(Status) ? URLPOLICY_ALLOW : URLPOLICY_DISALLOW;
}

HostSecurityManager::HostSecurityManager(IHTMLDocument2 *Document) : m_Document(Document)
{
    assert(m_Document);
}

STDMETHODIMP
HostSecurityManager::QueryInterface(REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = nullptr;
    if (!IsEqualIID(Iid, IID_IUnknown) && !IsEqualIID(Iid, IID_IInternetHostSecurityManager))
        return E_NOINTERFACE;
    *Object = static_cast<IInternetHostSecurityManager *>(this);
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG)
HostSecurityManager::AddRef()
{
    return InterlockedIncrement(&m_Refs);
}

STDMETHODIMP_(ULONG)
HostSecurityManager::Release()
{
    LONG Refs = InterlockedDecrement(&m_Refs);

    assert(Refs >= 0);
    if (!Refs)
        delete this;
    return Refs;
}

void
HostSecurityManager::Detach()
{
    assert(m_Document);
    m_Document = nullptr;
}

HRESULT
HostSecurityManager::UrlManager(IInternetSecurityManager **Manager, BSTR *Url)
{
    IServiceProvider *Services = nullptr;
    HRESULT Status;

    assert(Manager && Url);
    *Manager = nullptr;
    *Url = nullptr;
    if (!m_Document)
        return E_UNEXPECTED;
    Status = m_Document->get_URL(Url);
    if (FAILED(Status))
        return Status;
    if (!*Url)
        return E_UNEXPECTED;
    if (FAILED(m_Document->QueryInterface(IID_IServiceProvider, (void **)&Services)))
        Services = nullptr;
    Status = CoInternetCreateSecurityManager(Services, Manager, 0);
    if (Services)
        Services->Release();
    if (FAILED(Status))
    {
        SysFreeString(*Url);
        *Url = nullptr;
        *Manager = nullptr;
    }
    return Status;
}

STDMETHODIMP
HostSecurityManager::GetSecurityId(BYTE *SecurityId, DWORD *Size, DWORD_PTR Reserved)
{
    IInternetSecurityManager *Manager;
    HRESULT Status;
    BSTR Url;

    if (!SecurityId || !Size)
        return E_INVALIDARG;
    Status = UrlManager(&Manager, &Url);
    if (FAILED(Status))
        return Status;
    Status = Manager->GetSecurityId(Url, SecurityId, Size, Reserved);
    Manager->Release();
    SysFreeString(Url);
    return Status;
}

STDMETHODIMP
HostSecurityManager::ProcessUrlAction(DWORD Action, BYTE *Policy, DWORD PolicySize, BYTE *Context, DWORD ContextSize,
                                      DWORD Flags, DWORD Reserved)
{
    IInternetSecurityManager *Manager;
    HRESULT Status;
    BSTR Url;

    Status = UrlManager(&Manager, &Url);
    if (FAILED(Status))
        return Status;
    Status = Manager->ProcessUrlAction(Url, Action, Policy, PolicySize, Context, ContextSize, Flags, Reserved);
    Manager->Release();
    SysFreeString(Url);
    return Status;
}

STDMETHODIMP
HostSecurityManager::QueryCustomPolicy(REFGUID Key, BYTE **Policy, DWORD *PolicySize, BYTE *Context,
                                       DWORD ContextSize, DWORD Reserved)
{
    IInternetSecurityManager *Manager;
    HRESULT Status;
    DWORD *Value;
    BSTR Url;

    if (!Policy || !PolicySize)
        return E_INVALIDARG;
    *Policy = nullptr;
    *PolicySize = 0;
    if (IsEqualGUID(Key, ConfirmObjectSafetyPolicy))
    {
        const CONFIRMSAFETY *Safety = reinterpret_cast<const CONFIRMSAFETY *>(Context);

        if (!Safety || ContextSize < sizeof(CONFIRMSAFETY) || !Safety->pUnk)
            return E_INVALIDARG;
        Value = static_cast<DWORD *>(CoTaskMemAlloc(sizeof(DWORD)));
        if (!Value)
            return E_OUTOFMEMORY;
        *Value = ConfirmObjectSafety(*Safety);
        *Policy = reinterpret_cast<BYTE *>(Value);
        *PolicySize = sizeof(DWORD);
        return S_OK;
    }
    Status = UrlManager(&Manager, &Url);
    if (FAILED(Status))
        return Status;
    Status = Manager->QueryCustomPolicy(Url, Key, Policy, PolicySize, Context, ContextSize, Reserved);
    Manager->Release();
    SysFreeString(Url);
    return Status;
}

}
