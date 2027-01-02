/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window between a menu and the bar around it
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

/* Holds one band at most. Its number is 0 */
class CMenuBandSite :
    public CComCoClass<CMenuBandSite, &CLSID_MenuBandSite>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IDeskBarClient,
    public IBandSite,
    public IServiceProvider,
    public IWinEventHandler,
    public IInputObjectSite,
    public IInputObject,
    public IOleCommandTarget
{
public:
    CMenuBandSite();
    virtual ~CMenuBandSite();

    DECLARE_REGISTRY_RESOURCEID(IDR_SHELL_MENU_SITE)
    DECLARE_NOT_AGGREGATABLE(CMenuBandSite)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CMenuBandSite)
        COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
        COM_INTERFACE_ENTRY_IID(IID_IWinEventHandler, IWinEventHandler)
        COM_INTERFACE_ENTRY_IID(IID_IInputObject, IInputObject)
        COM_INTERFACE_ENTRY_IID(IID_IInputObjectSite, IInputObjectSite)
        COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
        COM_INTERFACE_ENTRY_IID(IID_IDeskBarClient, IDeskBarClient)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IDeskBarClient)
        COM_INTERFACE_ENTRY_IID(IID_IBandSite, IBandSite)
    END_COM_MAP()

    /* IBandSite */
    STDMETHODIMP AddBand(IUnknown *Band) override;
    STDMETHODIMP EnumBands(UINT Index, DWORD *Number) override;
    STDMETHODIMP QueryBand(DWORD Number, IDeskBand **Band, DWORD *State, LPWSTR Name, int NameSize) override;
    STDMETHODIMP SetBandState(DWORD, DWORD, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP RemoveBand(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetBandObject(DWORD Number, REFIID Interface, void **Object) override;
    STDMETHODIMP SetBandSiteInfo(const BANDSITEINFO *) override { return E_NOTIMPL; }
    STDMETHODIMP GetBandSiteInfo(BANDSITEINFO *) override { return E_NOTIMPL; }

    /* IOleWindow and IDeskBarClient */
    STDMETHODIMP GetWindow(HWND *Window) override;
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP SetDeskBarSite(IUnknown *Bar) override;
    STDMETHODIMP SetModeDBC(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP UIActivateDBC(DWORD State) override;
    STDMETHODIMP GetSize(DWORD Which, LPRECT Size) override;

    /* IOleCommandTarget */
    STDMETHODIMP QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *Text) override;
    STDMETHODIMP Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out) override;

    /* IInputObject and IInputObjectSite */
    STDMETHODIMP UIActivateIO(BOOL Activate, LPMSG Message) override;
    STDMETHODIMP HasFocusIO() override { return S_FALSE; }
    STDMETHODIMP TranslateAcceleratorIO(LPMSG) override { return S_FALSE; }
    STDMETHODIMP OnFocusChangeIS(IUnknown *, BOOL) override { return S_OK; }

    /* IWinEventHandler */
    STDMETHODIMP OnWinEvent(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result) override;
    STDMETHODIMP IsWindowOwner(HWND Window) override;

    /* IServiceProvider */
    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Object) override;

private:
    static LRESULT CALLBACK WindowProcedure(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam);

    /* A band and the parts of it that the site talks to. All but the first can be missing */
    struct BAND
    {
        BAND() {}
        explicit BAND(IUnknown *Band);

        CComPtr<IUnknown> Object;
        CComPtr<IMenuPopup> Place;
        CComPtr<IWinEventHandler> Events;
        CComPtr<IInputObject> Input;
        CComPtr<IDeskBand> Content;
    };

    void OpenWindow(HWND Parent);
    void TakeBand(const BAND &Next);
    LRESULT OnMessage(UINT Message, WPARAM wParam, LPARAM lParam);
    LRESULT ToBand(HWND Source, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT Default);

    BAND m_Band;
    HWND m_Window;
    CComPtr<IUnknown> m_Bar;
};
