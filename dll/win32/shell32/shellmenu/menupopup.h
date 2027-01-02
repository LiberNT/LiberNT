/*
 * PROJECT:     LiberNT shell
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The window in which a menu pops up
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#pragma once

class CMenuPopupBar :
    public CComCoClass<CMenuPopupBar, &CLSID_MenuDeskBar>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IMenuPopup,
    public IObjectWithSite,
    public IServiceProvider,
    public IOleCommandTarget,
    public IInputObject,
    public IInputObjectSite,
    public IInitializeObject,
    public IBanneredBar
{
public:
    CMenuPopupBar();
    virtual ~CMenuPopupBar();

    DECLARE_REGISTRY_RESOURCEID(IDR_SHELL_MENU_POPUP)
    DECLARE_NOT_AGGREGATABLE(CMenuPopupBar)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CMenuPopupBar)
        COM_INTERFACE_ENTRY_IID(IID_IMenuPopup, IMenuPopup)
        COM_INTERFACE_ENTRY_IID(IID_IDeskBar, IMenuPopup)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IMenuPopup)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
        COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
        COM_INTERFACE_ENTRY_IID(IID_IInputObject, IInputObject)
        COM_INTERFACE_ENTRY_IID(IID_IInputObjectSite, IInputObjectSite)
        COM_INTERFACE_ENTRY_IID(IID_IInitializeObject, IInitializeObject)
        COM_INTERFACE_ENTRY_IID(IID_IBanneredBar, IBanneredBar)
    END_COM_MAP()

    /* IOleWindow, IDeskBar and IMenuPopup */
    STDMETHODIMP GetWindow(HWND *Window) override;
    STDMETHODIMP ContextSensitiveHelp(BOOL) override { return E_NOTIMPL; }
    STDMETHODIMP SetClient(IUnknown *Client) override;
    STDMETHODIMP GetClient(IUnknown **Client) override;
    STDMETHODIMP OnPosRectChangeDB(RECT *) override { return S_OK; }
    STDMETHODIMP Popup(POINTL *Point, RECTL *Exclude, MP_POPUPFLAGS Flags) override;
    STDMETHODIMP OnSelect(DWORD Type) override;
    STDMETHODIMP SetSubMenu(IMenuPopup *Child, BOOL Set) override;

    /* IObjectWithSite */
    STDMETHODIMP SetSite(IUnknown *Site) override;
    STDMETHODIMP GetSite(REFIID Interface, void **Site) override;

    /* IServiceProvider */
    STDMETHODIMP QueryService(REFGUID Service, REFIID Interface, void **Object) override;

    /* IOleCommandTarget */
    STDMETHODIMP QueryStatus(const GUID *Group, ULONG Count, OLECMD *Commands, OLECMDTEXT *Text) override;
    STDMETHODIMP Exec(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out) override;

    /* IInputObject and IInputObjectSite */
    STDMETHODIMP UIActivateIO(BOOL Activate, LPMSG Message) override;
    STDMETHODIMP HasFocusIO() override;
    STDMETHODIMP TranslateAcceleratorIO(LPMSG Message) override;
    STDMETHODIMP OnFocusChangeIS(IUnknown *, BOOL) override { return S_OK; }

    /* IInitializeObject */
    STDMETHODIMP Initialize() override { return S_OK; }

    /* IBanneredBar */
    STDMETHODIMP SetIconSize(DWORD Size) override;
    STDMETHODIMP GetIconSize(DWORD *Size) override;
    STDMETHODIMP SetBitmap(HBITMAP Bitmap) override;
    STDMETHODIMP GetBitmap(HBITMAP *Bitmap) override;

private:
    /* On which side of the excluded area the menu is. The numbers are what a submenu gets to hear */
    enum Side
    {
        SideLeft = 0,
        SideTop = 1,
        SideRight = 2,
        SideBottom = 3
    };

    enum Frame
    {
        FrameRaised,
        FrameThin,
        FrameFlat
    };

    /* What the window shows, and the parts of it that the bar talks to. All but the first can be missing */
    struct CLIENT
    {
        CComPtr<IUnknown> Object;
        CComPtr<IDeskBarClient> Bar;
        CComPtr<IInputObject> Input;
        CComPtr<IWinEventHandler> Events;
    };

    HWND m_Window;
    CLIENT m_Inside;

    /* The menu that opened from this one, and the one that this one opened from. The site is what that one is in, or the program */
    BOOL m_IsOpen;
    CComPtr<IMenuPopup> m_Child;
    CComPtr<IMenuPopup> m_Parent;
    CComPtr<IUnknown> m_Around;

    BOOL m_IsThin;
    BOOL m_IsFlat;
    BOOL m_Frameless;
    HBITMAP m_Picture;
    DWORD m_Icons;

    /* The place that was asked for last; a call that leaves something out means the same as before */
    LONG m_Side;
    BOOL m_AlignRight;
    BOOL m_HasArea;
    POINTL m_Point;
    RECTL m_Area;

    static LRESULT CALLBACK WindowProcedure(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam);
    LRESULT OnMessage(UINT Message, WPARAM wParam, LPARAM lParam);
    BOOL AskClient(HWND Target, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result);
    void OpenWindow();
    void ReleaseClient();
    HWND ClientWindow();
    HRESULT TellBand(DWORD Command, DWORD Option);

    Frame GetFrame() const { return m_IsFlat ? FrameFlat : m_IsThin ? FrameThin : FrameRaised; }
    void UpdateFrame();
    void PaintFrame();
    void PaintBanner(HDC Target);
    SIZE BannerSize();
    void ArrangeClient();

    void TakePlace(const POINTL *Point, const RECTL *Area, DWORD Flags);
    LONG SideOfParent();
    RECT FindPlace(SIZE Size);
    void PlaceBeside(const RECT &Screen, LONG Border, SIZE Size, RECT *Place);
    void PlaceAboveOrBelow(const RECT &Screen, LONG Border, SIZE Size, RECT *Place);
    void ShowAt(const RECT &Place, DWORD Flags);
    void Close();
    void OnFocusLost(HWND Next);
    HRESULT NoInput() const { return m_Inside.Object.p ? E_NOINTERFACE : E_FAIL; }
};
