/*
 * PROJECT:     LiberNT Shell
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Modal shell menu popup (TrackShellMenu)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "menus.h"
#include "menuband.h"
#include <shellutils.h>
#include <wine/debug.h>
#include <shdeprecated.h>
#include "CTrackShellMenu.h"

WINE_DEFAULT_DEBUG_CHANNEL(shell);

CTrackShellMenu::CTrackShellMenu()
    : m_bTracking(FALSE)
{
}

CTrackShellMenu::~CTrackShellMenu()
{
}

HRESULT CTrackShellMenu::FinalConstruct()
{
    return MakePart<CShellMenuBand>(&m_pMenu);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::Initialize(IShellMenuCallback *psmc, UINT uId, UINT uIdAncestor, DWORD dwFlags)
{
    return m_pMenu->Initialize(psmc, uId, uIdAncestor, dwFlags);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::GetMenuInfo(IShellMenuCallback **ppsmc, UINT *puId, UINT *puIdAncestor, DWORD *pdwFlags)
{
    return m_pMenu->GetMenuInfo(ppsmc, puId, puIdAncestor, pdwFlags);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetShellFolder(IShellFolder *psf, LPCITEMIDLIST pidlFolder, HKEY hKey, DWORD dwFlags)
{
    return m_pMenu->SetShellFolder(psf, pidlFolder, hKey, dwFlags);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::GetShellFolder(DWORD *pdwFlags, LPITEMIDLIST *ppidl, REFIID riid, void **ppv)
{
    return m_pMenu->GetShellFolder(pdwFlags, ppidl, riid, ppv);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetMenu(HMENU hmenu, HWND hwnd, DWORD dwFlags)
{
    return m_pMenu->SetMenu(hmenu, hwnd, dwFlags);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::GetMenu(HMENU *phmenu, HWND *phwnd, DWORD *pdwFlags)
{
    return m_pMenu->GetMenu(phmenu, phwnd, pdwFlags);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::InvalidateItem(LPSMDATA psmd, DWORD dwFlags)
{
    return m_pMenu->InvalidateItem(psmd, dwFlags);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::GetState(LPSMDATA psmd)
{
    return m_pMenu->GetState(psmd);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetMenuToolbar(IUnknown *punk, DWORD dwFlags)
{
    return m_pMenu->SetMenuToolbar(punk, dwFlags);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::GetSubMenu()
{
    CComPtr<IShellMenu2> pShellMenu2;
    HRESULT hr = m_pMenu->QueryInterface(IID_PPV_ARG(IShellMenu2, &pShellMenu2));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    return pShellMenu2->GetSubMenu();
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetToolbar()
{
    CComPtr<IShellMenu2> pShellMenu2;
    HRESULT hr = m_pMenu->QueryInterface(IID_PPV_ARG(IShellMenu2, &pShellMenu2));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    return pShellMenu2->SetToolbar();
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetMinWidth()
{
    CComPtr<IShellMenu2> pShellMenu2;
    HRESULT hr = m_pMenu->QueryInterface(IID_PPV_ARG(IShellMenu2, &pShellMenu2));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    return pShellMenu2->SetMinWidth();
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetNoBorder()
{
    CComPtr<IShellMenu2> pShellMenu2;
    HRESULT hr = m_pMenu->QueryInterface(IID_PPV_ARG(IShellMenu2, &pShellMenu2));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    return pShellMenu2->SetNoBorder();
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetTheme()
{
    CComPtr<IShellMenu2> pShellMenu2;
    HRESULT hr = m_pMenu->QueryInterface(IID_PPV_ARG(IShellMenu2, &pShellMenu2));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    return pShellMenu2->SetTheme();
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetObscured(HWND hwndTB, IUnknown *punkBand, DWORD dwSMSetFlags)
{
    FIXME("(%p, %p, 0x%lx)\n", hwndTB, punkBand, dwSMSetFlags);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::Popup(HWND hwnd, POINTL *ppt, RECTL *prcExclude, MP_POPUPFLAGS dwFlags)
{
    if (!ppt)
        return E_INVALIDARG;
    if (m_bTracking)
        return E_UNEXPECTED;

    CComPtr<ITrackShellMenu> pSelf(this);
    CComPtr<IMenuPopup> pWindow;
    HRESULT hr = PutMenuIntoWindow(m_pMenu, &pWindow);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    hr = TrackUntilClosed(pWindow, hwnd, ppt, prcExclude, dwFlags);
    IUnknown_SetSite(pWindow, NULL);
    return hr;
}

/* The band gets every message first, because it has the keys while the menu is open */
HRESULT CTrackShellMenu::TrackUntilClosed(IMenuPopup *pWindow, HWND hwndOwner, POINTL *ppt, RECTL *prcExclude, MP_POPUPFLAGS dwFlags)
{
    CComPtr<IMenuBand> pKeys;
    HWND hwndMenu = NULL;
    HRESULT hr = m_pMenu->QueryInterface(IID_PPV_ARG(IMenuBand, &pKeys));
    if (SUCCEEDED(hr))
        hr = pWindow->GetWindow(&hwndMenu);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    if (hwndOwner)
        SetWindowLongPtrW(hwndMenu, GWLP_HWNDPARENT, (LONG_PTR)hwndOwner);
    hr = pWindow->Popup(ppt, prcExclude, dwFlags);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    m_bTracking = TRUE;
    while (::IsWindowVisible(hwndMenu))
    {
        MSG msg;
        LRESULT lResult = 0;
        BOOL bRet = GetMessageW(&msg, NULL, 0, 0);
        if (bRet == 0)
            PostQuitMessage((int)msg.wParam);
        if (bRet <= 0)
            break;
        if (pKeys->IsMenuMessage(&msg) == S_OK || pKeys->TranslateMenuMessage(&msg, &lResult) == S_OK)
            continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    m_bTracking = FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::SetSite(IUnknown *pUnkSite)
{
    m_pSite = pUnkSite;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::GetSite(REFIID riid, void **ppvSite)
{
    if (!ppvSite)
        return E_POINTER;
    *ppvSite = NULL;
    if (!m_pSite)
        return E_FAIL;
    return m_pSite->QueryInterface(riid, ppvSite);
}

HRESULT STDMETHODCALLTYPE CTrackShellMenu::QueryService(REFGUID guidService, REFIID riid, void **ppvObject)
{
    return IUnknown_QueryService(m_pSite, guidService, riid, ppvObject);
}
