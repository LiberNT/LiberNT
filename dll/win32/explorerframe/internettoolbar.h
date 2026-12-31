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

#pragma once

#include "toolbarbands.h"
#include "toolbarfavorites.h"

/* The commands of the buttons */
static const int gSearchCommandID = 1003;
static const int gFoldersCommandID = 1004;
static const int gMoveToCommandID = FCIDM_SHVIEW_MOVETO;
static const int gCopyToCommandID = FCIDM_SHVIEW_COPYTO;
static const int gDeleteCommandID = FCIDM_SHVIEW_DELETE;
static const int gUndoCommandID = FCIDM_SHVIEW_UNDO;
static const int gViewsCommandID = FCIDM_SHVIEW_AUTOARRANGE;
static const int gStopCommandID = 1010;
static const int gHomeCommandID = 1012;
static const int gFavoritesCommandID = 1015;
static const int gHistoryCommandID = 1016;
static const int gFullScreenCommandID = 1017;
static const int gPropertiesCommandID = FCIDM_SHVIEW_PROPERTIES;
static const int gCutCommandID = FCIDM_SHVIEW_CUT;
static const int gCopyCommandID = FCIDM_SHVIEW_COPY;
static const int gPasteCommandID = FCIDM_SHVIEW_INSERT;

/* What a host keeps for the toolbar between two runs */
struct TOOLBARSAVE
{
    enum
    {
        CurrentVersion = 0x13,
        BandCount = 21,
        FlagVertical = 0x01,
        FlagAlways = 0x20
    };

    DWORD Version;
    DWORD Reserved[2];
    DWORD Flags;
    DWORD Visible;
    DWORD Width;
    struct
    {
        DWORD Id;
        DWORD Style;
        DWORD Width;
    } Bands[BandCount];
    CLSID ExternalBands[18];
    DWORD Unavailable;
};
C_ASSERT(sizeof(TOOLBARSAVE) == 0x238);

/* The browser keeps this object, not the toolbar, so that it never calls a toolbar that is gone */
class CInternetToolbarEventSink :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IDispatch
{
    CInternetToolbar *m_Toolbar;

public:
    CInternetToolbarEventSink() : m_Toolbar(NULL) {}
    void SetToolbar(CInternetToolbar *Toolbar) { m_Toolbar = Toolbar; }

    /* IDispatch */
    STDMETHOD(GetTypeInfoCount)(UINT *Count) override;
    STDMETHOD(GetTypeInfo)(UINT Index, LCID Locale, ITypeInfo **Info) override;
    STDMETHOD(GetIDsOfNames)(REFIID Interface, LPOLESTR *Names, UINT Count, LCID Locale, DISPID *Ids) override;
    STDMETHOD(Invoke)(DISPID Id, REFIID Interface, LCID Locale, WORD Flags, DISPPARAMS *Parameters, VARIANT *Result,
                      EXCEPINFO *Exception, UINT *ArgumentError) override;

    BEGIN_COM_MAP(CInternetToolbarEventSink)
        COM_INTERFACE_ENTRY_IID(IID_IDispatch, IDispatch)
    END_COM_MAP()
};

