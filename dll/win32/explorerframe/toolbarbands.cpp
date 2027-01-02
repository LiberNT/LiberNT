/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The bands of the internet toolbar, for the rebar, the band site and the band host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define BAND_TITLE_LENGTH 40

CToolbarBand::CToolbarBand() :
    m_Toolbar(NULL),
    m_Rebar(NULL),
    m_Window(NULL),
    m_Id(0),
    m_Class(CLSID_NULL),
    m_Wanted(TRUE),
    m_Available(TRUE),
    m_Info()
{
}

HRESULT CToolbarBand::Attach(CInternetToolbar *Toolbar, HWND Rebar, UINT Id, REFCLSID Class, IUnknown *Band)
{
    HRESULT hr = Band->QueryInterface(IID_PPV_ARG(IDeskBand, &m_Band));

    if (FAILED(hr))
        return hr;
    m_Toolbar = Toolbar;
    m_Rebar = Rebar;
    m_Id = Id;
    m_Class = Class;

    hr = IUnknown_SetSite(m_Band, static_cast<IDockingWindowSite *>(this));
    if (FAILED(hr))
    {
        /* A band without a site cannot be closed */
        IUnknown_SetSite(m_Band, NULL);
        m_Band.Release();
        m_Toolbar = NULL;
        return hr;
    }
    hr = m_Band->GetWindow(&m_Window);
    if (SUCCEEDED(hr))
        hr = Insert();
    if (FAILED(hr))
        Detach();
    return hr;
}

void CToolbarBand::Detach()
{
    CComPtr<CToolbarBand> Self(this);
    CComPtr<IDeskBand> Band = m_Band;
    int Index = GetIndex();

    if (Index >= 0)
        SendMessageW(m_Rebar, RB_DELETEBAND, Index, 0);
    m_Rebar = NULL;
    if (Band)
    {
        /* The band may ask for services until its site is gone */
        Band->CloseDW(0);
        IUnknown_SetSite(Band, NULL);
    }
    m_Band.Release();
    m_Window = NULL;
    m_Toolbar = NULL;
}

int CToolbarBand::GetIndex() const
{
    return m_Rebar ? (int)SendMessageW(m_Rebar, RB_IDTOINDEX, m_Id, 0) : -1;
}

/* The styles of a band that follow from what it asks for */
static UINT GetBandStyle(DWORD Mode, BOOL Locked, BOOL HideTitle)
{
    static const struct
    {
        DWORD Mode;
        UINT Style;
    } Styles[] =
    {
        { DBIMF_FIXED, RBBS_FIXEDSIZE },
        { DBIMF_FIXEDBMP, RBBS_FIXEDBMP },
        { DBIMF_VARIABLEHEIGHT, RBBS_VARIABLEHEIGHT },
        { DBIMF_USECHEVRON, RBBS_USECHEVRON },
        { DBIMF_BREAK, RBBS_BREAK },
        { DBIMF_TOPALIGN, RBBS_TOPALIGN },
    };
    UINT Style = HideTitle ? RBBS_HIDETITLE : 0;

    for (UINT i = 0; i < _countof(Styles); i++)
    {
        if (Mode & Styles[i].Mode)
            Style |= Styles[i].Style;
    }
    if (Locked || (Mode & DBIMF_NOGRIPPER))
        Style |= RBBS_NOGRIPPER;
    else if ((Mode & DBIMF_ALWAYSGRIPPER) || !(Mode & DBIMF_FIXED))
        Style |= RBBS_GRIPPERALWAYS;
    return Style;
}

