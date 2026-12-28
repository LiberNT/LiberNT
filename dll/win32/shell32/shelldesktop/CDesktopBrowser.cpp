/*
 * Shell Desktop
 *
 * Copyright 2008 Thomas Bluemel
 * Copyright 2020 Katayama Hirofumi MZ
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
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "shelldesktop.h"

#include <dbt.h>
#include <regstr.h>
#include <dwmapi.h>
#include <atlsimpcoll.h>

#define TIMER_ID_SLIDESHOW 1

static const GUID GUID_DEVINTERFACE_WPD_SHELL =
    { 0x6ac27878, 0xa6fa, 0x4155, { 0xba, 0x85, 0xf9, 0x8f, 0x49, 0x1d, 0x4f, 0x33 } };

WINE_DEFAULT_DEBUG_CHANNEL(desktop);

static const WCHAR szProgmanClassName[]  = L"Progman";
static const WCHAR szProgmanWindowName[] = L"Program Manager";

static BOOL IsDesktopBrowserForwardShellViewCmd(WORD Cmd)
{
    // Note: The normal CShellBrowser forwards the entire FCIDM_SHVIEWFIRST..LAST range, we do not.
    // Note: Windows allows FCIDM_SHVIEW_SHOWINGROUPS but we don't support it nor does it make sense.
    return (FCIDM_SHVIEW_CREATELINK <= Cmd && Cmd <= FCIDM_SHVIEW_DESELECTALL) || 
           (FCIDM_SHVIEW_ARRANGE_AUTO <= Cmd && Cmd <= FCIDM_SHVIEW_ARRANGE_AUTOGRID) ||
           (Cmd == FCIDM_SHVIEW_REFRESH);
}

class CDesktopAutomation;

/* The work areas of the monitors in list view coordinates, the main display first */
typedef struct _DESKTOP_WORK_AREAS
{
    RECT Areas[LV_MAX_WORKAREAS];
    WCHAR Devices[LV_MAX_WORKAREAS][CCHDEVICENAME];
    UINT Count;
} DESKTOP_WORK_AREAS;

typedef struct _DESKTOP_ICON
{
    WCHAR Name[MAX_PATH];
    POINT Place;
    POINT Placed;
} DESKTOP_ICON;

/* The stored layouts: this header, and for each layout its monitors, the number of icons and each icon as the length
 * of its name, the name, its place, and the place it has now relative to the main display */
#define ICON_LAYOUTS_SIGNATURE 0x314C4944
#define ICON_LAYOUTS_MAX 64
#define ICON_LAYOUT_ICONS_MAX 65536

/* Where the icons were while a set of monitors was connected */
typedef struct _DESKTOP_ICON_LAYOUT
{
    DESKTOP_WORK_AREAS Monitors;
    CSimpleArray<DESKTOP_ICON> Icons;
} DESKTOP_ICON_LAYOUT;

