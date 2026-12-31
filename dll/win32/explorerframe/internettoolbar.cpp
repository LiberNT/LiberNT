/*
 * ReactOS Explorer
 *
 * Copyright 2009 Andrew Hill <ash77 at domain reactos.org>
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 * Copyright 2026 LiberNT
 */

#include "precomp.h"

#define TOOLBAR_WINDOW_ID 0xA005

CInternetToolbar::CInternetToolbar() :
    m_EventCookie(0),
    m_CommandGroup(),
    m_Rebar(NULL),
    m_Shown(FALSE),
    m_Locked(SHRegGetBoolUSValueW(L"Software\\Microsoft\\Internet Explorer\\Toolbar", L"Locked", FALSE, TRUE)),
    m_Dirty(FALSE),
    m_Loading(FALSE),
    m_Arranging(FALSE),
    m_Sizing(FALSE),
    m_SizingStart(0),
    m_SizingHeight(0)
{
    SetDefaultState();
}

void CInternetToolbar::FinalRelease()
{
    /* The bands and the host still use the toolbar while it closes */
    InternalAddRef();
    CloseDW(0);
    SetSite(NULL);
    m_BandProxy.Release();
}

void CInternetToolbar::ConnectEvents()
{
    CComPtr<IBrowserService> Browser;
    CComObject<CInternetToolbarEventSink> *Sink;

    if (FAILED(IUnknown_QueryService(m_Site, SID_SShellBrowser, IID_PPV_ARG(IBrowserService, &Browser))) ||
        FAILED(CComObject<CInternetToolbarEventSink>::CreateInstance(&Sink)))
        return;
    m_EventSink = Sink;
    m_EventSink->SetToolbar(this);
    if (SUCCEEDED(AtlAdvise(Browser, static_cast<IDispatch *>(m_EventSink), DIID_DWebBrowserEvents, &m_EventCookie)))
        m_EventSource = Browser;
    else
        m_EventSink.Release();
}