/* Fills the information the band gives; the style already holds what the user made of the band */
void CToolbarBand::Describe(REBARBANDINFOW *Info, PWSTR Title, UINT TitleLength)
{
    /* What the band leaves out keeps its last value */
    m_Info.dwMask = DBIM_MINSIZE | DBIM_MAXSIZE | DBIM_INTEGRAL | DBIM_ACTUAL | DBIM_TITLE | DBIM_MODEFLAGS |
                    DBIM_BKCOLOR;
    m_Band->GetBandInfo(m_Id, DBIF_VIEWMODE_NORMAL, &m_Info);
    if (!(m_Info.dwMask & DBIM_TITLE))
        m_Info.wszTitle[0] = UNICODE_NULL;
    m_Info.wszTitle[_countof(m_Info.wszTitle) - 1] = UNICODE_NULL;
    lstrcpynW(Title, m_Info.wszTitle, TitleLength);

    Info->fMask = RBBIM_STYLE | RBBIM_TEXT | RBBIM_CHILD | RBBIM_CHILDSIZE | RBBIM_ID | RBBIM_IDEALSIZE;
    Info->fStyle &= RBBS_BREAK | RBBS_HIDDEN;
    Info->fStyle |= GetBandStyle(m_Info.dwModeFlags, m_Toolbar->IsLocked(), IsTitleHidden());
    if (m_Info.dwModeFlags & DBIMF_BKCOLOR)
    {
        Info->fMask |= RBBIM_COLORS;
        Info->clrFore = CLR_DEFAULT;
        Info->clrBack = m_Info.crBkgnd;
    }
    Info->lpText = Title;
    Info->cch = TitleLength;
    Info->hwndChild = m_Window;
    Info->wID = m_Id;
    Info->cxMinChild = m_Info.ptMinSize.x;
    Info->cyMinChild = m_Info.ptMinSize.y;
    Info->cyMaxChild = m_Info.ptMaxSize.y;
    Info->cyIntegral = m_Info.ptIntegral.y;
    Info->cxIdeal = max(m_Info.ptActual.x, 0);
}

HRESULT CToolbarBand::Insert()
{
    WCHAR Title[BAND_TITLE_LENGTH];
    REBARBANDINFOW Info = { sizeof(Info) };

    Describe(&Info, Title, _countof(Title));
    Info.cyChild = m_Info.ptActual.y;
    return SendMessageW(m_Rebar, RB_INSERTBANDW, -1, (LPARAM)&Info) ? S_OK : E_FAIL;
}

void CToolbarBand::Refresh()
{
    WCHAR Title[BAND_TITLE_LENGTH];
    REBARBANDINFOW Info = { sizeof(Info) };
    int Index = GetIndex();

    if (Index < 0)
        return;
    /* The user's part of the style and the height the band has now stay */
    Info.fMask = RBBIM_STYLE | RBBIM_CHILDSIZE;
    SendMessageW(m_Rebar, RB_GETBANDINFOW, Index, (LPARAM)&Info);
    Describe(&Info, Title, _countof(Title));
    SendMessageW(m_Rebar, RB_SETBANDINFOW, Index, (LPARAM)&Info);
}

void CToolbarBand::SetVisibility(BOOL Wanted, BOOL Available)
{
    m_Wanted = Wanted;
    m_Available = Available;
    SendMessageW(m_Rebar, RB_SHOWBAND, GetIndex(), IsVisible());
}

void CToolbarBand::Show(BOOL ToolbarShown)
{
    m_Band->ShowDW(ToolbarShown && IsVisible());
}

/* S_OK when the band took the message */
HRESULT CToolbarBand::RelayMessage(BOOL Owned, HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result)
{
    CComPtr<IWinEventHandler> Handler;

    if (!m_Band || FAILED(m_Band->QueryInterface(IID_PPV_ARG(IWinEventHandler, &Handler))) ||
        (Owned && Handler->IsWindowOwner(Window) != S_OK))
        return S_FALSE;
    return Handler->OnWinEvent(Window, Message, wParam, lParam, Result);
}