class CDesktopBrowser :
    public CWindowImpl<CDesktopBrowser, CWindow, CFrameWinTraits>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellBrowser,
    public IShellBrowserService,
    public IServiceProvider
{
private:
    HACCEL m_hAccel;
    HWND m_hWndShellView;
    HWND m_hWndRaised;
    BOOL m_bRaised;
    CComPtr<IShellDesktopTray> m_Tray;
    CComPtr<IShellView>        m_ShellView;

    CComPtr<IOleWindow>        m_ChangeNotifyServer;
    HWND                       m_hwndChangeNotifyServer;
    DWORD m_dwDrives;
    DESKTOP_WORK_AREAS m_WorkAreas;
    CSimpleArray<DESKTOP_ICON_LAYOUT*> m_IconLayouts;
    BOOL m_bIconLayoutsLoaded;
    HDEVNOTIFY m_hPortableDeviceNotify;
    PDESKTOP_VOLUMES m_Volumes;
    LONG m_lShellWindowsCookie;
    CComPtr<IShellWindows> m_pShellWindows;
    CComObject<CDesktopAutomation> *m_pAutomation;
    CSimpleArray<CComBSTR> m_PropertyNames;
    CSimpleArray<CComVariant> m_PropertyValues;

    LRESULT _NotifyTray(UINT uMsg, WPARAM wParam, LPARAM lParam);
    HRESULT _Resize();
    BOOL _EnsureRaisedDesktop();
    void _SwapParents(HWND hwndFrom, HWND hwndTo);
    void _Raise(BOOL bRaise);
    static LRESULT CALLBACK s_RaisedWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    DESKTOP_ICON_LAYOUT *_FindIconLayout(const DESKTOP_WORK_AREAS *pMonitors);
    void _SaveIconLayout(HWND hwndListView);
    void _StoreIconLayouts();
    void _LoadIconLayouts();
    void _ForgetMovedIcons(HWND hwndListView);
    void _NoteIconPlaces(HWND hwndListView);
    void _MoveIcons(HWND hwndListView, const DESKTOP_WORK_AREAS *pNew);
    HRESULT _GetWindowRect(RECT *prc);
    HRESULT _AllocEmpty(BSTR *pbstr);
    int _FindProperty(BSTR Property);

public:
    CDesktopBrowser();
    ~CDesktopBrowser();
    HRESULT Initialize(IShellDesktopTray *ShellDeskx);

    // *** IOleWindow methods ***
    STDMETHOD(GetWindow)(HWND *lphwnd) override;
    STDMETHOD(ContextSensitiveHelp)(BOOL fEnterMode) override;

    // *** IShellBrowser methods ***
    STDMETHOD(InsertMenusSB)(HMENU hmenuShared, LPOLEMENUGROUPWIDTHS lpMenuWidths) override;
    STDMETHOD(SetMenuSB)(HMENU hmenuShared, HOLEMENU holemenuRes, HWND hwndActiveObject) override;
    STDMETHOD(RemoveMenusSB)(HMENU hmenuShared) override;
    STDMETHOD(SetStatusTextSB)(LPCOLESTR pszStatusText) override;
    STDMETHOD(EnableModelessSB)(BOOL fEnable) override;
    STDMETHOD(TranslateAcceleratorSB)(MSG *pmsg, WORD wID) override;
    STDMETHOD(BrowseObject)(LPCITEMIDLIST pidl, UINT wFlags) override;
    STDMETHOD(GetViewStateStream)(DWORD grfMode, IStream **ppStrm) override;
    STDMETHOD(GetControlWindow)(UINT id, HWND *lphwnd) override;
    STDMETHOD(SendControlMsg)(UINT id, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *pret) override;
    STDMETHOD(QueryActiveShellView)(struct IShellView **ppshv) override;
    STDMETHOD(OnViewWindowActive)(struct IShellView *ppshv) override;
    STDMETHOD(SetToolbarItems)(LPTBBUTTON lpButtons, UINT nButtons, UINT uFlags) override;

    // *** IShellBrowserService methods ***
    STDMETHOD(Unknown)(PVOID p1, PVOID p2, PVOID p3) override;
    STDMETHOD(GetTravelLog)(ITravelLog **pptl) override;
    STDMETHOD(ShowControlWindow)(UINT id, BOOL fShow) override;
    STDMETHOD(IsControlWindowShown)(UINT id, BOOL *pfShown) override;
    STDMETHOD(DisplayParseError)(HRESULT hres, LPCWSTR pwszPath) override;
    STDMETHOD(SetNavigateState)(BNSTATE bnstate) override;
    STDMETHOD(GetNavigateState)(BNSTATE *pbnstate) override;
    STDMETHOD(UpdateWindowList)() override;
    STDMETHOD(UpdateBackForwardState)() override;
    STDMETHOD(SetFlags)(DWORD dwFlags, DWORD dwFlagMask) override;
    STDMETHOD(GetFlags)(DWORD *pdwFlags) override;
    STDMETHOD(GetPidl)(PIDLIST_ABSOLUTE *ppidl) override;
    STDMETHOD_(DWORD, GetBrowserIndex)() override;
    STDMETHOD(GetHistoryObject)(IOleObject **ppole, IStream **pstm, IBindCtx **ppbc) override;
    STDMETHOD(GetPalette)(HPALETTE *hpal) override;
    STDMETHOD(RegisterWindow)(BOOL fForceRegister, int swc) override;
    STDMETHOD(GetPropertyBag)(DWORD flags, REFIID riid, void **ppv) override;
    STDMETHOD(SetAsDefFolderSettings)() override;
    STDMETHOD(CreateViewWindow)(IShellItem *psi, IShellView *psvNew, IShellView *psvOld, RECT *prcView, HWND *phwnd) override;

    // *** IBrowserService2 methods (fake for now) ***
    inline void SetTopBrowser() const {}

    // *** IServiceProvider methods ***
    STDMETHOD(QueryService)(REFGUID guidService, REFIID riid, void **ppvObject) override;

    STDMETHOD(GoBack)();
    STDMETHOD(GoForward)();
    STDMETHOD(GoHome)();
    STDMETHOD(GoSearch)();
    STDMETHOD(Navigate)(BSTR URL, VARIANT *Flags, VARIANT *TargetFrameName, VARIANT *PostData, VARIANT *Headers);
    STDMETHOD(Refresh)();
    STDMETHOD(Refresh2)(VARIANT *Level);
    STDMETHOD(Stop)();
    STDMETHOD(get_Application)(IDispatch **ppDisp);
    STDMETHOD(get_Parent)(IDispatch **ppDisp);
    STDMETHOD(get_Container)(IDispatch **ppDisp);
    STDMETHOD(get_Document)(IDispatch **ppDisp);
    STDMETHOD(get_TopLevelContainer)(VARIANT_BOOL *pBool);
    STDMETHOD(get_Type)(BSTR *Type);
    STDMETHOD(get_Left)(LONG *pl);
    STDMETHOD(put_Left)(LONG Left);
    STDMETHOD(get_Top)(LONG *pl);
    STDMETHOD(put_Top)(LONG Top);
    STDMETHOD(get_Width)(LONG *pl);
    STDMETHOD(put_Width)(LONG Width);
    STDMETHOD(get_Height)(LONG *pl);
    STDMETHOD(put_Height)(LONG Height);
    STDMETHOD(get_LocationName)(BSTR *LocationName);
    STDMETHOD(get_LocationURL)(BSTR *LocationURL);
    STDMETHOD(get_Busy)(VARIANT_BOOL *pBool);
    STDMETHOD(Quit)();
    STDMETHOD(ClientToWindow)(int *pcx, int *pcy);
    STDMETHOD(PutProperty)(BSTR Property, VARIANT vtValue);
    STDMETHOD(GetProperty)(BSTR Property, VARIANT *pvtValue);
    STDMETHOD(get_Name)(BSTR *Name);
    STDMETHOD(get_HWND)(SHANDLE_PTR *pHWND);
    STDMETHOD(get_FullName)(BSTR *FullName);
    STDMETHOD(get_Path)(BSTR *Path);
    STDMETHOD(get_Visible)(VARIANT_BOOL *pBool);
    STDMETHOD(put_Visible)(VARIANT_BOOL Value);
    STDMETHOD(get_StatusBar)(VARIANT_BOOL *pBool);
    STDMETHOD(put_StatusBar)(VARIANT_BOOL Value);
    STDMETHOD(get_StatusText)(BSTR *StatusText);
    STDMETHOD(put_StatusText)(BSTR StatusText);
    STDMETHOD(get_ToolBar)(int *Value);
    STDMETHOD(put_ToolBar)(int Value);
    STDMETHOD(get_MenuBar)(VARIANT_BOOL *Value);
    STDMETHOD(put_MenuBar)(VARIANT_BOOL Value);
    STDMETHOD(get_FullScreen)(VARIANT_BOOL *pbFullScreen);
    STDMETHOD(put_FullScreen)(VARIANT_BOOL bFullScreen);
    STDMETHOD(Navigate2)(VARIANT *URL, VARIANT *Flags, VARIANT *TargetFrameName, VARIANT *PostData, VARIANT *Headers);
    STDMETHOD(QueryStatusWB)(OLECMDID cmdID, OLECMDF *pcmdf);
    STDMETHOD(ExecWB)(OLECMDID cmdID, OLECMDEXECOPT cmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut);
    STDMETHOD(ShowBrowserBar)(VARIANT *pvaClsid, VARIANT *pvarShow, VARIANT *pvarSize);
    STDMETHOD(get_ReadyState)(READYSTATE *plReadyState);
    STDMETHOD(get_Offline)(VARIANT_BOOL *pbOffline);
    STDMETHOD(put_Offline)(VARIANT_BOOL bOffline);
    STDMETHOD(get_Silent)(VARIANT_BOOL *pbSilent);
    STDMETHOD(put_Silent)(VARIANT_BOOL bSilent);
    STDMETHOD(get_RegisterAsBrowser)(VARIANT_BOOL *pbRegister);
    STDMETHOD(put_RegisterAsBrowser)(VARIANT_BOOL bRegister);
    STDMETHOD(get_RegisterAsDropTarget)(VARIANT_BOOL *pbRegister);
    STDMETHOD(put_RegisterAsDropTarget)(VARIANT_BOOL bRegister);
    STDMETHOD(get_TheaterMode)(VARIANT_BOOL *pbRegister);
    STDMETHOD(put_TheaterMode)(VARIANT_BOOL bRegister);
    STDMETHOD(get_AddressBar)(VARIANT_BOOL *Value);
    STDMETHOD(put_AddressBar)(VARIANT_BOOL Value);
    STDMETHOD(get_Resizable)(VARIANT_BOOL *Value);
    STDMETHOD(put_Resizable)(VARIANT_BOOL Value);

    // message handlers
    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSettingChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnDisplayChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnClose(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnOpenNewWindow(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSetFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnGetChangeNotifyServer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnDeviceChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnShowOptionsDlg(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSaveState(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnRaiseDesktop(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    void ScheduleSlideshow();

DECLARE_WND_CLASS_EX(szProgmanClassName, CS_DBLCLKS, COLOR_DESKTOP)

BEGIN_MSG_MAP(CBaseBar)
    MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
    MESSAGE_HANDLER(WM_SIZE, OnSize)
    MESSAGE_HANDLER(WM_SYSCOLORCHANGE, OnSettingChange)
    MESSAGE_HANDLER(WM_SETTINGCHANGE, OnSettingChange)
    MESSAGE_HANDLER(WM_DISPLAYCHANGE, OnDisplayChange)
    MESSAGE_HANDLER(WM_CLOSE, OnClose)
    MESSAGE_HANDLER(WM_EXPLORER_OPEN_NEW_WINDOW, OnOpenNewWindow)
    MESSAGE_HANDLER(WM_COMMAND, OnCommand)
    MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
    MESSAGE_HANDLER(WM_DESKTOP_GET_CNOTIFY_SERVER, OnGetChangeNotifyServer)
    MESSAGE_HANDLER(WM_DEVICECHANGE, OnDeviceChange)
    MESSAGE_HANDLER(WM_PROGMAN_OPENSHELLSETTINGS, OnShowOptionsDlg)
    MESSAGE_HANDLER(WM_PROGMAN_SAVESTATE, OnSaveState)
    MESSAGE_HANDLER(WM_PROGMAN_RAISEDESKTOP, OnRaiseDesktop)
    MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
    MESSAGE_HANDLER(WM_TIMER, OnTimer)
END_MSG_MAP()

BEGIN_COM_MAP(CDesktopBrowser)
    COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IOleWindow)
    COM_INTERFACE_ENTRY_IID(IID_IShellBrowser, IShellBrowser)
    COM_INTERFACE_ENTRY_IID(IID_IShellBrowserService, IShellBrowserService)
    COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
END_COM_MAP()
};

class CDesktopAutomation :
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IDispatchImpl<IWebBrowser2, &IID_IWebBrowser2, &LIBID_SHDocVw, 1, 1>,
    public IServiceProvider,
    public IConnectionPointContainerImpl<CDesktopAutomation>,
    public IConnectionPointImpl<CDesktopAutomation, &DIID_DWebBrowserEvents2>
{
public:
    CDesktopBrowser *m_pBrowser;

    CDesktopAutomation() : m_pBrowser(NULL)
    {
    }

    STDMETHOD(QueryService)(REFGUID guidService, REFIID riid, void **ppvObject) override
    {
        if (!m_pBrowser)
            return E_FAIL;
        return m_pBrowser->QueryService(guidService, riid, ppvObject);
    }

    STDMETHOD(GoBack)() override { return m_pBrowser ? m_pBrowser->GoBack() : E_FAIL; }
    STDMETHOD(GoForward)() override { return m_pBrowser ? m_pBrowser->GoForward() : E_FAIL; }
    STDMETHOD(GoHome)() override { return m_pBrowser ? m_pBrowser->GoHome() : E_FAIL; }
    STDMETHOD(GoSearch)() override { return m_pBrowser ? m_pBrowser->GoSearch() : E_FAIL; }
    STDMETHOD(Navigate)(BSTR URL, VARIANT *Flags, VARIANT *TargetFrameName, VARIANT *PostData, VARIANT *Headers) override { return m_pBrowser ? m_pBrowser->Navigate(URL, Flags, TargetFrameName, PostData, Headers) : E_FAIL; }
    STDMETHOD(Refresh)() override { return m_pBrowser ? m_pBrowser->Refresh() : E_FAIL; }
    STDMETHOD(Refresh2)(VARIANT *Level) override { return m_pBrowser ? m_pBrowser->Refresh2(Level) : E_FAIL; }
    STDMETHOD(Stop)() override { return m_pBrowser ? m_pBrowser->Stop() : E_FAIL; }
    STDMETHOD(get_Application)(IDispatch **ppDisp) override { return m_pBrowser ? m_pBrowser->get_Application(ppDisp) : E_FAIL; }
    STDMETHOD(get_Parent)(IDispatch **ppDisp) override { return m_pBrowser ? m_pBrowser->get_Parent(ppDisp) : E_FAIL; }
    STDMETHOD(get_Container)(IDispatch **ppDisp) override { return m_pBrowser ? m_pBrowser->get_Container(ppDisp) : E_FAIL; }
    STDMETHOD(get_Document)(IDispatch **ppDisp) override { return m_pBrowser ? m_pBrowser->get_Document(ppDisp) : E_FAIL; }
    STDMETHOD(get_TopLevelContainer)(VARIANT_BOOL *pBool) override { return m_pBrowser ? m_pBrowser->get_TopLevelContainer(pBool) : E_FAIL; }
    STDMETHOD(get_Type)(BSTR *Type) override { return m_pBrowser ? m_pBrowser->get_Type(Type) : E_FAIL; }
    STDMETHOD(get_Left)(LONG *pl) override { return m_pBrowser ? m_pBrowser->get_Left(pl) : E_FAIL; }
    STDMETHOD(put_Left)(LONG Left) override { return m_pBrowser ? m_pBrowser->put_Left(Left) : E_FAIL; }
    STDMETHOD(get_Top)(LONG *pl) override { return m_pBrowser ? m_pBrowser->get_Top(pl) : E_FAIL; }
    STDMETHOD(put_Top)(LONG Top) override { return m_pBrowser ? m_pBrowser->put_Top(Top) : E_FAIL; }
    STDMETHOD(get_Width)(LONG *pl) override { return m_pBrowser ? m_pBrowser->get_Width(pl) : E_FAIL; }
    STDMETHOD(put_Width)(LONG Width) override { return m_pBrowser ? m_pBrowser->put_Width(Width) : E_FAIL; }
    STDMETHOD(get_Height)(LONG *pl) override { return m_pBrowser ? m_pBrowser->get_Height(pl) : E_FAIL; }
    STDMETHOD(put_Height)(LONG Height) override { return m_pBrowser ? m_pBrowser->put_Height(Height) : E_FAIL; }
    STDMETHOD(get_LocationName)(BSTR *LocationName) override { return m_pBrowser ? m_pBrowser->get_LocationName(LocationName) : E_FAIL; }
    STDMETHOD(get_LocationURL)(BSTR *LocationURL) override { return m_pBrowser ? m_pBrowser->get_LocationURL(LocationURL) : E_FAIL; }
    STDMETHOD(get_Busy)(VARIANT_BOOL *pBool) override { return m_pBrowser ? m_pBrowser->get_Busy(pBool) : E_FAIL; }
    STDMETHOD(Quit)() override { return m_pBrowser ? m_pBrowser->Quit() : E_FAIL; }
    STDMETHOD(ClientToWindow)(int *pcx, int *pcy) override { return m_pBrowser ? m_pBrowser->ClientToWindow(pcx, pcy) : E_FAIL; }
    STDMETHOD(PutProperty)(BSTR Property, VARIANT vtValue) override { return m_pBrowser ? m_pBrowser->PutProperty(Property, vtValue) : E_FAIL; }
    STDMETHOD(GetProperty)(BSTR Property, VARIANT *pvtValue) override { return m_pBrowser ? m_pBrowser->GetProperty(Property, pvtValue) : E_FAIL; }
    STDMETHOD(get_Name)(BSTR *Name) override { return m_pBrowser ? m_pBrowser->get_Name(Name) : E_FAIL; }
    STDMETHOD(get_HWND)(SHANDLE_PTR *pHWND) override { return m_pBrowser ? m_pBrowser->get_HWND(pHWND) : E_FAIL; }
    STDMETHOD(get_FullName)(BSTR *FullName) override { return m_pBrowser ? m_pBrowser->get_FullName(FullName) : E_FAIL; }
    STDMETHOD(get_Path)(BSTR *Path) override { return m_pBrowser ? m_pBrowser->get_Path(Path) : E_FAIL; }
    STDMETHOD(get_Visible)(VARIANT_BOOL *pBool) override { return m_pBrowser ? m_pBrowser->get_Visible(pBool) : E_FAIL; }
    STDMETHOD(put_Visible)(VARIANT_BOOL Value) override { return m_pBrowser ? m_pBrowser->put_Visible(Value) : E_FAIL; }
    STDMETHOD(get_StatusBar)(VARIANT_BOOL *pBool) override { return m_pBrowser ? m_pBrowser->get_StatusBar(pBool) : E_FAIL; }
    STDMETHOD(put_StatusBar)(VARIANT_BOOL Value) override { return m_pBrowser ? m_pBrowser->put_StatusBar(Value) : E_FAIL; }
    STDMETHOD(get_StatusText)(BSTR *StatusText) override { return m_pBrowser ? m_pBrowser->get_StatusText(StatusText) : E_FAIL; }
    STDMETHOD(put_StatusText)(BSTR StatusText) override { return m_pBrowser ? m_pBrowser->put_StatusText(StatusText) : E_FAIL; }
    STDMETHOD(get_ToolBar)(int *Value) override { return m_pBrowser ? m_pBrowser->get_ToolBar(Value) : E_FAIL; }
    STDMETHOD(put_ToolBar)(int Value) override { return m_pBrowser ? m_pBrowser->put_ToolBar(Value) : E_FAIL; }
    STDMETHOD(get_MenuBar)(VARIANT_BOOL *Value) override { return m_pBrowser ? m_pBrowser->get_MenuBar(Value) : E_FAIL; }
    STDMETHOD(put_MenuBar)(VARIANT_BOOL Value) override { return m_pBrowser ? m_pBrowser->put_MenuBar(Value) : E_FAIL; }
    STDMETHOD(get_FullScreen)(VARIANT_BOOL *pbFullScreen) override { return m_pBrowser ? m_pBrowser->get_FullScreen(pbFullScreen) : E_FAIL; }
    STDMETHOD(put_FullScreen)(VARIANT_BOOL bFullScreen) override { return m_pBrowser ? m_pBrowser->put_FullScreen(bFullScreen) : E_FAIL; }
    STDMETHOD(Navigate2)(VARIANT *URL, VARIANT *Flags, VARIANT *TargetFrameName, VARIANT *PostData, VARIANT *Headers) override { return m_pBrowser ? m_pBrowser->Navigate2(URL, Flags, TargetFrameName, PostData, Headers) : E_FAIL; }
    STDMETHOD(QueryStatusWB)(OLECMDID cmdID, OLECMDF *pcmdf) override { return m_pBrowser ? m_pBrowser->QueryStatusWB(cmdID, pcmdf) : E_FAIL; }
    STDMETHOD(ExecWB)(OLECMDID cmdID, OLECMDEXECOPT cmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut) override { return m_pBrowser ? m_pBrowser->ExecWB(cmdID, cmdexecopt, pvaIn, pvaOut) : E_FAIL; }
    STDMETHOD(ShowBrowserBar)(VARIANT *pvaClsid, VARIANT *pvarShow, VARIANT *pvarSize) override { return m_pBrowser ? m_pBrowser->ShowBrowserBar(pvaClsid, pvarShow, pvarSize) : E_FAIL; }
    STDMETHOD(get_ReadyState)(READYSTATE *plReadyState) override { return m_pBrowser ? m_pBrowser->get_ReadyState(plReadyState) : E_FAIL; }
    STDMETHOD(get_Offline)(VARIANT_BOOL *pbOffline) override { return m_pBrowser ? m_pBrowser->get_Offline(pbOffline) : E_FAIL; }
    STDMETHOD(put_Offline)(VARIANT_BOOL bOffline) override { return m_pBrowser ? m_pBrowser->put_Offline(bOffline) : E_FAIL; }
    STDMETHOD(get_Silent)(VARIANT_BOOL *pbSilent) override { return m_pBrowser ? m_pBrowser->get_Silent(pbSilent) : E_FAIL; }
    STDMETHOD(put_Silent)(VARIANT_BOOL bSilent) override { return m_pBrowser ? m_pBrowser->put_Silent(bSilent) : E_FAIL; }
    STDMETHOD(get_RegisterAsBrowser)(VARIANT_BOOL *pbRegister) override { return m_pBrowser ? m_pBrowser->get_RegisterAsBrowser(pbRegister) : E_FAIL; }
    STDMETHOD(put_RegisterAsBrowser)(VARIANT_BOOL bRegister) override { return m_pBrowser ? m_pBrowser->put_RegisterAsBrowser(bRegister) : E_FAIL; }
    STDMETHOD(get_RegisterAsDropTarget)(VARIANT_BOOL *pbRegister) override { return m_pBrowser ? m_pBrowser->get_RegisterAsDropTarget(pbRegister) : E_FAIL; }
    STDMETHOD(put_RegisterAsDropTarget)(VARIANT_BOOL bRegister) override { return m_pBrowser ? m_pBrowser->put_RegisterAsDropTarget(bRegister) : E_FAIL; }
    STDMETHOD(get_TheaterMode)(VARIANT_BOOL *pbRegister) override { return m_pBrowser ? m_pBrowser->get_TheaterMode(pbRegister) : E_FAIL; }
    STDMETHOD(put_TheaterMode)(VARIANT_BOOL bRegister) override { return m_pBrowser ? m_pBrowser->put_TheaterMode(bRegister) : E_FAIL; }
    STDMETHOD(get_AddressBar)(VARIANT_BOOL *Value) override { return m_pBrowser ? m_pBrowser->get_AddressBar(Value) : E_FAIL; }
    STDMETHOD(put_AddressBar)(VARIANT_BOOL Value) override { return m_pBrowser ? m_pBrowser->put_AddressBar(Value) : E_FAIL; }
    STDMETHOD(get_Resizable)(VARIANT_BOOL *Value) override { return m_pBrowser ? m_pBrowser->get_Resizable(Value) : E_FAIL; }
    STDMETHOD(put_Resizable)(VARIANT_BOOL Value) override { return m_pBrowser ? m_pBrowser->put_Resizable(Value) : E_FAIL; }
BEGIN_COM_MAP(CDesktopAutomation)
    COM_INTERFACE_ENTRY_IID(IID_IDispatch, IDispatch)
    COM_INTERFACE_ENTRY_IID(IID_IWebBrowser, IWebBrowser)
    COM_INTERFACE_ENTRY_IID(IID_IWebBrowserApp, IWebBrowserApp)
    COM_INTERFACE_ENTRY_IID(IID_IWebBrowser2, IWebBrowser2)
    COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
    COM_INTERFACE_ENTRY_IID(IID_IConnectionPointContainer, IConnectionPointContainer)
END_COM_MAP()

BEGIN_CONNECTION_POINT_MAP(CDesktopAutomation)
    CONNECTION_POINT_ENTRY(DIID_DWebBrowserEvents2)
END_CONNECTION_POINT_MAP()
};

CDesktopBrowser::CDesktopBrowser():
    m_hAccel(NULL),
    m_hWndShellView(NULL),
    m_hWndRaised(NULL),
    m_bRaised(FALSE),
    m_hwndChangeNotifyServer(NULL),
    m_dwDrives(::GetLogicalDrives()),
    m_WorkAreas(),
    m_bIconLayoutsLoaded(FALSE),
    m_hPortableDeviceNotify(NULL),
    m_Volumes(NULL),
    m_lShellWindowsCookie(0),
    m_pAutomation(NULL)
{
    SetTopBrowser();
}

CDesktopBrowser::~CDesktopBrowser()
{
    if (m_pAutomation)
    {
        m_pAutomation->m_pBrowser = NULL;
        m_pAutomation->Release();
        m_pAutomation = NULL;
    }

    if (m_ShellView.p != NULL && m_hWndShellView != NULL)
    {
        m_ShellView->DestroyViewWindow();
    }

    if (m_hwndChangeNotifyServer)
    {
        ::DestroyWindow(m_hwndChangeNotifyServer);
    }

    for (INT i = 0; i < m_IconLayouts.GetSize(); i++)
        delete m_IconLayouts[i];
}

static BOOL CALLBACK CollectWorkArea(HMONITOR hMonitor, HDC hdcMonitor, LPRECT lprcMonitor, LPARAM dwData)
{
    DESKTOP_WORK_AREAS *pAreas = (DESKTOP_WORK_AREAS *)dwData;
    MONITORINFOEXW MonitorInfo;
    UINT iArea = pAreas->Count;

    MonitorInfo.cbSize = sizeof(MonitorInfo);
    if (pAreas->Count >= _countof(pAreas->Areas) || !::GetMonitorInfoW(hMonitor, reinterpret_cast<LPMONITORINFO>(&MonitorInfo)))
        return TRUE;
    if (MonitorInfo.dwFlags & MONITORINFOF_PRIMARY)
    {
        MoveMemory(&pAreas->Areas[1], &pAreas->Areas[0], pAreas->Count * sizeof(pAreas->Areas[0]));
        MoveMemory(&pAreas->Devices[1], &pAreas->Devices[0], pAreas->Count * sizeof(pAreas->Devices[0]));
        iArea = 0;
    }
    pAreas->Areas[iArea] = MonitorInfo.rcWork;
    lstrcpynW(pAreas->Devices[iArea], MonitorInfo.szDevice, _countof(pAreas->Devices[iArea]));
    pAreas->Count++;
    return TRUE;
}

static UINT FindMonitor(const DESKTOP_WORK_AREAS *pAreas, PCWSTR pszDevice)
{
    UINT i;

    for (i = 0; i < pAreas->Count && lstrcmpiW(pAreas->Devices[i], pszDevice) != 0; i++);
    return i;
}

static BOOL SameMonitors(const DESKTOP_WORK_AREAS *pFirst, const DESKTOP_WORK_AREAS *pSecond)
{
    if (pFirst->Count != pSecond->Count)
        return FALSE;
    for (UINT i = 0; i < pFirst->Count; i++)
    {
        if (FindMonitor(pSecond, pFirst->Devices[i]) == pSecond->Count)
            return FALSE;
    }
    return TRUE;
}

static INT FindIcon(const CSimpleArray<DESKTOP_ICON> &Icons, HWND hwndListView, INT iItem)
{
    WCHAR szName[MAX_PATH] = L"";

    ListView_GetItemText(hwndListView, iItem, 0, szName, _countof(szName));
    for (INT i = 0; i < Icons.GetSize(); i++)
    {
        if (lstrcmpW(Icons[i].Name, szName) == 0)
            return i;
    }
    return -1;
}

/* The monitors can return in another arrangement: icons of the main display go to the one that is main now, and those
 * of the display that became main go to the one that was */
static POINT PlaceFromLayout(const DESKTOP_ICON_LAYOUT *pLayout, POINT pt, const DESKTOP_WORK_AREAS *pNew)
{
    const DESKTOP_WORK_AREAS *pOld = &pLayout->Monitors;
    UINT iOld, iNew = 0;

    for (iOld = 0; iOld < pOld->Count && !PtInRect(&pOld->Areas[iOld], pt); iOld++);
    if (iOld == pOld->Count)
        iOld = 0;
    if (iOld != 0)
    {
        iNew = FindMonitor(pNew, pOld->Devices[iOld]);
        if (iNew == 0)
            iNew = FindMonitor(pNew, pOld->Devices[0]);
    }
    ATLASSERT(iNew < pNew->Count);
    pt.x += pNew->Areas[iNew].left - pOld->Areas[iOld].left;
    pt.y += pNew->Areas[iNew].top - pOld->Areas[iOld].top;
    return pt;
}

DESKTOP_ICON_LAYOUT *CDesktopBrowser::_FindIconLayout(const DESKTOP_WORK_AREAS *pMonitors)
{
    for (INT i = 0; i < m_IconLayouts.GetSize(); i++)
    {
        if (SameMonitors(&m_IconLayouts[i]->Monitors, pMonitors))
            return m_IconLayouts[i];
    }
    return NULL;
}

void CDesktopBrowser::_SaveIconLayout(HWND hwndListView)
{
    DESKTOP_ICON_LAYOUT *pLayout = _FindIconLayout(&m_WorkAreas);
    const INT nCount = ListView_GetItemCount(hwndListView);

    if (!pLayout)
    {
        pLayout = new DESKTOP_ICON_LAYOUT;
        if (!pLayout)
            return;
        if (!m_IconLayouts.Add(pLayout))
        {
            delete pLayout;
            return;
        }
    }
    pLayout->Monitors = m_WorkAreas;
    pLayout->Icons.RemoveAll();
    for (INT i = 0; i < nCount; i++)
    {
        DESKTOP_ICON Icon;

        Icon.Name[0] = UNICODE_NULL;
        ListView_GetItemText(hwndListView, i, 0, Icon.Name, _countof(Icon.Name));
        if (!ListView_GetItemPosition(hwndListView, i, &Icon.Place))
            continue;
        Icon.Placed = Icon.Place;
        pLayout->Icons.Add(Icon);
    }
}

static IStream *OpenIconLayouts(DWORD grfMode)
{
    return SHOpenRegStream2W(HKEY_CURRENT_USER, REGSTR_PATH_EXPLORER L"\\Streams\\Desktop", L"IconLayouts", grfMode);
}

static BOOL ReadLayoutData(IStream *pStream, void *pv, ULONG cb)
{
    ULONG cbRead = 0;

    return SUCCEEDED(pStream->Read(pv, cb, &cbRead)) && cbRead == cb;
}

static BOOL ReadIconLayout(IStream *pStream, DESKTOP_ICON_LAYOUT *pLayout)
{
    DESKTOP_WORK_AREAS *pMonitors = &pLayout->Monitors;
    DWORD nIcons, cchName;

    if (!ReadLayoutData(pStream, pMonitors, sizeof(*pMonitors)) || !ReadLayoutData(pStream, &nIcons, sizeof(nIcons)) ||
        pMonitors->Count == 0 || pMonitors->Count > _countof(pMonitors->Areas) || nIcons > ICON_LAYOUT_ICONS_MAX)
    {
        return FALSE;
    }
    for (UINT i = 0; i < pMonitors->Count; i++)
        pMonitors->Devices[i][_countof(pMonitors->Devices[i]) - 1] = UNICODE_NULL;
    while (nIcons--)
    {
        DESKTOP_ICON Icon;

        if (!ReadLayoutData(pStream, &cchName, sizeof(cchName)) || cchName >= _countof(Icon.Name) ||
            !ReadLayoutData(pStream, Icon.Name, cchName * sizeof(WCHAR)) ||
            !ReadLayoutData(pStream, &Icon.Place, sizeof(Icon.Place)) ||
            !ReadLayoutData(pStream, &Icon.Placed, sizeof(Icon.Placed)))
        {
            return FALSE;
        }
        Icon.Name[cchName] = UNICODE_NULL;
        if (!pLayout->Icons.Add(Icon))
            return FALSE;
    }
    return TRUE;
}

/* Explorer can end while a monitor is away */
void CDesktopBrowser::_StoreIconLayouts()
{
    const DWORD Header[] = { ICON_LAYOUTS_SIGNATURE, (DWORD)min(m_IconLayouts.GetSize(), ICON_LAYOUTS_MAX) };
    CComPtr<IStream> pStream;
    HRESULT hr;

    if (!m_bIconLayoutsLoaded || m_WorkAreas.Count == 0)
        return;
    pStream.Attach(OpenIconLayouts(STGM_WRITE | STGM_CREATE));
    if (!pStream)
        return;
    hr = pStream->Write(Header, sizeof(Header), NULL);
    for (DWORD iLayout = 0; SUCCEEDED(hr) && iLayout < Header[1]; iLayout++)
    {
        const DESKTOP_ICON_LAYOUT *pLayout = m_IconLayouts[iLayout];
        const DWORD nIcons = min(pLayout->Icons.GetSize(), ICON_LAYOUT_ICONS_MAX);

        hr = pStream->Write(&pLayout->Monitors, sizeof(pLayout->Monitors), NULL);
        if (SUCCEEDED(hr))
            hr = pStream->Write(&nIcons, sizeof(nIcons), NULL);
        for (DWORD i = 0; SUCCEEDED(hr) && i < nIcons; i++)
        {
            const DESKTOP_ICON &Icon = pLayout->Icons[i];
            const DWORD cchName = lstrlenW(Icon.Name);
            const POINT Placed = { Icon.Placed.x - m_WorkAreas.Areas[0].left, Icon.Placed.y - m_WorkAreas.Areas[0].top };

            hr = pStream->Write(&cchName, sizeof(cchName), NULL);
            if (SUCCEEDED(hr) && cchName)
                hr = pStream->Write(Icon.Name, cchName * sizeof(WCHAR), NULL);
            if (SUCCEEDED(hr))
                hr = pStream->Write(&Icon.Place, sizeof(Icon.Place), NULL);
            if (SUCCEEDED(hr))
                hr = pStream->Write(&Placed, sizeof(Placed), NULL);
        }
    }
}

/* Not before the first change of the monitors: until the view has placed its icons they would all count as moved */
void CDesktopBrowser::_LoadIconLayouts()
{
    CComPtr<IStream> pStream;
    DWORD Header[2];

    ATLASSERT(!m_bIconLayoutsLoaded && m_WorkAreas.Count);
    m_bIconLayoutsLoaded = TRUE;
    pStream.Attach(OpenIconLayouts(STGM_READ));
    if (!pStream || !ReadLayoutData(pStream, Header, sizeof(Header)) || Header[0] != ICON_LAYOUTS_SIGNATURE ||
        Header[1] > ICON_LAYOUTS_MAX)
    {
        return;
    }
    while (Header[1]--)
    {
        DESKTOP_ICON_LAYOUT *pLayout = new DESKTOP_ICON_LAYOUT;

        if (!pLayout)
            return;
        if (!ReadIconLayout(pStream, pLayout) || _FindIconLayout(&pLayout->Monitors) || !m_IconLayouts.Add(pLayout))
        {
            delete pLayout;
            return;
        }
        for (INT i = 0; i < pLayout->Icons.GetSize(); i++)
        {
            pLayout->Icons[i].Placed.x += m_WorkAreas.Areas[0].left;
            pLayout->Icons[i].Placed.y += m_WorkAreas.Areas[0].top;
        }
    }
}

/* An icon the user moved while a monitor was away stays where the user put it */
void CDesktopBrowser::_ForgetMovedIcons(HWND hwndListView)
{
    const INT nCount = ListView_GetItemCount(hwndListView);

    for (INT iLayout = 0; iLayout < m_IconLayouts.GetSize(); iLayout++)
    {
        CSimpleArray<DESKTOP_ICON> &Icons = m_IconLayouts[iLayout]->Icons;

        for (INT i = 0; i < nCount; i++)
        {
            const INT iIcon = FindIcon(Icons, hwndListView, i);
            POINT pt;

            if (iIcon >= 0 && ListView_GetItemPosition(hwndListView, i, &pt) &&
                (pt.x != Icons[iIcon].Placed.x || pt.y != Icons[iIcon].Placed.y))
            {
                Icons.RemoveAt(iIcon);
            }
        }
    }
}

void CDesktopBrowser::_NoteIconPlaces(HWND hwndListView)
{
    const INT nCount = ListView_GetItemCount(hwndListView);

    for (INT iLayout = 0; iLayout < m_IconLayouts.GetSize(); iLayout++)
    {
        CSimpleArray<DESKTOP_ICON> &Icons = m_IconLayouts[iLayout]->Icons;

        for (INT i = 0; i < nCount; i++)
        {
            const INT iIcon = FindIcon(Icons, hwndListView, i);

            if (iIcon >= 0)
                ListView_GetItemPosition(hwndListView, i, &Icons[iIcon].Placed);
        }
    }
}

/* Icons of the main display go to the one that is main now, and those of the display that became main to the one that
 * was, or to a free place when that one left. The others stay on their monitor, and those of a monitor that left go to
 * the main display until it returns */
void CDesktopBrowser::_MoveIcons(HWND hwndListView, const DESKTOP_WORK_AREAS *pNew)
{
    const INT nCount = ListView_GetItemCount(hwndListView);
    const BOOL bSameMonitors = SameMonitors(&m_WorkAreas, pNew);
    const DESKTOP_ICON_LAYOUT *pLayout = NULL;
    CSimpleArray<POINT> Places, Taken;

    if (::GetWindowLongPtrW(hwndListView, GWL_STYLE) & LVS_AUTOARRANGE)
    {
        ListView_Arrange(hwndListView, LVA_DEFAULT);
        return;
    }
    if (!bSameMonitors)
    {
        _SaveIconLayout(hwndListView);
        pLayout = _FindIconLayout(pNew);
    }
    for (INT i = 0; i < nCount; i++)
    {
        POINT pt = {};

        ListView_GetItemPosition(hwndListView, i, &pt);
        if (!Places.Add(pt))
            return;
    }
    for (INT iPass = 0; iPass < 2; iPass++)
    {
        for (INT i = 0; i < nCount; i++)
        {
            UINT iOld, iNew = 0;
            BOOL bLeft = FALSE, bFree = FALSE;
            POINT pt = Places[i];

            for (iOld = 0; iOld < m_WorkAreas.Count && !PtInRect(&m_WorkAreas.Areas[iOld], pt); iOld++);
            if (iOld == m_WorkAreas.Count)
                iOld = 0;
            if (bSameMonitors)
            {
                iOld = 0;
            }
            else
            {
                iNew = FindMonitor(pNew, m_WorkAreas.Devices[iOld]);
                bLeft = iNew == pNew->Count;
                if (iOld != 0 && iNew == 0)
                {
                    iNew = FindMonitor(pNew, m_WorkAreas.Devices[0]);
                    bLeft = bFree = iNew == pNew->Count;
                }
                if (iOld == 0 || bLeft)
                    iNew = 0;
            }
            if (bLeft != (iPass == 1))
                continue;
            pt.x += pNew->Areas[iNew].left - m_WorkAreas.Areas[iOld].left;
            pt.y += pNew->Areas[iNew].top - m_WorkAreas.Areas[iOld].top;
            const INT iIcon = pLayout ? FindIcon(pLayout->Icons, hwndListView, i) : -1;
            if (iIcon >= 0)
                pt = PlaceFromLayout(pLayout, pLayout->Icons[iIcon].Place, pNew);
            for (INT j = 0; bLeft && iIcon < 0 && j < Taken.GetSize(); j++)
            {
                const DWORD dwSpacing = ListView_GetItemSpacing(hwndListView, FALSE);

                /* The view gives an icon outside the work areas a free place */
                if (bFree || (abs(Taken[j].x - pt.x) < LOWORD(dwSpacing) && abs(Taken[j].y - pt.y) < HIWORD(dwSpacing)))
                {
                    pt.x = pt.y = -MAXSHORT;
                    break;
                }
            }
            if (pt.x != -MAXSHORT)
                Taken.Add(pt);
            ::SendMessageW(hwndListView, LVM_SETITEMPOSITION32, i, (LPARAM)&pt);
        }
    }
}

HRESULT CDesktopBrowser::_Resize()
{
    DESKTOP_WORK_AREAS WorkAreas = {};
    RECT rcNewSize;
    HWND hwndListView = FindWindowExW(m_hWndShellView, NULL, WC_LISTVIEW, NULL);

    if (GetSystemMetrics(SM_CMONITORS) > 1)
    {
        SetRect(&rcNewSize,
                GetSystemMetrics(SM_XVIRTUALSCREEN),
                GetSystemMetrics(SM_YVIRTUALSCREEN),
                GetSystemMetrics(SM_XVIRTUALSCREEN) + GetSystemMetrics(SM_CXVIRTUALSCREEN),
                GetSystemMetrics(SM_YVIRTUALSCREEN) + GetSystemMetrics(SM_CYVIRTUALSCREEN));
    }
    else
    {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &rcNewSize, 0);
    }
    EnumDisplayMonitors(NULL, NULL, CollectWorkArea, (LPARAM)&WorkAreas);
    for (UINT i = 0; i < WorkAreas.Count; i++)
        OffsetRect(&WorkAreas.Areas[i], -rcNewSize.left, -rcNewSize.top);

    if (hwndListView)
    {
        if (m_WorkAreas.Count && WorkAreas.Count)
        {
            if (!m_bIconLayoutsLoaded && !SameMonitors(&m_WorkAreas, &WorkAreas))
                _LoadIconLayouts();
            _ForgetMovedIcons(hwndListView);
        }
        if (WorkAreas.Count > 1)
            ::SendMessageW(hwndListView, LVM_SETWORKAREAS, WorkAreas.Count, (LPARAM)WorkAreas.Areas);
        else
            ::SendMessageW(hwndListView, LVM_SETWORKAREAS, 0, 0);
        if (m_WorkAreas.Count && WorkAreas.Count)
        {
            _MoveIcons(hwndListView, &WorkAreas);
            _NoteIconPlaces(hwndListView);
        }
        if (WorkAreas.Count)
            m_WorkAreas = WorkAreas;
    }
    ::MoveWindow(m_hWnd, rcNewSize.left, rcNewSize.top, rcNewSize.right - rcNewSize.left, rcNewSize.bottom - rcNewSize.top, TRUE);
    if (m_bRaised)
        ::MoveWindow(m_hWndRaised, rcNewSize.left, rcNewSize.top, rcNewSize.right - rcNewSize.left, rcNewSize.bottom - rcNewSize.top, TRUE);
    ::MoveWindow(m_hWndShellView, 0, 0, rcNewSize.right - rcNewSize.left, rcNewSize.bottom - rcNewSize.top, TRUE);
    return S_OK;
}

static BOOL CALLBACK FindCoveringWindow(HWND hwnd, LPARAM lParam)
{
    MONITORINFO MonitorInfo = { sizeof(MonitorInfo) };
    DWORD ExStyle = (DWORD)::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    DWORD Cloaked = 0;
    RECT rc, rcUnion;

    if (!(ExStyle & WS_EX_TOPMOST) || (ExStyle & WS_EX_TRANSPARENT) || !::IsWindowVisible(hwnd) || ::IsIconic(hwnd))
        return TRUE;
    if ((::GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_MINIMIZEBOX) && ::IsWindowEnabled(hwnd) && !::IsHungAppWindow(hwnd))
        return TRUE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked))) && Cloaked)
        return TRUE;
    if (!::GetWindowRect(hwnd, &rc) ||
        !::GetMonitorInfoW(::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &MonitorInfo))
    {
        return TRUE;
    }
    if (!::UnionRect(&rcUnion, &rc, &MonitorInfo.rcMonitor) || !::EqualRect(&rcUnion, &rc))
        return TRUE;

    *(BOOL *)lParam = TRUE;
    return FALSE;
}

