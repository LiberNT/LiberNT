/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window between a menu and the bar around it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "menus.h"
#include <windowsx.h>
#include "menupopup.h"
#include "menusite.h"

static const WCHAR SiteClass[] = L"MenuSite";

CMenuBandSite::CMenuBandSite() : m_Window(NULL)
{
}

CMenuBandSite::~CMenuBandSite()
{
    if (!m_Window)
        return;
    SetWindowLongPtrW(m_Window, 0, 0);
    DestroyWindow(m_Window);
}

/* THE WINDOW *****************************************************************/

LRESULT CALLBACK CMenuBandSite::WindowProcedure(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam)
{
    if (Message == WM_NCCREATE)
    {
        const CREATESTRUCTW *Creation = reinterpret_cast<const CREATESTRUCTW *>(lParam);

        static_cast<CMenuBandSite *>(Creation->lpCreateParams)->m_Window = Window;
        SetWindowLongPtrW(Window, 0, reinterpret_cast<LONG_PTR>(Creation->lpCreateParams));
        return DefWindowProcW(Window, Message, wParam, lParam);
    }

    CMenuBandSite *Site = reinterpret_cast<CMenuBandSite *>(GetWindowLongPtrW(Window, 0));

    if (!Site)
        return DefWindowProcW(Window, Message, wParam, lParam);
    if (Message == WM_NCDESTROY)
    {
        Site->m_Window = NULL;
        SetWindowLongPtrW(Window, 0, 0);
        return DefWindowProcW(Window, Message, wParam, lParam);
    }
    return Site->OnMessage(Message, wParam, lParam);
}

void CMenuBandSite::OpenWindow(HWND Parent)
{
    const HINSTANCE Module = _AtlBaseModule.GetModuleInstance();
    WNDCLASSEXW Class = { sizeof(Class) };

    if (!GetClassInfoExW(Module, SiteClass, &Class))
    {
        Class.cbSize = sizeof(Class);
        Class.lpfnWndProc = WindowProcedure;
        Class.cbWndExtra = sizeof(LONG_PTR);
        Class.hInstance = Module;
        Class.hCursor = LoadCursorW(NULL, IDC_ARROW);
        Class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_MENU + 1);
        Class.lpszClassName = SiteClass;
        RegisterClassExW(&Class);
    }
    CreateWindowExW(0, SiteClass, NULL, WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, Parent, NULL, Module, this);
}

LRESULT CMenuBandSite::OnMessage(UINT Message, WPARAM wParam, LPARAM lParam)
{
    CComPtr<IBandSite> Self = this;
    CComPtr<IMenuPopup> Place = m_Band.Place;
    RECT Room;

    switch (Message)
    {
        case WM_COMMAND:
            return ToBand(reinterpret_cast<HWND>(lParam), Message, wParam, lParam, 0);

        case WM_NOTIFY:
            return ToBand(reinterpret_cast<const NMHDR *>(lParam)->hwndFrom, Message, wParam, lParam, 0);

        case WM_ERASEBKGND:
            return ToBand(m_Window, Message, wParam, lParam, TRUE);

        case WM_SIZE:
            SetRect(&Room, 0, 0, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (Place)
                Place->OnPosRectChangeDB(&Room);
            return ToBand(m_Window, Message, wParam, lParam, TRUE);
    }
    return DefWindowProcW(m_Window, Message, wParam, lParam);
}

/* The band answers for its own windows, and for the whole site if it says that it owns that as well */
LRESULT CMenuBandSite::ToBand(HWND Source, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT Default)
{
    CComPtr<IWinEventHandler> Events = m_Band.Events;
    LRESULT Answer = Default;

    if (!Source || !Events || Events->IsWindowOwner(Source) != S_OK)
        return Default;
    Events->OnWinEvent(Source, Message, wParam, lParam, &Answer);
    return Answer;
}

STDMETHODIMP CMenuBandSite::GetWindow(HWND *Window)
{
    *Window = m_Window;
    return S_OK;
}

STDMETHODIMP CMenuBandSite::IsWindowOwner(HWND Window)
{
    if (Window != m_Window && m_Band.Events)
        return m_Band.Events->IsWindowOwner(Window);
    return Window == m_Window ? S_OK : S_FALSE;
}

STDMETHODIMP CMenuBandSite::OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    CComPtr<IWinEventHandler> Events = m_Band.Events;

    if (Events)
        return Events->OnWinEvent(Window, Message, wParam, lParam, Result);
    return S_OK;
}

/* THE BAND *******************************************************************/

CMenuBandSite::BAND::BAND(IUnknown *Band)
{
    if (!Band || FAILED(Band->QueryInterface(IID_PPV_ARGS(&Object))))
        return;
    Band->QueryInterface(IID_PPV_ARGS(&Place));
    Band->QueryInterface(IID_IWinEventHandler, reinterpret_cast<void **>(&Events));
    Band->QueryInterface(IID_PPV_ARGS(&Input));
    Band->QueryInterface(IID_PPV_ARGS(&Content));
}