HRESULT STDMETHODCALLTYPE CToolbarBand::GetWindow(HWND *Window)
{
    if (!Window)
        return E_POINTER;
    *Window = m_Rebar;
    return m_Rebar ? S_OK : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CToolbarBand::ContextSensitiveHelp(BOOL EnterMode)
{
    return E_NOTIMPL;
}

/* The rebar gives a band its place, there is no border to share */
HRESULT STDMETHODCALLTYPE CToolbarBand::GetBorderDW(IUnknown *Object, LPRECT Border)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CToolbarBand::RequestBorderSpaceDW(IUnknown *Object, LPCBORDERWIDTHS Widths)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CToolbarBand::SetBorderSpaceDW(IUnknown *Object, LPCBORDERWIDTHS Widths)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CToolbarBand::OnFocusChangeIS(IUnknown *Object, BOOL SetFocus)
{
    return m_Toolbar ? m_Toolbar->OnFocusChangeIS(Object, SetFocus) : E_FAIL;
}

HRESULT STDMETHODCALLTYPE CToolbarBand::QueryStatus(const GUID *Group, ULONG Count, OLECMD Commands[], OLECMDTEXT *Text)
{
    return OLECMDERR_E_UNKNOWNGROUP;
}

HRESULT STDMETHODCALLTYPE CToolbarBand::Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out)
{
    if (!Group || !IsEqualGUID(*Group, CGID_DeskBand))
        return OLECMDERR_E_UNKNOWNGROUP;
    /* TODO: a band cannot ask to be alone in its row or to be maximized */
    if (Command != DBID_BANDINFOCHANGED)
        return OLECMDERR_E_NOTSUPPORTED;
    if (m_Toolbar)
        m_Toolbar->RefreshBands(In && V_VT(In) == VT_I4 ? V_I4(In) : 0);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CToolbarBand::QueryService(REFGUID Service, REFIID Interface, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (IsEqualGUID(Service, SID_SMenuBandParent))
        return QueryInterface(Interface, Object);
    return m_Toolbar ? m_Toolbar->QueryService(Service, Interface, Object) : E_FAIL;
}

HRESULT CInternetToolbar::InsertBand(UINT Id, REFCLSID Class, IUnknown *Band)
{
    CComObject<CToolbarBand> *Object;
    CComPtr<CToolbarBand> Item;
    HRESULT hr;

    if (!m_Rebar)
        return E_FAIL;
    hr = CComObject<CToolbarBand>::CreateInstance(&Object);
    if (FAILED(hr))
        return hr;
    Item = Object;
    hr = Item->Attach(this, m_Rebar, Id, Class, Band);
    if (SUCCEEDED(hr))
        m_Bands[Id] = Item;
    return hr;
}

HRESULT CInternetToolbar::InsertExternalBand(UINT Id, REFCLSID Class)
{
    CComPtr<IUnknown> Band;
    HRESULT hr = CoCreateInstance(Class, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IUnknown, &Band));

    return FAILED(hr) ? hr : InsertBand(Id, Class, Band);
}

/* A band that cannot be made leaves the others in place */
void CInternetToolbar::InsertOwnBands()
{
    CComPtr<IUnknown> Menu, Tools, Address;

    if (SUCCEEDED(CreateMenuBand(&Menu)) && SUCCEEDED(InsertBand(ITBBID_MENUBAND, CLSID_MenuBand, Menu)))
        IUnknown_Exec(Menu, CGID_MenuBand, 3, 1, NULL, NULL);
    /* TODO: the brand band is missing, the rebar gives a band of a fixed size a whole row */
    if (SUCCEEDED(CToolsBand_CreateInstance(IID_PPV_ARG(IUnknown, &Tools))))
        InsertBand(ITBBID_TOOLSBAND, CLSID_NULL, Tools);
    if (SUCCEEDED(CAddressBand_CreateInstance(IID_PPV_ARG(IUnknown, &Address))))
        InsertBand(ITBBID_ADDRESSBAND, CLSID_SH_AddressBand, Address);
}

void CInternetToolbar::DropBand(UINT Id)
{
    CComPtr<CToolbarBand> Band;

    Band.Attach(m_Bands[Id].Detach());
    if (Band)
        Band->Detach();
}

/* Zero stands for all bands */
void CInternetToolbar::RefreshBands(UINT Id)
{
    for (UINT i = ToolbarFirstBand; i < ToolbarBandLimit; i++)
    {
        CComPtr<CToolbarBand> Band = m_Bands[i];

        if (Band && (!Id || Id == i))
            Band->Refresh();
    }
}

UINT CInternetToolbar::FindBand(REFCLSID Class)
{
    for (UINT Id = ToolbarFirstExternalBand; Id < ToolbarBandLimit; Id++)
    {
        if (m_Bands[Id] && IsEqualCLSID(m_Bands[Id]->GetClass(), Class))
            return Id;
    }
    return 0;
}

UINT CInternetToolbar::FindFreeBand()
{
    for (UINT Id = ToolbarFirstExternalBand; Id < ToolbarBandLimit; Id++)
    {
        if (!m_Bands[Id])
            return Id;
    }
    return 0;
}

void CInternetToolbar::SetBandVisibility(UINT Id, BOOL Wanted, BOOL Available)
{
    CComPtr<CToolbarBand> Band = m_Bands[Id];

    if (!Band || (Band->IsWanted() == Wanted && Band->IsAvailable() == Available))
        return;
    Band->SetVisibility(Wanted, Available);
    Band->Show(m_Shown);
    UpdateBorder();
    SetDirty();
}

