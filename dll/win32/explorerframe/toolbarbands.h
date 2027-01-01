/*
 * PROJECT:     LiberNT file explorer frame
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     One band of the internet toolbar and the site it lives in
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* The first identifiers are those of the toolbar's own bands, the others are for the bands of programs */
enum
{
    ToolbarFirstBand = ITBBID_MENUBAND,
    ToolbarFirstExternalBand = 6,
    ToolbarBandLimit = 22
};

class CInternetToolbar;

class CToolbarBand :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IDockingWindowSite,
    public IInputObjectSite,
    public IOleCommandTarget,
    public IServiceProvider
{
    CInternetToolbar *m_Toolbar;
    CComPtr<IDeskBand> m_Band;
    HWND m_Rebar;
    HWND m_Window;
    UINT m_Id;
    CLSID m_Class;
    BOOL m_Wanted;
    BOOL m_Available;
    DESKBANDINFO m_Info;

    HRESULT Insert();
    void Describe(REBARBANDINFOW *Info, PWSTR Title, UINT TitleLength);

public:
    CToolbarBand();

    HRESULT Attach(CInternetToolbar *Toolbar, HWND Rebar, UINT Id, REFCLSID Class, IUnknown *Band);
    void Detach();

    IDeskBand *GetBand() { return m_Band; }
    HWND GetBandWindow() const { return m_Window; }
    REFCLSID GetClass() const { return m_Class; }
    BOOL IsTitleHidden() const { return !m_Info.wszTitle[0]; }
    BOOL IsUndeletable() const { return !!(m_Info.dwModeFlags & DBIMF_UNDELETEABLE); }
    BOOL IsWanted() const { return m_Wanted; }
    BOOL IsAvailable() const { return m_Available; }
    BOOL IsVisible() const { return m_Wanted && m_Available; }
    int GetIndex() const;
    void Refresh();
    void SetVisibility(BOOL Wanted, BOOL Available);
    void Show(BOOL ToolbarShown);
    HRESULT RelayMessage(BOOL Owned, HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result);

    /* IOleWindow */
    STDMETHOD(GetWindow)(HWND *Window) override;
    STDMETHOD(ContextSensitiveHelp)(BOOL EnterMode) override;

    /* IDockingWindowSite */
    STDMETHOD(GetBorderDW)(IUnknown *Object, LPRECT Border) override;
    STDMETHOD(RequestBorderSpaceDW)(IUnknown *Object, LPCBORDERWIDTHS Widths) override;
    STDMETHOD(SetBorderSpaceDW)(IUnknown *Object, LPCBORDERWIDTHS Widths) override;

    /* IInputObjectSite */
    STDMETHOD(OnFocusChangeIS)(IUnknown *Object, BOOL SetFocus) override;

    /* IOleCommandTarget */
    STDMETHOD(QueryStatus)(const GUID *Group, ULONG Count, OLECMD Commands[], OLECMDTEXT *Text) override;
    STDMETHOD(Exec)(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out) override;

    /* IServiceProvider */
    STDMETHOD(QueryService)(REFGUID Service, REFIID Interface, void **Object) override;

    DECLARE_NOT_AGGREGATABLE(CToolbarBand)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CToolbarBand)
        COM_INTERFACE_ENTRY2_IID(IID_IOleWindow, IOleWindow, IDockingWindowSite)
        COM_INTERFACE_ENTRY_IID(IID_IDockingWindowSite, IDockingWindowSite)
        COM_INTERFACE_ENTRY_IID(IID_IInputObjectSite, IInputObjectSite)
        COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
        COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
    END_COM_MAP()
};
