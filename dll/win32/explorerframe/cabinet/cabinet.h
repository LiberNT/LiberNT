/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     File Explorer window declarations
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#define COBJMACROS
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <exdisp.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <commctrl.h>
#include <uxtheme.h>
#include <strsafe.h>
#include <propkey.h>
#include "cabinet_res.h"

#ifndef IID_PPV_ARG
#define IID_PPV_ARG(Itype, ppType) IID_##Itype, reinterpret_cast<void **>((static_cast<Itype **>(ppType)))
#endif

#include "bands.h"

#define CABINET_CLASS L"CabinetWClass"
#define CABINET_MAX_TABS 32
#define CABINET_MAX_HISTORY 64

class CCabinetWindow;

struct CabinetViewState
{
    PIDLIST_ABSOLUTE Focus;
    int Scroll;
    BOOL HasScroll;
};

struct CabinetTab
{
    IExplorerBrowser *Browser;
    IUnknown *Site;
    DWORD EventsCookie;
    IConnectionPoint *ViewEvents;
    DWORD ViewEventsCookie;
    PIDLIST_ABSOLUTE Pidl;
    UINT NavigationPending;
    BOOL Enumerated;
    PIDLIST_ABSOLUTE History[CABINET_MAX_HISTORY];
    CabinetViewState HistoryView[CABINET_MAX_HISTORY];
    CabinetViewState PendingView;
    int HistoryCount;
    int HistoryIndex;
    WCHAR Title[MAX_PATH];
    int IconIndex;
    IWebBrowser2 *Automation;
    IShellWindows *ShellWindows;
    LONG ShellWindowsCookie;
};

enum class CabinetCommand
{
    None = 0,
    Back,
    Forward,
    Up,
    Refresh,
    NewItem,
    Cut,
    Copy,
    Paste,
    Rename,
    Delete,
    Sort,
    View,
    More,
    Details,
    Preview,
    Properties,
    NewTab,
    ViewDetails,
    ViewLarge,
    File,
    Home,
    Share,
    ViewTab,
    CopyPath,
    ToggleRibbon,
    NewFolder,
    SelectAll,
    Print,
    Count
};

HINSTANCE CabinetModule();
HRESULT CabinetSite_Create(CCabinetWindow *window, IExplorerBrowser *browser, IUnknown **site);
HRESULT CabinetAutomation_Register(CCabinetWindow *window, IExplorerBrowser *browser, IWebBrowser2 **automation,
                                   IShellWindows **windows, LONG *cookie);
void CabinetAutomation_OnNavigate(IShellWindows *windows, LONG cookie, PCIDLIST_ABSOLUTE pidl);
void CabinetAutomation_Revoke(IWebBrowser2 *automation, IShellWindows *windows, LONG cookie);

class CCabinetWindow : public ICabinetBandHost
{
public:
    CCabinetWindow();
    ~CCabinetWindow();

    HRESULT Open(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd, PCWSTR readyEvent);
    BOOL TranslateAcceleratorMessage(MSG *msg);
    HWND Hwnd() const { return m_hwnd; }
    PCIDLIST_ABSOLUTE TabLocation(IExplorerBrowser *browser);
    HRESULT NavigateBrowser(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl);

    BOOL IsReuseState(PCIDLIST_ABSOLUTE pidl);
    BOOL IsReuseTarget(PCIDLIST_ABSOLUTE pidl);
    void ActivateReuse();
    void OnNavigationPending(IExplorerBrowser *browser);
    void OnNavigationComplete(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl);
    void OnNavigationFailed(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl);
    void OnViewCreated(IExplorerBrowser *browser, IShellView *view);
    void OnSelectionChanged();
    HRESULT OnDefaultCommand(IShellView *view);
    void OnNavigationItem(IShellItem *item, BOOL newTab);
    void PaintNavigationItem(HDC dc, const RECT &rc, const NSTCCUSTOMDRAW *item);
    void OnViewEvent(DISPID dispid);

    void OnTabSelect(int index) override;
    void OnTabClose(int index) override;
    void OnTabMove(int from, int to) override;
    void OnTabMenu(int index, POINT screen) override;
    void OnNewTab() override;
    void OnAddressNavigate(PCIDLIST_ABSOLUTE pidl) override;
    void OnAddressText(LPCWSTR text) override;
    void OnAddressCancel() override;

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT OnNotify(NMHDR *header);
    void OnCreate();
    void OnSize();
    int Scale(int value) const;