void CInternetToolbar::ToggleBand(UINT Id)
{
    if (m_Bands[Id])
        SetBandVisibility(Id, !m_Bands[Id]->IsWanted(), m_Bands[Id]->IsAvailable());
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::AddBand(IUnknown *Band)
{
    CLSID Class = CLSID_NULL;
    UINT Id = FindFreeBand();
    HRESULT hr;

    if (!Band || !Id)
        return E_INVALIDARG;
    IUnknown_GetClassID(Band, &Class);
    hr = InsertBand(Id, Class, Band);
    if (FAILED(hr))
        return hr;
    m_Bands[Id]->Show(m_Shown);
    SetDirty();
    return MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_NULL, Id);
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::EnumBands(UINT Index, DWORD *Id)
{
    REBARBANDINFOW Info = { sizeof(Info) };

    if (Index == ~0U)
        return m_Rebar ? (HRESULT)::SendMessageW(m_Rebar, RB_GETBANDCOUNT, 0, 0) : 0;
    if (!Id)
        return E_POINTER;
    Info.fMask = RBBIM_ID;
    if (!m_Rebar || !::SendMessageW(m_Rebar, RB_GETBANDINFOW, Index, (LPARAM)&Info))
        return E_FAIL;
    *Id = Info.wID;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::QueryBand(DWORD Id, IDeskBand **Band, DWORD *State, LPWSTR Name, int NameLength)
{
    REBARBANDINFOW Info = { sizeof(Info) };
    CToolbarBand *Item = Id < ToolbarBandLimit ? m_Bands[Id].p : NULL;

    if (Band)
        *Band = NULL;
    if (!Item)
        return E_FAIL;

    if (Band)
    {
        *Band = Item->GetBand();
        (*Band)->AddRef();
    }
    if (State)
    {
        *State = (Item->IsVisible() ? BSSF_VISIBLE : 0) | (Item->IsTitleHidden() ? BSSF_NOTITLE : 0) |
                 (Item->IsUndeletable() ? BSSF_UNDELETEABLE : 0);
    }
    if (Name && NameLength > 0)
    {
        Name[0] = UNICODE_NULL;
        Info.fMask = RBBIM_TEXT;
        Info.lpText = Name;
        Info.cch = NameLength;
        ::SendMessageW(m_Rebar, RB_GETBANDINFOW, Item->GetIndex(), (LPARAM)&Info);
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetBandState(DWORD Id, DWORD Mask, DWORD State)
{
    /* TODO: only the toolbar's own commands change the state of a band */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::RemoveBand(DWORD Id)
{
    if (Id >= ToolbarBandLimit || !m_Bands[Id])
        return E_FAIL;
    DropBand(Id);
    UpdateBorder();
    SetDirty();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetBandObject(DWORD Id, REFIID Interface, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (Id >= ToolbarBandLimit || !m_Bands[Id])
        return E_FAIL;
    /* TODO: there is no data object that carries a band to another band site */
    return m_Bands[Id]->GetBand()->QueryInterface(Interface, Object);
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetBandSiteInfo(const BANDSITEINFO *Info)
{
    /* TODO: the state and the style of the whole band site are fixed */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::GetBandSiteInfo(BANDSITEINFO *Info)
{
    /* TODO: the state and the style of the whole band site are not told */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::CreateBand(REFCLSID Class, BOOL Available, BOOL Visible, REFIID Interface, void **Object)
{
    UINT Id = FindBand(Class);
    BOOL Created = !Id;
    HRESULT hr;

    if (Object)
        *Object = NULL;
    if (Created)
    {
        Id = FindFreeBand();
        if (!Id)
            return E_INVALIDARG;
        hr = CreateWindows();
        if (SUCCEEDED(hr))
            hr = InsertExternalBand(Id, Class);
        if (FAILED(hr))
            return hr;
        m_Bands[Id]->SetVisibility(Visible, Available);
        m_Bands[Id]->Show(m_Shown);
        UpdateBorder();
        SetDirty();
    }
    if (!Object)
        return S_OK;

    hr = m_Bands[Id]->GetBand()->QueryInterface(Interface, Object);
    if (FAILED(hr) && Created)
        RemoveBand((DWORD)Id);
    return hr;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::SetBandAvailability(REFCLSID Class, BOOL Available)
{
    UINT Id = FindBand(Class);

    if (!Id)
        return E_INVALIDARG;
    SetBandVisibility(Id, m_Bands[Id]->IsWanted(), Available);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CInternetToolbar::DestroyBand(REFCLSID Class)
{
    UINT Id = FindBand(Class);

    return Id ? RemoveBand((DWORD)Id) : S_OK;
}