LRESULT CALLBACK CDesktopBrowser::s_RaisedWndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    CDesktopBrowser *pThis = (CDesktopBrowser *)::GetWindowLongPtrW(hwnd, 0);

    switch (uMsg)
    {
        case WM_DESTROY:
            ::RemovePropW(hwnd, L"NonRudeHWND");
            ::RemovePropW(hwnd, L"DesktopWindow");
            break;

        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED)
                ::ShowWindow(hwnd, SW_RESTORE);
            return 0;

        case WM_SETFOCUS:
        case WM_ERASEBKGND:
        case WM_COMMAND:
        case WM_NOTIFY:
        case WM_CLOSE:
            if (pThis)
                return ::SendMessageW(pThis->m_hWnd, uMsg, wParam, lParam);
            break;
    }

    if (uMsg >= WM_USER && pThis)
        return ::SendMessageW(pThis->m_hWnd, uMsg, wParam, lParam);
    return ::DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

BOOL CDesktopBrowser::_EnsureRaisedDesktop()
{
    if (m_hWndRaised)
        return TRUE;

    m_hWndRaised = ::SHCreateWorkerWindowW(s_RaisedWndProc, NULL, WS_EX_TOOLWINDOW, WS_POPUP | WS_CLIPCHILDREN, NULL,
                                           (LONG_PTR)this);
    if (!m_hWndRaised)
        return FALSE;

    ::SetPropW(m_hWndRaised, L"NonRudeHWND", (HANDLE)TRUE);
    ::SetPropW(m_hWndRaised, L"DesktopWindow", (HANDLE)TRUE);
    return TRUE;
}