class CInternetToolbar :
    public CWindowImpl<CInternetToolbar, CWindow, CControlWinTraits>,
    public CComCoClass<CInternetToolbar, &CLSID_InternetToolbar>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IInputObject,
    public IDockingWindow,
    public IPersistStreamInit,
    public IOleCommandTarget,
    public IDispatch,
    public IExplorerToolbar,
    public IObjectWithSite,
    public IServiceProvider,
    public IWinEventHandler,
    public IBandSite,
    public IDeskBar,
    public IInputObjectSite,
    public IBandHost
{
    CComPtr<IUnknown> m_Site;
    CComPtr<IUnknown> m_EventSource;
    CComPtr<CInternetToolbarEventSink> m_EventSink;
    DWORD m_EventCookie;
    CComPtr<IBandProxy> m_BandProxy;
    CComPtr<IOleCommandTarget> m_CommandTarget;
    GUID m_CommandGroup;
    CComPtr<CToolbarMenuCallback> m_MenuCallback;
    CComPtr<CToolbarBand> m_Bands[ToolbarBandLimit];
    HWND m_Rebar;
    TOOLBARSAVE m_Saved;
    BOOL m_Shown;
    BOOL m_Locked;
    BOOL m_Dirty;
    BOOL m_Loading;
    BOOL m_Arranging;
    BOOL m_Sizing;
    LONG m_SizingStart;
    LONG m_SizingHeight;

    /* internettoolbar.cpp */
    void ConnectEvents();
    void DisconnectEvents();
    HRESULT CreateBandProxy();
    HRESULT CreateWindows();
    LONG Arrange(const RECT &Border);
    void UpdateBorder() { ResizeBorderDW(NULL, NULL, FALSE); }

    /* toolbarbands.cpp */
    HRESULT InsertBand(UINT Id, REFCLSID Class, IUnknown *Band);
    HRESULT InsertExternalBand(UINT Id, REFCLSID Class);
    void InsertOwnBands();
    void DropBand(UINT Id);
    UINT FindBand(REFCLSID Class);
    UINT FindFreeBand();
    HWND GetBandWindow(UINT Id) { return m_Bands[Id] ? m_Bands[Id]->GetBandWindow() : NULL; }
    BOOL IsBandVisible(UINT Id) { return m_Bands[Id] && m_Bands[Id]->IsVisible(); }
    void SetBandVisibility(UINT Id, BOOL Wanted, BOOL Available);
    void ToggleBand(UINT Id);

    /* toolbarcommands.cpp */
    HRESULT CommandStateChanged(long Command, BOOL Enable);
    void SetButton(UINT Button, DWORD Status);
    HRESULT Travel(BOOL Forward);

    /* toolbarmenus.cpp */
    HRESULT CreateMenuBand(IUnknown **Band);
    void ShowTravelMenu(const RECT &Button, BOOL Forward);
    void ShowViewsMenu(RECT *Button);
    void RunContextMenuCommand(UINT Command);

    /* toolbarstate.cpp */
    void SetDefaultState();
    void RestoreBands();
    void DescribeBands(TOOLBARSAVE *Save);
    void SetDirty();
    void SetLocked(BOOL Locked);

    /* toolbarsizing.cpp */
    LONG GetRebarHeight();
    void StopSizing();

public:
    enum { SizeStripHeight = 3 };

    CInternetToolbar();
    void FinalRelease();

    BOOL IsLocked() const { return m_Locked; }
    void RefreshBands(UINT Id);

    /* IInputObject */
    STDMETHOD(UIActivateIO)(BOOL Activate, LPMSG Message) override;
    STDMETHOD(HasFocusIO)() override;
    STDMETHOD(TranslateAcceleratorIO)(LPMSG Message) override;

    /* IOleWindow */
    STDMETHOD(GetWindow)(HWND *Window) override;
    STDMETHOD(ContextSensitiveHelp)(BOOL EnterMode) override;

    /* IDockingWindow */
    STDMETHOD(ShowDW)(BOOL Show) override;
    STDMETHOD(CloseDW)(DWORD Reserved) override;
    STDMETHOD(ResizeBorderDW)(LPCRECT Border, IUnknown *Site, BOOL Reserved) override;

    /* IPersistStreamInit */
    STDMETHOD(GetClassID)(CLSID *Class) override;
    STDMETHOD(IsDirty)() override;
    STDMETHOD(Load)(IStream *Stream) override;
    STDMETHOD(Save)(IStream *Stream, BOOL ClearDirty) override;
    STDMETHOD(GetSizeMax)(ULARGE_INTEGER *Size) override;
    STDMETHOD(InitNew)() override;

    /* IOleCommandTarget */
    STDMETHOD(QueryStatus)(const GUID *Group, ULONG Count, OLECMD Commands[], OLECMDTEXT *Text) override;
    STDMETHOD(Exec)(const GUID *Group, DWORD Command, DWORD Option, VARIANT *In, VARIANT *Out) override;

    /* IDispatch */
    STDMETHOD(GetTypeInfoCount)(UINT *Count) override;
    STDMETHOD(GetTypeInfo)(UINT Index, LCID Locale, ITypeInfo **Info) override;
    STDMETHOD(GetIDsOfNames)(REFIID Interface, LPOLESTR *Names, UINT Count, LCID Locale, DISPID *Ids) override;
    STDMETHOD(Invoke)(DISPID Id, REFIID Interface, LCID Locale, WORD Flags, DISPPARAMS *Parameters, VARIANT *Result,
                      EXCEPINFO *Exception, UINT *ArgumentError) override;

    /* IExplorerToolbar */
    STDMETHOD(SetCommandTarget)(IUnknown *Target, GUID *Group, long Flags) override;
    STDMETHOD(Unknown1)() override;
    STDMETHOD(AddButtons)(const GUID *Group, long Count, TBBUTTON *Buttons) override;
    STDMETHOD(AddString)(const GUID *Group, HINSTANCE Instance, LPCTSTR String, long *Index) override;
    STDMETHOD(GetButton)(const GUID *Group, long Command, long Button) override;
    STDMETHOD(GetState)(const GUID *Group, long Command, long *State) override;
    STDMETHOD(SetState)(const GUID *Group, long Command, long State) override;
    STDMETHOD(AddBitmap)(const GUID *Group, long Type, long Count, TBADDBITMAP *Bitmap, long *Index, COLORREF Mask) override;
    STDMETHOD(GetBitmapSize)(long *Size) override;
    STDMETHOD(SendToolbarMsg)(const GUID *Group, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result) override;
    STDMETHOD(SetImageList)(const GUID *Group, HIMAGELIST Normal, HIMAGELIST Hot, HIMAGELIST Disabled) override;
    STDMETHOD(ModifyButton)(const GUID *Group, long Command, long Button) override;

    /* IObjectWithSite */
    STDMETHOD(SetSite)(IUnknown *Site) override;
    STDMETHOD(GetSite)(REFIID Interface, void **Site) override;

    /* IServiceProvider */
    STDMETHOD(QueryService)(REFGUID Service, REFIID Interface, void **Object) override;

    /* IWinEventHandler */
    STDMETHOD(OnWinEvent)(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, LRESULT *Result) override;
    STDMETHOD(IsWindowOwner)(HWND Window) override;

    /* IBandSite */
    STDMETHOD(AddBand)(IUnknown *Band) override;
    STDMETHOD(EnumBands)(UINT Index, DWORD *Id) override;
    STDMETHOD(QueryBand)(DWORD Id, IDeskBand **Band, DWORD *State, LPWSTR Name, int NameLength) override;
    STDMETHOD(SetBandState)(DWORD Id, DWORD Mask, DWORD State) override;
    STDMETHOD(RemoveBand)(DWORD Id) override;
    STDMETHOD(GetBandObject)(DWORD Id, REFIID Interface, void **Object) override;
    STDMETHOD(SetBandSiteInfo)(const BANDSITEINFO *Info) override;
    STDMETHOD(GetBandSiteInfo)(BANDSITEINFO *Info) override;

    /* IDeskBar */
    STDMETHOD(SetClient)(IUnknown *Client) override;
    STDMETHOD(GetClient)(IUnknown **Client) override;
    STDMETHOD(OnPosRectChangeDB)(RECT *Rect) override;

    /* IInputObjectSite */
    STDMETHOD(OnFocusChangeIS)(IUnknown *Object, BOOL SetFocus) override;

    /* IBandHost */
    STDMETHOD(CreateBand)(REFCLSID Class, BOOL Available, BOOL Visible, REFIID Interface, void **Object) override;
    STDMETHOD(SetBandAvailability)(REFCLSID Class, BOOL Available) override;
    STDMETHOD(DestroyBand)(REFCLSID Class) override;

    LRESULT OnTravelBack(WORD Code, WORD Id, HWND Control, BOOL &Handled);
    LRESULT OnTravelForward(WORD Code, WORD Id, HWND Control, BOOL &Handled);
    LRESULT OnUpLevel(WORD Code, WORD Id, HWND Control, BOOL &Handled);
    LRESULT OnSearch(WORD Code, WORD Id, HWND Control, BOOL &Handled);
    LRESULT OnFolders(WORD Code, WORD Id, HWND Control, BOOL &Handled);
    LRESULT OnForwardToCommandTarget(WORD Code, WORD Id, HWND Control, BOOL &Handled);
    LRESULT OnCommand(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);

    LRESULT OnDropDown(UINT Id, NMHDR *Header, BOOL &Handled);
    LRESULT OnContextMenu(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);

    LRESULT OnAllowCustomize(UINT Id, NMHDR *Header, BOOL &Handled);
    LRESULT OnTipText(UINT Id, NMHDR *Header, BOOL &Handled);
    LRESULT OnNotify(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnSystemChange(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);

    LRESULT OnToolbarCustomDraw(UINT Id, NMHDR *Header, BOOL &Handled);

    LRESULT OnSize(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnSetCursor(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnButtonDown(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnMouseMove(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnButtonUp(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);
    LRESULT OnCaptureChanged(UINT Message, WPARAM wParam, LPARAM lParam, BOOL &Handled);

    BEGIN_MSG_MAP(CInternetToolbar)
        COMMAND_ID_HANDLER(IDM_GOTO_BACK, OnTravelBack)
        COMMAND_ID_HANDLER(IDM_GOTO_FORWARD, OnTravelForward)
        COMMAND_ID_HANDLER(IDM_GOTO_UPONELEVEL, OnUpLevel)
        COMMAND_ID_HANDLER(gSearchCommandID, OnSearch)
        COMMAND_ID_HANDLER(gFoldersCommandID, OnFolders)
        COMMAND_RANGE_HANDLER(0x7000, 0x7fff, OnForwardToCommandTarget)
        MESSAGE_HANDLER(WM_COMMAND, OnCommand)
        NOTIFY_HANDLER(0, TBN_DROPDOWN, OnDropDown)
        NOTIFY_HANDLER(0, NM_CUSTOMDRAW, OnToolbarCustomDraw)
        NOTIFY_HANDLER(0, TBN_QUERYINSERT, OnAllowCustomize)
        NOTIFY_HANDLER(0, TBN_QUERYDELETE, OnAllowCustomize)
        NOTIFY_CODE_HANDLER(TTN_NEEDTEXTW, OnTipText)
        MESSAGE_HANDLER(WM_NOTIFY, OnNotify)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_SETCURSOR, OnSetCursor)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnButtonDown)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnButtonUp)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
        MESSAGE_HANDLER(WM_SETTINGCHANGE, OnSystemChange)
        MESSAGE_HANDLER(WM_SYSCOLORCHANGE, OnSystemChange)
    END_MSG_MAP()

    DECLARE_REGISTRY_RESOURCEID(IDR_INTERNETTOOLBAR)
    DECLARE_NOT_AGGREGATABLE(CInternetToolbar)
    DECLARE_PROTECT_FINAL_CONSTRUCT()

    BEGIN_COM_MAP(CInternetToolbar)
        COM_INTERFACE_ENTRY_IID(IID_IInputObject, IInputObject)
        COM_INTERFACE_ENTRY2_IID(IID_IOleWindow, IOleWindow, IDockingWindow)
        COM_INTERFACE_ENTRY_IID(IID_IDockingWindow, IDockingWindow)
        COM_INTERFACE_ENTRY_IID(IID_IPersistStreamInit, IPersistStreamInit)
        COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
        COM_INTERFACE_ENTRY_IID(IID_IObjectWithSite, IObjectWithSite)
        COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
        COM_INTERFACE_ENTRY_IID(IID_IDeskBar, IDeskBar)
        COM_INTERFACE_ENTRY_IID(IID_IInputObjectSite, IInputObjectSite)
        COM_INTERFACE_ENTRY_IID(IID_IBandHost, IBandHost)
    END_COM_MAP()
};
