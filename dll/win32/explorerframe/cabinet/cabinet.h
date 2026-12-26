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
#include "folderopen.h"
#include "folderpage.h"

#define CABINET_CLASS L"CabinetWClass"
#define CABINET_MAX_TABS 32
#define CABINET_MAX_HISTORY 64

class CDetailsJob;
class CPreviewJob;
struct CabinetDetails;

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
    FOLDER_WAIT Wait;
    CFolderOpen *Opening;
    PIDLIST_ABSOLUTE OpenPidl;
    PWSTR OpenText;
    int OpenHistory;
    BOOL OpenSelect;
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
    MapDrive,
    DisconnectDrive,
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
    HRESULT OpenPath(PCWSTR path, BOOL select, int showCmd, PCWSTR readyEvent);
    BOOL TranslateAcceleratorMessage(MSG *msg);
    HWND Hwnd() const { return m_hwnd; }
    PCIDLIST_ABSOLUTE TabLocation(IExplorerBrowser *browser);
    HRESULT NavigateBrowser(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl);

    BOOL IsReuseState(PCIDLIST_ABSOLUTE pidl);
    BOOL IsReuseTarget(PCIDLIST_ABSOLUTE pidl);
    void ActivateReuse();
    HRESULT OnNavigationPending(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl);
    void OnNavigationComplete(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl);
    void OnNavigationFailed(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl);
    void OnViewCreated(IExplorerBrowser *browser, IShellView *view);
    void ApplyViewColors(IShellView *view);
    void OnSelectionChanged();
    HRESULT OnDefaultCommand(IShellView *view);
    void OnNavigationItem(IShellItem *item, BOOL newTab);
    BOOL DrawNavigationItem(HDC dc, const RECT &rc, const NSTCCUSTOMDRAW *item);
    void ShowNavigationMenu(IShellItem *item);
    void NavigationText(HDC dc, LPCWSTR text, const RECT &rc, HFONT font, COLORREF color, UINT format);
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
    class NavigationPinDropTarget;

    void RegisterNavigationPinDrop(HWND tree);
    void RevokeNavigationPinDrop();
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT OnNotify(NMHDR *header);
    void OnCreate();
    void OnSize();
    int Scale(int value) const;

    CabinetTab *ActiveTab() { return m_ActiveTab >= 0 ? &m_Tabs[m_ActiveTab] : NULL; }
    HRESULT Create(PCWSTR readyEvent);
    void ShowFirst(int showCmd);
    void ShowPending();
    int AddTab(PCIDLIST_ABSOLUTE pidl, BOOL activate, PCWSTR path = NULL);
    void CloseTab(int index);
    void ActivateTab(int index);
    void PlaceBrowsers();
    void Navigate(PCIDLIST_ABSOLUTE pidl);
    HRESULT BrowseTab(CabinetTab *tab, PCIDLIST_ABSOLUTE pidl);
    HRESULT BrowseNow(CabinetTab *tab, PCIDLIST_ABSOLUTE pidl);
    HRESULT OpenSlowFolder(CabinetTab *tab, PCIDLIST_ABSOLUTE pidl, PCWSTR text, int history);
    BOOL BrowseHistory(CabinetTab *tab, int target, PCIDLIST_ABSOLUTE pidl);
    void StopOpening(CabinetTab *tab);
    BOOL LeaveOpening(CabinetTab *tab);
    void RetryOpening();
    void OnFolderOpened(ULONG ticket, CFolderOpen *open);
    CabinetTab *WaitingTab(ULONG ticket);
    void OpenDelayPassed();
    void UpdateFolderPage();
    PCWSTR WorkingDirectory(CabinetTab *tab, PWSTR directory);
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
    void RefreshNow();
    void UpdateTitle(CabinetTab *tab);
    BOOL OpeningName(CabinetTab *tab, PWSTR name, UINT cchName);
    void ShowOpeningName(CabinetTab *tab);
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
    void CreateNewFolder();
    void PaintStyledButton(NMTBCUSTOMDRAW *draw, const CabinetPalette &palette);
    void ShowSortMenu();
    void ShowViewMenu();
    void SelectViewMode(UINT index);
    void ShowMoreMenu();
    BOOL ChangeViewWithWheel(IShellView *view, const MSG &msg);
    RECT MenuAnchor(CabinetCommand command);
    void LoadText(UINT id, LPWSTR buffer, int length);
    void CreateBands();
    void CreateNavigationPane();
    void LoadNavigationRoots();
    void ReloadNavigationRoots();
    void ReloadNavigationPins();
    BOOL AppendNavigationRoot(IShellItem *item, SHCONTF flags);
    UINT QueryNavigationPins(IShellItem **pins, UINT limit);
    void WatchPins();
    UINT QueryNavigationDrives(IShellItem **drives, UINT limit);
    void ReloadNavigationDrives(IShellItem *changed);
    void WatchDrives();
    void SetNavigationBackground(COLORREF color);
    void SyncNavigationPane();
    void WatchFolder();
    void UpdateDetails();
    void ApplyDetails(CabinetDetails *details);
    void OnDetailsReady(CDetailsJob *job);
    void OnPreviewReady(CPreviewJob *job);
    void StartPreview(PCIDLIST_ABSOLUTE pidl, BOOL handler);
    void ShowLocalPreview(IShellItem *item);
    void CancelPaneJobs();
    void ShowPreviewLines(PCWSTR lines);
    SIZE PreviewSize();
    void ShowTabMenu(int index, POINT screen);
    void StartSearch();
    void RunPendingSearch(CabinetTab *tab);
    void RefreshAllViews();
    void SetPane(BOOL details, BOOL preview);
    void ClearPreview();
    void UpdatePreview();
    void PlacePanes();
    void PlaceStatusParts();
    void PaintStatus(HDC dc);
    static LRESULT CALLBACK StatusProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);
    void PaintDropButton(NMTBCUSTOMDRAW *draw, const CabinetPalette &palette);
    void ShowPreviewMessage(UINT id);
    BOOL ShowPreviewHandler(IShellItem *item, PCWSTR path, IStream *data);
    void SetPreviewBitmap(HBITMAP bitmap);
    void SyncTabs();
    void MoveTab(int from, int to);
    void FocusView();
    void RestoreFocus();
    void CycleFocus();
    void SavePlacement();
    void ExtendFrame();
    void UpdateWindowIcon();
    void RefreshGlyphs();
    void CreateFonts();
    void ApplyFonts();
    void UpdateFonts();
    void SizeDropButtons();
    void PaintBackground(HDC dc);
    void FitCommandBar(int width);
    void UpdateViewToggles();
    int CaptionButtonsWidth();
    BOOL ClientCaption();
    int SidebarWidth() const { return m_Spec && m_NavigationVisible ? Scale(248) : 0; }
    int TabStripHeight() const { return m_Styled && (!m_Spec || m_TabCount > 1) ? Scale(40) : 0; }
    int AddressBottom() const { return TabStripHeight() + Scale(48); }
    int CommandBottom() const { return AddressBottom() + Scale(m_Spec ? 44 : 48); }
    void PaintSidebarHead(HDC dc);
    COLORREF GlassKey();
    BOOL GlassNavigation();
    static LRESULT CALLBACK NavigationGlassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                                DWORD_PTR data);
    void SizeToolbarButtons();
    void ApplyNavigationTitles();
    BOOL NavigationDivider(UINT index) const { return index && (index == m_PinStart || index == m_LocationStart); }
    BOOL DrawPlainNavigationItem(HDC dc, const RECT &rc, const NSTCCUSTOMDRAW *item);
    BOOL NavigationMouse(HWND tree, UINT msg, WPARAM wParam, LPARAM lParam);
    void SetNavigationHot(HWND tree, HTREEITEM item, bool pin = false);
    struct PinDrop
    {
        int Index = -1;
        bool After = false;
    };
    PinDrop NavigationPinDrop(HWND tree, POINT point, int source);
    void SetPinMark(HWND tree, PinDrop mark);
    void DrawPinMark(HDC dc, const RECT &row, int index, COLORREF color);
    void CancelPinGesture();
    BOOL TrackPinGesture(UINT msg, WPARAM wParam, POINT point);
    int NavigationRoot(IShellItem *item);
    HICON NavigationIcon(int index, int image);
    void SetViewToggleSpacing();
    void FitToWorkArea();
    BOOL ShowsComputer();
    void ClearNavigationIcons();
    void OnSizeStyled();

    HWND m_hwnd;
    CabinetTab m_Tabs[CABINET_MAX_TABS];
    int m_TabCount;
    int m_ActiveTab;
    BOOL m_Styled;
    BOOL m_Spec;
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
    HIMAGELIST m_Images[9];
    HFONT m_Font;
    HFONT m_TitleFont;
    HFONT m_IconFont;
    HFONT m_StrongFont;
    HFONT m_BodyFont;
    HFONT m_CaptionFont;
    HWND m_DetailsType;
    CBackgroundJob *m_DetailsJob = NULL;
    CBackgroundJob *m_PreviewJob = NULL;
    ULONG m_PaneTicket = 0;
    PIDLIST_ABSOLUTE m_DetailsPidl = NULL;
    INameSpaceTreeControl *m_Navigation;
    HWND m_NavigationWindow;
    NavigationPinDropTarget *m_NavigationPinDrop = NULL;
    IShellItem *m_NavigationRoots[40];
    UINT m_NavigationRootCount;
    HICON m_NavigationIcons[40];
    int m_NavigationIconImages[40];
    int m_NavigationIconSize;
    struct NavigationGlassText
    {
        WCHAR Text[64];
        RECT Rc;
        HFONT Font;
        COLORREF Color;
        UINT Format;
    } m_NavigationGlassText[48];
    UINT m_NavigationGlassTextCount;
    BOOL m_NavigationGlassPrinting;
    UINT m_PinStart;
    UINT m_PinnedCount;
    UINT m_LocationStart;
    UINT m_DriveOffset;
    UINT m_DriveCount;
    BOOL m_QuickAccess;
    BOOL m_NavigationSpec;
    HTREEITEM m_NavigationHot;
    bool m_PinHot = false;
    struct PinGesture
    {
        HWND Tree;
        POINT Origin;
        RECT Bounds;
        int Source;
        bool Button;
        bool Dragging;
    } m_PinGesture = {};
    PinDrop m_PinMark;
    IContextMenu3 *m_NavigationMenu;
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
    HICON m_WindowIcons[2];
    HICON m_DetailsIconHandle;
    HBITMAP m_DetailsBitmap;
    CFolderPage m_FolderPage;
    BOOL m_BrowsingReached;
    ULONG m_OpenTicket;
    BOOL m_InHistoryNavigation;
    BOOL m_FocusViewOnNavigate;
    ULONG m_NavigationDepth;
    BOOL m_ClosePending;
    ULONG m_ChangeNotify;
    ULONG m_PinNotify;
    ULONG m_DriveNotify;
    BOOL m_NavigationVisible;
    IExplorerBrowser *m_SearchBrowser;
    WCHAR m_SearchQuery[MAX_PATH];
    WCHAR m_SearchPaths[26][MAX_PATH];
    int m_SearchPathCount;
    BOOL m_SearchActive;
    WCHAR m_ReadyEvent[32];
    int m_ShowPending;
};

HRESULT CabinetNavigation_Create(CCabinetWindow *window, IUnknown **events);
HRESULT CabinetViewEvents_Create(CCabinetWindow *window, IUnknown **events);
HRESULT Cabinet_GetDefaultFolder(PIDLIST_ABSOLUTE *pidl);
HRESULT ShellFind_StartSearch(HWND hwndView, PCWSTR *rgszPaths, SIZE_T cPaths, PCWSTR pszQuery);
HRESULT Cabinet_RunWindow(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd, PCWSTR readyEvent,
                          PCWSTR slowPath, BOOL selectSlow);
HRESULT Cabinet_OpenWindow(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd);