void CDesktopBrowser::_SwapParents(HWND hwndFrom, HWND hwndTo)
{
    HWND hwndChild = ::GetWindow(hwndFrom, GW_CHILD);

    while (hwndChild)
    {
        HWND hwndNext = ::GetWindow(hwndChild, GW_HWNDNEXT);
        ::SetParent(hwndChild, hwndTo);
        hwndChild = hwndNext;
    }
}

void CDesktopBrowser::_Raise(BOOL bRaise)
{
    const UINT uFlags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    BOOL bCovered = FALSE;
    RECT rc;

    if (bRaise == m_bRaised)
        return;

    if (!bRaise)
    {
        _SwapParents(m_hWndRaised, m_hWnd);
        ::ShowWindow(m_hWndRaised, SW_HIDE);
        ::SetWindowPos(m_hWndRaised, HWND_NOTOPMOST, 0, 0, 0, 0, uFlags);
        m_bRaised = FALSE;
        return;
    }

    HWND hwndPopup = ::GetLastActivePopup(m_hWnd);
    if (hwndPopup != m_hWnd)
    {
        ::SetForegroundWindow(hwndPopup);
        return;
    }
    if (!_EnsureRaisedDesktop())
        return;

    /* Windows 11 leaves a topmost full-screen window that cannot be minimized over the desktop */
    EnumWindows(FindCoveringWindow, (LPARAM)&bCovered);
    _SwapParents(m_hWnd, m_hWndRaised);
    ::GetWindowRect(m_hWnd, &rc);
    ::SetWindowPos(m_hWndRaised, bCovered ? HWND_TOPMOST : HWND_TOP, rc.left, rc.top, rc.right - rc.left,
                   rc.bottom - rc.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    ::SetForegroundWindow(m_hWndRaised);
    m_bRaised = TRUE;
}

LRESULT CDesktopBrowser::OnRaiseDesktop(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (lParam == 0 || lParam == 1)
        _Raise(lParam == 0);

    if (wParam)
        ::PostMessageW((HWND)wParam, TWM_DESKTOPSTATE, 0, !m_bRaised);
    else
        _NotifyTray(TWM_DESKTOPSTATE, 0, !m_bRaised);
    return 0;
}

HRESULT CDesktopBrowser::Initialize(IShellDesktopTray *ShellDesk)
{
    CComPtr<IShellFolder> psfDesktop;
    HRESULT hRet;
    hRet = SHGetDesktopFolder(&psfDesktop);
    if (FAILED_UNEXPECTEDLY(hRet))
        return hRet;

    m_Tray = ShellDesk;

    Create(NULL, NULL, szProgmanWindowName, WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, WS_EX_TOOLWINDOW);
    if (!m_hWnd)
        return E_FAIL;
    ChangeWindowMessageFilterEx(m_hWnd, WM_EXPLORER_OPEN_NEW_WINDOW, MSGFLT_ALLOW, NULL);

    DEV_BROADCAST_DEVICEINTERFACE_W Filter = { sizeof(Filter), DBT_DEVTYP_DEVICEINTERFACE };
    Filter.dbcc_classguid = GUID_DEVINTERFACE_WPD_SHELL;
    m_hPortableDeviceNotify = RegisterDeviceNotificationW(m_hWnd, &Filter, DEVICE_NOTIFY_WINDOW_HANDLE);
    m_Volumes = DesktopVolumesStart(m_hWnd);

    hRet = psfDesktop->CreateViewObject(m_hWnd, IID_PPV_ARG(IShellView, &m_ShellView));
    if (FAILED_UNEXPECTEDLY(hRet))
        return hRet;

    m_Tray->RegisterDesktopWindow(m_hWnd);
    if (FAILED_UNEXPECTEDLY(hRet))
        return hRet;

    BOOL fHideIcons = SHELL_GetSetting(SSF_HIDEICONS, fHideIcons);
    FOLDERSETTINGS fs;
    RECT rcShellView = {0,0,0,0};
    fs.ViewMode = FVM_ICON;
    fs.fFlags = FWF_DESKTOP | FWF_NOCLIENTEDGE | FWF_TRANSPARENT |
                FWF_SNAPTOGRID | (fHideIcons ? FWF_NOICONS : 0);
    hRet = m_ShellView->CreateViewWindow(NULL, &fs, (IShellBrowser *)this, &rcShellView, &m_hWndShellView);
    if (FAILED_UNEXPECTEDLY(hRet))
        return hRet;

    _Resize();

    HWND hwndListView = FindWindowExW(m_hWndShellView, NULL, WC_LISTVIEW, NULL);

    m_hAccel = LoadAcceleratorsW(shell32_hInstance, MAKEINTRESOURCEW(IDA_DESKBROWSER));
    ScheduleSlideshow();

#if 1
    /* A Windows8+ specific hack */
    ::ShowWindow(m_hWndShellView, SW_SHOW);
    ::ShowWindow(hwndListView, SW_SHOW);
#endif
    ShowWindow(SW_SHOW);
    UpdateWindow();

    if (!m_pAutomation && SUCCEEDED(CComObject<CDesktopAutomation>::CreateInstance(&m_pAutomation)))
    {
        m_pAutomation->AddRef();
        m_pAutomation->m_pBrowser = this;
    }

    if (m_pAutomation &&
        SUCCEEDED(CoCreateInstance(CLSID_ShellWindows, NULL, CLSCTX_LOCAL_SERVER,
                                   IID_PPV_ARG(IShellWindows, &m_pShellWindows))))
    {
        m_pShellWindows->Register(static_cast<IDispatch *>(static_cast<IWebBrowser2 *>(m_pAutomation)),
                                  HandleToLong(m_hWnd), SWC_DESKTOP, &m_lShellWindowsCookie);
    }

    return hRet;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetWindow(HWND *lphwnd)
{
    if (lphwnd == NULL)
        return E_POINTER;
    *lphwnd = m_hWnd;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::ContextSensitiveHelp(BOOL fEnterMode)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::InsertMenusSB(HMENU hmenuShared, LPOLEMENUGROUPWIDTHS lpMenuWidths)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::SetMenuSB(HMENU hmenuShared, HOLEMENU holemenuRes, HWND hwndActiveObject)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::RemoveMenusSB(HMENU hmenuShared)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::SetStatusTextSB(LPCOLESTR lpszStatusText)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::EnableModelessSB(BOOL fEnable)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::TranslateAcceleratorSB(LPMSG lpmsg, WORD wID)
{
    if (!::TranslateAcceleratorW(m_hWnd, m_hAccel, lpmsg))
        return S_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::BrowseObject(LPCITEMIDLIST pidl, UINT wFlags)
{
    /*
     * We should use IShellWindows interface here in order to attempt to
     * find an open shell window that shows the requested pidl and activate it
     */

    SHELLEXECUTEINFOW info = { sizeof(info) };
    info.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_NO_UI;
    info.lpVerb = L"open";
    info.lpIDList = const_cast<LPITEMIDLIST>(pidl);
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info))
        return S_OK;

    DWORD dwFlags = ((wFlags & SBSP_EXPLOREMODE) != 0) ? SH_EXPLORER_CMDLINE_FLAG_E : 0;
    return SHOpenNewFrame(ILClone(pidl), NULL, 0, dwFlags);
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetViewStateStream(DWORD grfMode, IStream **ppStrm)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetControlWindow(UINT id, HWND *lphwnd)
{
    if (lphwnd == NULL)
        return E_POINTER;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::SendControlMsg(UINT id, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *pret)
{
    if (pret == NULL)
        return E_POINTER;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::QueryActiveShellView(IShellView **ppshv)
{
    if (ppshv == NULL)
        return E_POINTER;
    *ppshv = m_ShellView;
    if (*ppshv != NULL)
        (*ppshv)->AddRef();

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::OnViewWindowActive(IShellView *ppshv)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::SetToolbarItems(LPTBBUTTON lpButtons, UINT nButtons, UINT uFlags)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::Unknown(PVOID p1, PVOID p2, PVOID p3)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetTravelLog(ITravelLog **pptl)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::ShowControlWindow(UINT id, BOOL fShow)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::IsControlWindowShown(UINT id, BOOL *pfShown)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::DisplayParseError(HRESULT hres, LPCWSTR pwszPath)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::SetNavigateState(BNSTATE bnstate)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetNavigateState(BNSTATE *pbnstate)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::UpdateWindowList()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::UpdateBackForwardState()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::SetFlags(DWORD dwFlags, DWORD dwFlagMask)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetFlags(DWORD *pdwFlags)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetPidl(PIDLIST_ABSOLUTE *ppidl)
{
    return E_NOTIMPL;
}

DWORD STDMETHODCALLTYPE CDesktopBrowser::GetBrowserIndex()
{
    return 0;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetHistoryObject(IOleObject **ppole, IStream **pstm, IBindCtx **ppbc)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetPalette(HPALETTE *hpal)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::RegisterWindow(BOOL fForceRegister, int swc)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetPropertyBag(DWORD flags, REFIID riid, void **ppv)
{
    ITEMIDLIST deskpidl = {};
    return SHGetViewStatePropertyBag(&deskpidl, L"Desktop", flags | SHGVSPB_ROAM, riid, ppv);
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::SetAsDefFolderSettings()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::CreateViewWindow(IShellItem *psi, IShellView *psvNew, IShellView *psvOld, RECT *prcView, HWND *phwnd)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::QueryService(REFGUID guidService, REFIID riid, PVOID *ppv)
{
    /* FIXME - handle guidService (SID_STopLevelBrowser for IShellBrowserService etc) */
    HRESULT hr = QueryInterface(riid, ppv);
    if (FAILED(hr) && m_pAutomation && !IsEqualGUID(guidService, SID_STopLevelBrowser))
        hr = m_pAutomation->QueryInterface(riid, ppv);
    return hr;
}

HRESULT CDesktopBrowser::_GetWindowRect(RECT *prc)
{
    if (!m_hWnd || !::GetWindowRect(m_hWnd, prc))
        return E_FAIL;
    return S_OK;
}

HRESULT CDesktopBrowser::_AllocEmpty(BSTR *pbstr)
{
    *pbstr = SysAllocString(L"");
    return *pbstr ? S_FALSE : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GoBack()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GoForward()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GoHome()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GoSearch()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::Navigate(BSTR URL, VARIANT *Flags, VARIANT *TargetFrameName,
                                                    VARIANT *PostData, VARIANT *Headers)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::Refresh()
{
    if (m_ShellView)
        m_ShellView->Refresh();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::Refresh2(VARIANT *Level)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::Stop()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Application(IDispatch **ppDisp)
{
    if (!ppDisp)
        return E_POINTER;
    *ppDisp = NULL;
    if (!m_pAutomation)
        return E_FAIL;
    return m_pAutomation->QueryInterface(IID_PPV_ARG(IDispatch, ppDisp));
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Parent(IDispatch **ppDisp)
{
    return get_Application(ppDisp);
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Container(IDispatch **ppDisp)
{
    if (!ppDisp)
        return E_POINTER;
    *ppDisp = NULL;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Document(IDispatch **ppDisp)
{
    if (!ppDisp)
        return E_POINTER;
    *ppDisp = NULL;
    if (!m_ShellView)
        return E_FAIL;
    return m_ShellView->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, ppDisp));
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_TopLevelContainer(VARIANT_BOOL *pBool)
{
    if (!pBool)
        return E_POINTER;
    *pBool = VARIANT_TRUE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Type(BSTR *Type)
{
    if (!Type)
        return E_POINTER;
    *Type = NULL;
    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Left(LONG *pl)
{
    RECT rc;
    if (!pl)
        return E_POINTER;
    HRESULT hr = _GetWindowRect(&rc);
    if (SUCCEEDED(hr))
        *pl = rc.left;
    return hr;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Left(LONG Left)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Top(LONG *pl)
{
    RECT rc;
    if (!pl)
        return E_POINTER;
    HRESULT hr = _GetWindowRect(&rc);
    if (SUCCEEDED(hr))
        *pl = rc.top;
    return hr;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Top(LONG Top)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Width(LONG *pl)
{
    RECT rc;
    if (!pl)
        return E_POINTER;
    HRESULT hr = _GetWindowRect(&rc);
    if (SUCCEEDED(hr))
        *pl = rc.right - rc.left;
    return hr;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Width(LONG Width)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Height(LONG *pl)
{
    RECT rc;
    if (!pl)
        return E_POINTER;
    HRESULT hr = _GetWindowRect(&rc);
    if (SUCCEEDED(hr))
        *pl = rc.bottom - rc.top;
    return hr;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Height(LONG Height)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_LocationName(BSTR *LocationName)
{
    if (!LocationName)
        return E_POINTER;
    return _AllocEmpty(LocationName);
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_LocationURL(BSTR *LocationURL)
{
    if (!LocationURL)
        return E_POINTER;
    return _AllocEmpty(LocationURL);
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Busy(VARIANT_BOOL *pBool)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::Quit()
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::ClientToWindow(int *pcx, int *pcy)
{
    RECT rcWindow, rcClient;

    if (!pcx || !pcy)
        return E_POINTER;
    if (!m_hWndShellView || !::GetWindowRect(m_hWnd, &rcWindow) || !::GetClientRect(m_hWndShellView, &rcClient))
        return E_FAIL;
    *pcx += (rcWindow.right - rcWindow.left) - (rcClient.right - rcClient.left);
    *pcy += (rcWindow.bottom - rcWindow.top) - (rcClient.bottom - rcClient.top);
    return S_OK;
}

int CDesktopBrowser::_FindProperty(BSTR Property)
{
    for (int i = 0; i < m_PropertyNames.GetSize(); i++)
    {
        if (!wcscmp(m_PropertyNames[i] ? (BSTR)m_PropertyNames[i] : L"", Property ? Property : L""))
            return i;
    }
    return -1;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::PutProperty(BSTR Property, VARIANT vtValue)
{
    int i = _FindProperty(Property);
    if (i < 0)
    {
        if (!m_PropertyNames.Add(CComBSTR(Property ? Property : L"")))
            return E_OUTOFMEMORY;
        if (!m_PropertyValues.Add(CComVariant()))
        {
            m_PropertyNames.RemoveAt(m_PropertyNames.GetSize() - 1);
            return E_OUTOFMEMORY;
        }
        i = m_PropertyValues.GetSize() - 1;
    }
    return m_PropertyValues[i].Copy(&vtValue);
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::GetProperty(BSTR Property, VARIANT *pvtValue)
{
    if (!pvtValue)
        return E_POINTER;
    VariantInit(pvtValue);
    int i = _FindProperty(Property);
    if (i < 0)
        return S_OK;
    return VariantCopy(pvtValue, &m_PropertyValues[i]);
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Name(BSTR *Name)
{
    WCHAR szName[MAX_PATH];

    if (!Name)
        return E_POINTER;
    *Name = NULL;
    if (!LoadStringW(shell32_hInstance, IDS_FILE_EXPLORER, szName, _countof(szName)))
        return HRESULT_FROM_WIN32(GetLastError());
    *Name = SysAllocString(szName);
    return *Name ? S_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_HWND(SHANDLE_PTR *pHWND)
{
    if (!pHWND)
        return E_POINTER;
    *pHWND = HandleToLong(m_hWnd);
    return *pHWND ? S_OK : E_UNEXPECTED;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_FullName(BSTR *FullName)
{
    WCHAR szPath[MAX_PATH];

    if (!FullName)
        return E_POINTER;
    *FullName = NULL;
    if (!GetModuleFileNameW(NULL, szPath, _countof(szPath)))
        return HRESULT_FROM_WIN32(GetLastError());
    *FullName = SysAllocString(szPath);
    return *FullName ? S_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Path(BSTR *Path)
{
    WCHAR szPath[MAX_PATH];

    if (!Path)
        return E_POINTER;
    *Path = NULL;
    if (!GetModuleFileNameW(NULL, szPath, _countof(szPath)))
        return HRESULT_FROM_WIN32(GetLastError());
    PathRemoveFileSpecW(szPath);
    PathAddBackslashW(szPath);
    *Path = SysAllocString(szPath);
    return *Path ? S_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Visible(VARIANT_BOOL *pBool)
{
    if (!pBool)
        return E_POINTER;
    *pBool = VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Visible(VARIANT_BOOL Value)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_StatusBar(VARIANT_BOOL *pBool)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_StatusBar(VARIANT_BOOL Value)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_StatusText(BSTR *StatusText)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_StatusText(BSTR StatusText)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_ToolBar(int *Value)
{
    if (!Value)
        return E_POINTER;
    *Value = 0;
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_ToolBar(int Value)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_MenuBar(VARIANT_BOOL *Value)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_MenuBar(VARIANT_BOOL Value)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_FullScreen(VARIANT_BOOL *pbFullScreen)
{
    if (!pbFullScreen)
        return E_POINTER;
    *pbFullScreen = VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_FullScreen(VARIANT_BOOL bFullScreen)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::Navigate2(VARIANT *URL, VARIANT *Flags, VARIANT *TargetFrameName,
                                                     VARIANT *PostData, VARIANT *Headers)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::QueryStatusWB(OLECMDID cmdID, OLECMDF *pcmdf)
{
    if (pcmdf)
        *pcmdf = (OLECMDF)0;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::ExecWB(OLECMDID cmdID, OLECMDEXECOPT cmdexecopt,
                                                  VARIANT *pvaIn, VARIANT *pvaOut)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::ShowBrowserBar(VARIANT *pvaClsid, VARIANT *pvarShow, VARIANT *pvarSize)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_ReadyState(READYSTATE *plReadyState)
{
    if (!plReadyState)
        return E_POINTER;
    *plReadyState = READYSTATE_UNINITIALIZED;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Offline(VARIANT_BOOL *pbOffline)
{
    if (!pbOffline)
        return E_POINTER;
    *pbOffline = VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Offline(VARIANT_BOOL bOffline)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Silent(VARIANT_BOOL *pbSilent)
{
    if (!pbSilent)
        return E_POINTER;
    *pbSilent = VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Silent(VARIANT_BOOL bSilent)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_RegisterAsBrowser(VARIANT_BOOL *pbRegister)
{
    if (!pbRegister)
        return E_POINTER;
    *pbRegister = VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_RegisterAsBrowser(VARIANT_BOOL bRegister)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_RegisterAsDropTarget(VARIANT_BOOL *pbRegister)
{
    if (!pbRegister)
        return E_POINTER;
    *pbRegister = VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_RegisterAsDropTarget(VARIANT_BOOL bRegister)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_TheaterMode(VARIANT_BOOL *pbRegister)
{
    if (!pbRegister)
        return E_POINTER;
    *pbRegister = VARIANT_FALSE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_TheaterMode(VARIANT_BOOL bRegister)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_AddressBar(VARIANT_BOOL *Value)
{
    if (!Value)
        return E_POINTER;
    *Value = VARIANT_FALSE;
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_AddressBar(VARIANT_BOOL Value)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::get_Resizable(VARIANT_BOOL *Value)
{
    if (!Value)
        return E_POINTER;
    *Value = VARIANT_FALSE;
    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDesktopBrowser::put_Resizable(VARIANT_BOOL Value)
{
    return E_NOTIMPL;
}

LRESULT CDesktopBrowser::_NotifyTray(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    HWND hWndTray;
    HRESULT hRet;

    hRet = m_Tray->GetTrayWindow(&hWndTray);
    if (SUCCEEDED(hRet))
        ::PostMessageW(hWndTray, uMsg, wParam, lParam);

    return 0;
}

LRESULT CDesktopBrowser::OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    switch (LOWORD(wParam))
    {
        case FCIDM_DESKBROWSER_CLOSE:
            return _NotifyTray(TWM_DOEXITWINDOWS, 0, 0);
        case FCIDM_DESKBROWSER_FOCUS:
            if (GetKeyState(VK_SHIFT))
                return _NotifyTray(TWM_CYCLEFOCUS, 1, 0xFFFFFFFF);
            else
                return _NotifyTray(TWM_CYCLEFOCUS, 1, 1);
        case FCIDM_DESKBROWSER_SEARCH:
            SHFindFiles(NULL, NULL);
            break;
        case FCIDM_DESKBROWSER_REFRESH:
            if (m_ShellView)
                m_ShellView->Refresh();
            break;
        default:
            if (IsDesktopBrowserForwardShellViewCmd(LOWORD(wParam)) && m_hWndShellView)
                return SendMessageW(m_hWndShellView, uMsg, wParam, lParam);
            break;
    }
    return 0;
}


LRESULT CDesktopBrowser::OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    return (LRESULT)PaintDesktop((HDC)wParam);
}

LRESULT CDesktopBrowser::OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (wParam == SIZE_MINIMIZED)
    {
        /* Hey, we're the desktop!!! */
        ::ShowWindow(m_hWnd, SW_RESTORE);
    }

    ::InvalidateRect(m_hWndShellView, NULL, TRUE);

    return 0;
}

LRESULT CDesktopBrowser::OnSettingChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (uMsg == WM_SETTINGCHANGE /* == WM_WININICHANGE */ &&
        lstrcmpiW((LPCWSTR)lParam, L"Environment") == 0)
    {
        LPVOID lpEnvironment;
        RegenerateUserEnvironment(&lpEnvironment, TRUE);
    }
    SHSettingsChanged((LPCVOID)wParam, (PCWSTR)lParam); // Invalidate cached restrictions

    if (uMsg == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA && m_hWndShellView != NULL)
    {
        _Resize();
    }
    if (uMsg == WM_SETTINGCHANGE && wParam == SPI_SETDESKWALLPAPER)
        ScheduleSlideshow();

    if (m_hWndShellView)
    {
        /* Forward the message */
        ::SendMessageW(m_hWndShellView, uMsg, wParam, lParam);
    }

    return 0;
}

LRESULT CDesktopBrowser::OnDisplayChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (m_hWndShellView)
    {
        HWND hwndListView = FindWindowExW(m_hWndShellView, NULL, WC_LISTVIEW, NULL);

        _Resize();
        ::SendMessageW(m_hWndShellView, uMsg, wParam, lParam);
        if (hwndListView)
            _NoteIconPlaces(hwndListView);
        /* The wallpaper follows the monitors, what was painted before the move is out of place */
        RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    return 0;
}

LRESULT CDesktopBrowser::OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (m_lShellWindowsCookie && m_pShellWindows)
        m_pShellWindows->Revoke(m_lShellWindowsCookie);
    m_lShellWindowsCookie = 0;
    m_pShellWindows.Release();
    if (m_hPortableDeviceNotify)
    {
        UnregisterDeviceNotification(m_hPortableDeviceNotify);
        m_hPortableDeviceNotify = NULL;
    }
    DesktopVolumesStop(m_Volumes);
    m_Volumes = NULL;
    if (m_hWndRaised)
    {
        ::DestroyWindow(m_hWndRaised);
        m_hWndRaised = NULL;
        m_bRaised = FALSE;
    }
    KillTimer(TIMER_ID_SLIDESHOW);
    bHandled = FALSE;
    return 0;
}

static UINT DesktopSlideshowTick()
{
    DWORD type = REG_NONE, size = 0, enabled = 1, interval = 30 * 60 * 1000, length = sizeof(DWORD);

    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Personalization", L"Slideshow", RRF_RT_REG_MULTI_SZ, &type,
                     NULL, &size) != ERROR_SUCCESS || size < 2 * sizeof(WCHAR))
        return 0;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Personalization", L"SlideshowEnabled", RRF_RT_REG_DWORD, NULL,
                 &enabled, &length);
    length = sizeof(DWORD);
    RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Personalization\\Desktop Slideshow", L"Interval", RRF_RT_REG_DWORD,
                 NULL, &interval, &length);
    return enabled ? max(1000u, (UINT)interval) : 0;
}

void CDesktopBrowser::ScheduleSlideshow()
{
    UINT tick = DesktopSlideshowTick();

    if (tick)
        SetTimer(TIMER_ID_SLIDESHOW, tick, NULL);
    else
        KillTimer(TIMER_ID_SLIDESHOW);
}

LRESULT CDesktopBrowser::OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    CComPtr<IDesktopWallpaper> wallpaper;

    if (wParam != TIMER_ID_SLIDESHOW)
    {
        bHandled = FALSE;
        return 0;
    }
    if (SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper, NULL, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARG(IDesktopWallpaper, &wallpaper))))
        wallpaper->AdvanceSlideshow(NULL, DSD_FORWARD);
    return 0;
}

LRESULT CDesktopBrowser::OnClose(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    return _NotifyTray(TWM_DOEXITWINDOWS, 0, 0);
}

LRESULT CDesktopBrowser::OnOpenNewWindow(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    TRACE("Proxy Desktop message 1035 received.\n");
    HANDLE hData = (HANDLE)lParam;
    if (wParam)
        hData = SHMapHandle(hData, (DWORD)wParam, GetCurrentProcessId(), FILE_MAP_ALL_ACCESS, 0);
    if (hData)
        SHOnCWMCommandLine(hData);
    return 0;
}

LRESULT CDesktopBrowser::OnSetFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    ::SetFocus(m_hWndShellView);
    return 0;
}

// Message WM_DESKTOP_GET_CNOTIFY_SERVER: Get or create the change notification server.
//   wParam: BOOL bCreate; The flag whether it creates or not.
//   lParam: Ignored.
//   return: The window handle of the server window.
LRESULT CDesktopBrowser::OnGetChangeNotifyServer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    BOOL bCreate = (BOOL)wParam;
    if (bCreate && !::IsWindow(m_hwndChangeNotifyServer))
    {
        HRESULT hres = CChangeNotifyServer_CreateInstance(IID_PPV_ARG(IOleWindow, &m_ChangeNotifyServer));
        if (FAILED_UNEXPECTEDLY(hres))
            return NULL;

        hres = m_ChangeNotifyServer->GetWindow(&m_hwndChangeNotifyServer);
        if (FAILED_UNEXPECTEDLY(hres))
            return NULL;
    }
    return (LRESULT)m_hwndChangeNotifyServer;
}

// Detect DBT_DEVICEARRIVAL and DBT_DEVICEREMOVECOMPLETE
LRESULT CDesktopBrowser::OnDeviceChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (wParam != DBT_DEVICEARRIVAL && wParam != DBT_DEVICEREMOVECOMPLETE)
        return 0;

    PDEV_BROADCAST_HDR pHeader = (PDEV_BROADCAST_HDR)lParam;
    if (pHeader && pHeader->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE &&
        IsEqualGUID(((PDEV_BROADCAST_DEVICEINTERFACE_W)pHeader)->dbcc_classguid, GUID_DEVINTERFACE_WPD_SHELL))
    {
        CComHeapPtr<ITEMIDLIST> pidlDrives;
        if (SUCCEEDED(SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, &pidlDrives)))
            SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_IDLIST, pidlDrives, NULL);
        return 0;
    }

    if (DesktopVolumeInterfaceChange(m_Volumes, wParam, pHeader))
        return 0;
    if (pHeader && pHeader->dbch_devicetype == DBT_DEVTYP_VOLUME)
        return DesktopVolumeChange(wParam, (PDEV_BROADCAST_VOLUME)pHeader, &m_dwDrives);
    return 0;
}

extern VOID WINAPI ShowFolderOptionsDialog(UINT Page, BOOL Async);

LRESULT CDesktopBrowser::OnShowOptionsDlg(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    switch (wParam)
    {
        case 0:
        case 2:
        case 7:
            ShowFolderOptionsDialog((UINT)(UINT_PTR)wParam, TRUE);
            break;
        case 1:
            _NotifyTray(WM_COMMAND, TRAYCMD_TASKBAR_PROPERTIES, 0);
            break;
    }
    return 0;
}

LRESULT CDesktopBrowser::OnSaveState(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (m_ShellView && !SHRestricted(REST_NOSAVESET))
    {
        HWND hwndListView = FindWindowExW(m_hWndShellView, NULL, WC_LISTVIEW, NULL);

        m_ShellView->SaveViewState();
        if (hwndListView)
            _ForgetMovedIcons(hwndListView);
        _StoreIconLayouts();
    }
    return 0;
}

HRESULT CDesktopBrowser_CreateInstance(IShellDesktopTray *Tray, REFIID riid, void **ppv)
{
    return ShellObjectCreatorInit<CDesktopBrowser, IShellDesktopTray*>(Tray, riid, ppv);
}

/*************************************************************************
 * SHCreateDesktop            [SHELL32.200]
 *
 */
HANDLE WINAPI SHCreateDesktop(IShellDesktopTray *Tray)
{
    if (Tray == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }

    CComPtr<IShellBrowser> Browser;
    HRESULT hr = CDesktopBrowser_CreateInstance(Tray, IID_PPV_ARG(IShellBrowser, &Browser));
    if (FAILED_UNEXPECTEDLY(hr))
        return NULL;

    return static_cast<HANDLE>(Browser.Detach());
}

/*************************************************************************
 * SHCreateDesktop            [SHELL32.201]
 *
 */
BOOL WINAPI SHDesktopMessageLoop(HANDLE hDesktop)
{
    if (hDesktop == NULL)
    {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    MSG Msg;
    BOOL bRet;

    CComPtr<IShellBrowser> browser;
    CComPtr<IShellView> shellView;

    browser.Attach(static_cast<IShellBrowser*>(hDesktop));
    HRESULT hr = browser->QueryActiveShellView(&shellView);
    if (FAILED_UNEXPECTEDLY(hr))
        return FALSE;

    while ((bRet = ::GetMessageW(&Msg, NULL, 0, 0)) != 0)
    {
        if (bRet != -1)
        {
            if (shellView->TranslateAcceleratorW(&Msg) != S_OK)
            {
                ::TranslateMessage(&Msg);
                ::DispatchMessageW(&Msg);
            }
        }
    }

    return TRUE;
}

/*************************************************************************
 *  SHIsTempDisplayMode [SHELL32.724]
 *
 * Is the current display settings temporary?
 */
EXTERN_C BOOL WINAPI SHIsTempDisplayMode(VOID)
{
    TRACE("\n");

    if (GetSystemMetrics(SM_REMOTESESSION) || GetSystemMetrics(SM_REMOTECONTROL))
        return FALSE;

    DEVMODEW DevMode;
    ZeroMemory(&DevMode, sizeof(DevMode));
    DevMode.dmSize = sizeof(DevMode);

    if (!EnumDisplaySettingsW(NULL, ENUM_REGISTRY_SETTINGS, &DevMode))
        return FALSE;

    if (!DevMode.dmPelsWidth || !DevMode.dmPelsHeight)
        return FALSE;

    HDC hDC = GetDC(NULL);
    DWORD cxWidth = GetDeviceCaps(hDC, HORZRES);
    DWORD cyHeight = GetDeviceCaps(hDC, VERTRES);
    ReleaseDC(NULL, hDC);

    return (cxWidth != DevMode.dmPelsWidth || cyHeight != DevMode.dmPelsHeight);
}