/* The last band hears that it is out when the next one is already in. What the two answer changes nothing */
void CMenuBandSite::TakeBand(const BAND &Next)
{
    const BAND Last = m_Band;

    if (Next.Object.p == Last.Object.p)
        return;
    m_Band = Next;
    if (Last.Object.p)
        IUnknown_SetSite(Last.Object.p, NULL);
    if (Next.Object.p)
        IUnknown_SetSite(Next.Object.p, static_cast<IBandSite *>(this));
}

/* The band that is there already can come as another one of its interfaces */
STDMETHODIMP CMenuBandSite::AddBand(IUnknown *Band)
{
    TakeBand(BAND(Band));
    return S_OK;
}

STDMETHODIMP CMenuBandSite::EnumBands(UINT Index, DWORD *Number)
{
    if (!Index)
        *Number = 0;
    return Index ? E_FAIL : S_OK;
}

STDMETHODIMP CMenuBandSite::GetBandObject(DWORD Number, REFIID Interface, void **Object)
{
    *Object = NULL;
    return Number || !m_Band.Object ? E_NOINTERFACE : m_Band.Object->QueryInterface(Interface, Object);
}

STDMETHODIMP CMenuBandSite::QueryBand(DWORD Number, IDeskBand **Band, DWORD *State, LPWSTR Name, int NameSize)
{
    const HRESULT Result = GetBandObject(Number, IID_PPV_ARGS(Band));

    if (Number || !m_Band.Object)
        return Result;
    *State = BSSF_VISIBLE;
    if (NameSize > 0)
        *Name = UNICODE_NULL;
    return Result;
}

STDMETHODIMP CMenuBandSite::GetSize(DWORD Which, LPRECT Size)
{
    DESKBANDINFO Wanted = {};
    const POINTL &Largest = Wanted.ptMaxSize;

    if (!Which && m_Band.Content)
    {
        m_Band.Content->GetBandInfo(0, DBIF_VIEWMODE_NORMAL, &Wanted);
        SetRect(Size, Size->left, Size->top, Largest.x, Largest.y);
    }
    return S_OK;
}

STDMETHODIMP CMenuBandSite::UIActivateDBC(DWORD State)
{
    CComPtr<IDeskBand> Content = m_Band.Content;

    if (Content)
        return Content->ShowDW(State != DBC_HIDE);
    return S_OK;
}

STDMETHODIMP CMenuBandSite::UIActivateIO(BOOL Activate, LPMSG Message)
{
    const BAND Band = m_Band;

    if (!Band.Object.p)
        return E_FAIL;
    return Band.Input.p ? Band.Input.p->UIActivateIO(Activate, Message) : E_NOINTERFACE;
}

/* THE BAR ********************************************************************/

/* Without a bar the window goes as well. The answer tells whether there is one */
STDMETHODIMP CMenuBandSite::SetDeskBarSite(IUnknown *Bar)
{
    CComPtr<IBandSite> Self = this;
    HWND Parent = NULL;

    m_Bar.Release();
    if (!Bar)
    {
        if (m_Band.Content)
            m_Band.Content->CloseDW(0);
        TakeBand(BAND());
        if (m_Window)
            DestroyWindow(m_Window);
        return E_FAIL;
    }

    IUnknown_GetWindow(Bar, &Parent);
    if (Parent)
    {
        if (!m_Window)
            OpenWindow(Parent);
        m_Bar = Bar;
    }
    return m_Window ? S_OK : E_FAIL;
}

STDMETHODIMP CMenuBandSite::QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *Text)
{
    CComPtr<IOleCommandTarget> Target;
    HRESULT Result = E_FAIL;

    if (m_Bar)
        Result = m_Bar->QueryInterface(IID_PPV_ARGS(&Target));
    return FAILED(Result) ? Result : Target->QueryStatus(Group, Count, Commands, Text);
}

STDMETHODIMP CMenuBandSite::Exec(const GUID *Group, DWORD, DWORD, VARIANT *, VARIANT *)
{
    return Group && IsEqualGUID(*Group, CGID_Explorer) ? OLECMDERR_E_NOTSUPPORTED : OLECMDERR_E_UNKNOWNGROUP;
}

/* Questions about the menus further in go to the band, all others to the bar */
STDMETHODIMP CMenuBandSite::QueryService(REFGUID Service, REFIID Interface, void **Object)
{
    const BOOL Below = IsServiceBelow(Service);
    IUnknown *Next = Below ? m_Band.Object.p : m_Bar.p;

    if (Next)
        return IUnknown_QueryService(Next, Service, Interface, Object);
    *Object = NULL;
    return Below ? E_FAIL : E_NOTIMPL;
}

/* The site has to have its window before the menu comes, a menu that is there earlier stays empty */
HRESULT PutMenuIntoWindow(IUnknown *Menu, IMenuPopup **Window)
{
    CComPtr<IMenuPopup> Popup;
    CComPtr<IBandSite> Inside;
    HRESULT hr = MakePart<CMenuPopupBar>(&Popup);

    if (SUCCEEDED(hr))
        hr = MakePart<CMenuBandSite>(&Inside);
    if (SUCCEEDED(hr))
        hr = Popup->SetClient(Inside);
    if (SUCCEEDED(hr))
        hr = Inside->AddBand(Menu);
    if (FAILED(hr) && Popup)
        IUnknown_SetSite(Popup, NULL);
    *Window = SUCCEEDED(hr) ? Popup.Detach() : NULL;
    return hr;
}
