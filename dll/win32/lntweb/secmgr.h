/*
 * PROJECT:     LiberNT Web View
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Host security manager of an HTML document
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#include <ole2.h>
#include <urlmon.h>
#include <mshtml.h>

namespace lntweb
{

static const GUID SafeForScriptingCategory = { 0x7dd95801, 0x9882, 0x11cf, { 0x9f, 0xa9, 0x00, 0xaa, 0x00, 0x6c, 0x42, 0xc4 } };
static const GUID SafeForInitializingCategory = { 0x7dd95802, 0x9882, 0x11cf, { 0x9f, 0xa9, 0x00, 0xaa, 0x00, 0x6c, 0x42, 0xc4 } };
static const GUID ConfirmObjectSafetyPolicy = { 0x10200490, 0xfa38, 0x11d0, { 0xac, 0x0e, 0x00, 0xa0, 0xc9, 0x0f, 0xff, 0xc0 } };

bool ImplementsCategory(REFCLSID Clsid, REFGUID Category);

class HostSecurityManager final : public IInternetHostSecurityManager
{
public:
    explicit HostSecurityManager(IHTMLDocument2 *Document);

    STDMETHODIMP QueryInterface(REFIID Iid, void **Object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP GetSecurityId(BYTE *SecurityId, DWORD *Size, DWORD_PTR Reserved) override;
    STDMETHODIMP ProcessUrlAction(DWORD Action, BYTE *Policy, DWORD PolicySize, BYTE *Context, DWORD ContextSize,
                                  DWORD Flags, DWORD Reserved) override;
    STDMETHODIMP QueryCustomPolicy(REFGUID Key, BYTE **Policy, DWORD *PolicySize, BYTE *Context, DWORD ContextSize,
                                   DWORD Reserved) override;

    void Detach();

private:
    ~HostSecurityManager() = default;

    HRESULT UrlManager(IInternetSecurityManager **Manager, BSTR *Url);

    LONG m_Refs = 1;
    IHTMLDocument2 *m_Document;
};

}