void CInternetToolbar::DisconnectEvents()
{
    if (m_EventSource)
        AtlUnadvise(m_EventSource, DIID_DWebBrowserEvents, m_EventCookie);
    if (m_EventSink)
        m_EventSink->SetToolbar(NULL);
    m_EventSource.Release();
    m_EventSink.Release();
    m_EventCookie = 0;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetSite(IUnknown *Site)
{
    DisconnectEvents();
    if (!Site)
        CloseDW(0);
    m_Site = Site;
    if (m_BandProxy)
        m_BandProxy->SetSite(Site);
    if (Site)
        ConnectEvents();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetSite(REFIID Interface, void **Site)
{
    if (!Site)
        return E_POINTER;
    *Site = NULL;
    return E_NOTIMPL;
}

HRESULT CInternetToolbar::CreateBandProxy()
{
    CComPtr<IUnknown> Provider;
    CComPtr<IBandProxy> Proxy;
    HRESULT hr;

    if (m_BandProxy || SUCCEEDED(IUnknown_QueryService(m_Site, SID_IBandProxy, IID_PPV_ARG(IBandProxy, &m_BandProxy))))
        return S_OK;

    hr = CBandProxy_CreateInstance(IID_PPV_ARG(IUnknown, &Provider));
    if (SUCCEEDED(hr))
        hr = IUnknown_QueryService(Provider, SID_IBandProxy, IID_PPV_ARG(IBandProxy, &Proxy));
    if (SUCCEEDED(hr))
        hr = Proxy->SetSite(m_Site);
    if (SUCCEEDED(hr))
        m_BandProxy = Proxy;
    return hr;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::QueryService(REFGUID Service, REFIID Interface, void **Object)
{
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = NULL;

    if (IsEqualGUID(Service, SID_IBandProxy))
    {
        hr = CreateBandProxy();
        return FAILED(hr) ? hr : IUnknown_QueryService(m_BandProxy, SID_IBandProxy, Interface, Object);
    }
    /* These two are services of the toolbar, its QueryInterface does not know them */
    if (IsEqualGUID(Service, IID_IBandSite) && IsEqualIID(Interface, IID_IBandSite))
    {
        *Object = static_cast<IBandSite *>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualGUID(Service, SID_IExplorerToolbar) && IsEqualIID(Interface, IID_IExplorerToolbar))
    {
        *Object = static_cast<IExplorerToolbar *>(this);
        AddRef();
        return S_OK;
    }
    if (IsEqualGUID(Service, IID_IBandSite) || IsEqualGUID(Service, SID_IExplorerToolbar))
        return QueryInterface(Interface, Object);
    return m_Site ? IUnknown_QueryService(m_Site, Service, Interface, Object) : E_FAIL;
}

HRESULT CInternetToolbar::CreateWindows()
{
    HWND Parent = NULL;
    HWND Container;

    if (m_hWnd || !m_Site || FAILED(IUnknown_GetWindow(m_Site, &Parent)) || !Parent)
        return S_OK;

    Container = SHCreateWorkerWindowW(NULL, Parent, 0, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                                      (HMENU)TOOLBAR_WINDOW_ID, 0);
    if (!Container)
        return E_OUTOFMEMORY;
    if (!SubclassWindow(Container))
    {
        ::DestroyWindow(Container);
        return E_OUTOFMEMORY;
    }
    m_Rebar = CreateWindowExW(WS_EX_TOOLWINDOW, REBARCLASSNAMEW, NULL,
                              WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | RBS_DBLCLKTOGGLE |
                              RBS_REGISTERDROP | RBS_VARHEIGHT | CCS_NODIVIDER | CCS_NOPARENTALIGN,
                              0, 0, 100, 36, m_hWnd, NULL, _AtlBaseModule.GetModuleInstance(), NULL);
    if (!m_Rebar)
    {
        DestroyWindow();
        return E_OUTOFMEMORY;
    }

    m_Loading = TRUE;
    InsertOwnBands();
    RestoreBands();
    m_Loading = FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetWindow(HWND *Window)
{
    if (!Window)
        return E_POINTER;
    *Window = m_hWnd;
    return m_hWnd ? S_OK : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::ContextSensitiveHelp(BOOL EnterMode)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::ShowDW(BOOL Show)
{
    HRESULT hr = CreateWindows();

    if (!m_hWnd)
        return hr;
    m_Shown = Show;
    for (UINT Id = ToolbarFirstBand; Id < ToolbarBandLimit; Id++)
    {
        if (m_Bands[Id])
            m_Bands[Id]->Show(Show);
    }
    UpdateBorder();
    ShowWindow(Show ? SW_SHOW : SW_HIDE);
    return hr;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::CloseDW(DWORD Reserved)
{
    if (!m_hWnd)
        return S_OK;

    /* What the user sees now is what the next windows start with, the bands that go change nothing of it */
    DescribeBands(&m_Saved);
    StopSizing();
    m_Loading = TRUE;
    for (UINT Id = ToolbarFirstBand; Id < ToolbarBandLimit; Id++)
        DropBand(Id);
    if (m_MenuCallback)
        m_MenuCallback->Close();
    m_Loading = FALSE;
    m_Shown = FALSE;
    m_Rebar = NULL;
    DestroyWindow();
    return S_OK;
}

/* Puts the windows at the top of the border and returns the height they take */
LONG CInternetToolbar::Arrange(const RECT &Border)
{
    LONG Width = Border.right - Border.left;
    LONG Height;

    /* The rebar breaks its rows for the new width and takes the height they need */
    m_Arranging = TRUE;
    ::SetWindowPos(m_Rebar, NULL, 0, 0, Width, GetRebarHeight(), SWP_NOZORDER | SWP_NOACTIVATE);
    Height = GetRebarHeight() + (m_Locked ? 0 : SizeStripHeight);
    SetWindowPos(NULL, Border.left, Border.top, Width, Height, SWP_NOZORDER | SWP_NOACTIVATE);
    m_Arranging = FALSE;
    return Height;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::ResizeBorderDW(LPCRECT Border, IUnknown *Site, BOOL Reserved)
{
    CComPtr<IDockingWindowSite> DockingSite;
    BORDERWIDTHS Needed = {};
    RECT Available = {};

    if (!m_hWnd || !m_Site || FAILED(m_Site->QueryInterface(IID_PPV_ARG(IDockingWindowSite, &DockingSite))))
        return S_OK;

    if (m_Shown)
    {
        if (Border)
            Available = *Border;
        else if (FAILED(DockingSite->GetBorderDW(static_cast<IDockingWindow *>(this), &Available)))
            return S_OK;
        Needed.top = Arrange(Available);
    }
    DockingSite->RequestBorderSpaceDW(static_cast<IDockingWindow *>(this), &Needed);
    DockingSite->SetBorderSpaceDW(static_cast<IDockingWindow *>(this), &Needed);
    ::InvalidateRect(m_Rebar, NULL, TRUE);
    InvalidateRect(NULL, TRUE);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::UIActivateIO(BOOL Activate, LPMSG Message)
{
    /* TODO: the toolbar does not take the focus with the keyboard */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::HasFocusIO()
{
    for (UINT Id = ToolbarFirstBand; Id < ToolbarBandLimit; Id++)
    {
        if (m_Bands[Id] && IUnknown_HasFocusIO(m_Bands[Id]->GetBand()) == S_OK)
            return S_OK;
    }
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::TranslateAcceleratorIO(LPMSG Message)
{
    for (UINT Id = ToolbarFirstBand; Id < ToolbarBandLimit; Id++)
    {
        if (m_Bands[Id] && IUnknown_TranslateAcceleratorIO(m_Bands[Id]->GetBand(), Message) == S_OK)
            return S_OK;
    }
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::OnFocusChangeIS(IUnknown *Object, BOOL SetFocus)
{
    return IUnknown_OnFocusChangeIS(m_Site, static_cast<IInputObject *>(this), SetFocus);
}

/* A band that owns the window hears of the message */
HRESULT STDMETHODCALLTYPE CInternetToolbar::OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    LRESULT Unused;

    if (!Result)
        Result = &Unused;
    *Result = 0;
    for (UINT Id = ToolbarFirstBand; Id < ToolbarBandLimit; Id++)
    {
        CComPtr<CToolbarBand> Band = m_Bands[Id];

        if (Band && Band->RelayMessage(TRUE, Window, Message, wParam, lParam, Result) == S_OK)
            return S_OK;
    }
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::IsWindowOwner(HWND Window)
{
    return Window && (Window == m_hWnd || ::IsChild(m_hWnd, Window)) ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetClient(IUnknown **Client)
{
    if (!Client)
        return E_POINTER;
    *Client = static_cast<IBandSite *>(this);
    AddRef();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetClient(IUnknown *Client)
{
    /* The toolbar is its own client, only taking it away means something */
    return Client ? E_NOTIMPL : CloseDW(0);
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::OnPosRectChangeDB(RECT *Rect)
{
    UpdateBorder();
    return S_OK;
}