    CabinetTab *ActiveTab() { return m_ActiveTab >= 0 ? &m_Tabs[m_ActiveTab] : NULL; }
    int AddTab(PCIDLIST_ABSOLUTE pidl, BOOL activate);
    void CloseTab(int index);
    void ActivateTab(int index);
    void PlaceBrowsers();
    void Navigate(PCIDLIST_ABSOLUTE pidl);
    HRESULT BrowseTab(CabinetTab *tab, PCIDLIST_ABSOLUTE pidl);
    void BeginShellCall();
    void EndShellCall();
    void RegisterTab(IExplorerBrowser *browser);
    void NotifyTabLocation(IExplorerBrowser *browser);
    void NotifyTabActivated(IExplorerBrowser *browser);
    void RevokeTab(CabinetTab *tab);
    void NavigateHistory(int delta);
    void NavigateUp();
    void SaveViewState(CabinetTab *tab);
    BOOL RestoreViewState(CabinetTab *tab);
    void SignalReady();
    void Refresh();
    void UpdateTitle(CabinetTab *tab);
    void UpdateAddress();
    void NavigateToAddress(LPCWSTR text);
    void EditAddress();
    void UpdateStatus(BOOL mouseIdle = FALSE);
    BOOL DeferSelectionUpdate();
    void CancelSelectionSize();
    void UpdateSelectionSize();
    void UpdateCommands();
    IShellView *CurrentView();
    BOOL CommandEnabled(CabinetCommand command);
    void ExecuteCommand(CabinetCommand command);
    void InvokeSelectionVerb(LPCSTR verb);
    void InvokeBackgroundVerb(LPCSTR verb);
    void ShowNewMenu();
    void ShowSortMenu();
    void ShowViewMenu();
    void SelectViewMode(UINT index);
    void ShowMoreMenu();
    BOOL ChangeViewWithWheel(IShellView *view, const MSG &msg);
    RECT MenuAnchor(CabinetCommand command);
    void LoadText(UINT id, LPWSTR buffer, int length);
    void CreateBands();
    void BuildCommandBar();
    void SelectRibbon(CabinetCommand page);
    void PaintRibbonLabels(HDC dc, const CABINET_BANDS &bands, int width);
    void DrawFooter(HDC dc, const RECT &footer);
    void CreateNavigationPane();
    void LoadNavigationRoots();
    void ReloadNavigationRoots(BOOL force = FALSE);
    void CreatePlaces();
    void PositionPlaces(int width, int top);
    void PaintPlace(UINT index, const DRAWITEMSTRUCT *draw);
    void SelectPlace(UINT index, BOOL newTab);
    static LRESULT CALLBACK PlaceProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                      UINT_PTR index, DWORD_PTR data);
    void SetNavigationBackground(COLORREF color);
    void SyncNavigationPane();
    void WatchFolder();
    void UpdateDetails();
    void ShowTabMenu(int index, POINT screen);
    void StartSearch();
    void RunPendingSearch(CabinetTab *tab);
    void RefreshAllViews();
    void SetPane(BOOL details, BOOL preview);
    void ClearPreview();
    void UpdatePreview();
    void PlacePanes();
    void ShowPreviewMessage(UINT id);
    BOOL ShowPreviewHandler(IShellItem *item, PCWSTR path);
    BOOL ShowPreviewThumbnail(IShellItem *item);
    BOOL ShowPreviewImage(PCWSTR path);
    BOOL ShowPreviewText(PCWSTR path);
    void SetPreviewBitmap(HBITMAP bitmap);
    void SyncTabs();
    void MoveTab(int from, int to);
    void FocusView();
    void RestoreFocus();
    void CycleFocus();
    void SavePlacement();
    void FitToMonitor(BOOL saved, WINDOWPLACEMENT *placement = NULL);
    void ExtendFrame();
    void RefreshGlyphs();
    void PaintBackground(HDC dc);
    void FitCommandBar(int width);
    void UpdateViewToggles();
    int CaptionButtonsWidth();
    BOOL ClientCaption();
    CABINET_BANDS MeasureBands() const
    {
        return CabinetMeasureBands(m_Style, m_TabCount, m_RibbonExpanded, GetDpiForWindow(m_hwnd));
    }

    SHELL_DESKTOP_STYLE m_Style = DesktopDefault;
    COLORREF m_AddressGlass = CLR_INVALID;
    BOOL m_HasSelection = FALSE;
    CabinetCommand m_RibbonPage = CabinetCommand::Home;
    BOOL m_RibbonExpanded = FALSE;
    HWND m_RibbonBar = NULL;
    HWND m_ToggleRibbon = NULL;
    HWND m_RefreshBar = NULL;
    RECT m_Footer = {};
    HWND m_hwnd;
    CabinetTab m_Tabs[CABINET_MAX_TABS];
    int m_TabCount;
    int m_ActiveTab;
    CCabinetTabBand *m_TabBand;
    CCabinetAddressBand *m_AddressBand;
    CCabinetSearchBox *m_SearchBox;
    HWND m_NavBar;
    HWND m_AddressEdit;
    HWND m_SearchEdit;
    HWND m_CommandBar;
    HWND m_DetailsBar;
    HWND m_ViewBar;
    HWND m_Status;
    POINT m_SelectionMousePosition;
    IShellItemArray *m_SelectionSizeView;
    ULONG m_SelectionSizeGeneration;
    int m_SelectionSizeIndex;
    int m_SelectionSizeCount;
    int m_SelectionSizeVisited;
    DWORD m_SelectionSizeLimit;
    ULONGLONG m_SelectionSize;
    BOOL m_SelectionSizeReady;
    BOOL m_SelectionSizeHaveSize;
    HWND m_DetailsIcon;
    HWND m_DetailsName;
    HWND m_DetailsList;
    HWND m_PreviewHost;
    HWND m_PreviewText;
    HWND m_PreviewImage;
    HWND m_PreviewLabel;
    HIMAGELIST m_Images[8];
    HFONT m_Font;
    HFONT m_TitleFont;
    HWND m_DetailsType;
    struct CabinetPlace
    {
        HWND Button;
        PIDLIST_ABSOLUTE Pidl;
        HICON Icon;
    };
    CabinetPlace m_Places[CAB_PLACE_COUNT] = {};
    CABINET_PLACES m_PlaceLayout = {};
    BOOL m_FavoritesExpanded = TRUE;
    BOOL m_FoldersExpanded = TRUE;
    int m_HotPlace = -1;
    INameSpaceTreeControl *m_Navigation;
    HWND m_NavigationWindow;
    IShellItem *m_NavigationRoots[8];
    UINT m_NavigationRootCount;
    UINT m_PinnedCount;
    BOOL m_QuickAccess;
    HWND m_FocusSave;
    RECT m_PanelRect;
    RECT m_ViewRect;
    int m_ViewWheelDelta;
    RECT m_PaneRect;
    BOOL m_DetailsPane;
    BOOL m_PreviewPane;
    IPreviewHandler *m_PreviewHandler;
    HBITMAP m_PreviewBitmap;
    PIDLIST_ABSOLUTE m_PreviewPidl;
    HICON m_DetailsIconHandle;
    HBITMAP m_DetailsBitmap;
    BOOL m_InHistoryNavigation;
    BOOL m_FocusViewOnNavigate;
    ULONG m_NavigationDepth;
    BOOL m_ClosePending;
    ULONG m_ChangeNotify;
    BOOL m_NavigationVisible;
    IExplorerBrowser *m_SearchBrowser;
    WCHAR m_SearchQuery[MAX_PATH];
    WCHAR m_SearchPaths[26][MAX_PATH];
    int m_SearchPathCount;
    BOOL m_SearchActive;
    WCHAR m_ReadyEvent[32];
};

HRESULT CabinetNavigation_Create(CCabinetWindow *window, IUnknown **events);
HRESULT CabinetViewEvents_Create(CCabinetWindow *window, IUnknown **events);
HRESULT Cabinet_GetDefaultFolder(PIDLIST_ABSOLUTE *pidl);
HRESULT ShellFind_StartSearch(HWND hwndView, PCWSTR *rgszPaths, SIZE_T cPaths, PCWSTR pszQuery);
HRESULT Cabinet_RunWindow(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd, PCWSTR readyEvent);
HRESULT Cabinet_OpenWindow(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd);
