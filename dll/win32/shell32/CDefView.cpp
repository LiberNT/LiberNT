/*
 *    ShellView
 *
 *    Copyright 1998,1999    <juergen.schmied@debitel.net>
 *    Copyright 2022         Russell Johnson <russell.johnson@superdark.net>
 *    Copyright 2026         Ahmed ARIF <arif.ing@outlook.com>
 *
 * This is the view visualizing the data provided by the shellfolder.
 * No direct access to data from pidls should be done from here.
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
 *
 * FIXME: CheckToolbar: handle the "new folder" and "folder up" button
 */

/*
TODO:
- When editing starts on item, set edit text to for editing value.
- Fix shell view to handle view mode popup exec.
- The background context menu should have a pidl just like foreground menus. This
   causes crashes when dynamic handlers try to use the NULL pidl.
- Reorder of columns doesn't work - might be bug in comctl32
*/

#include "precomp.h"
#include <libernt/lnttheme.h>
#include "prop.h"

#include <atlwin.h>
#include <ui/rosctrls.h>
#include <perhist.h>
#include <vssym32.h>
#include <shdispid.h>
#include <libernt/dwmsettings.h>
#include <shellframe.h>

WINE_DEFAULT_DEBUG_CHANNEL(shell);

static const WCHAR ExplorerContentBackdropOwner[] =
    L"LiberNT.Shell.ExplorerContentBackdropOwner";

// It would be easier to allocate these from 1 and up but the original code used the entire
// FCIDM_SHVIEWFIRST..FCIDM_SHVIEWLAST range when dealing with IContextMenu and to avoid
// breaking anything relying on this we will allocate our ranges from the end instead.
enum  {
    DEFVIEW_ARRANGESORT_MAXENUM = 9, // Limit the number of the visible columns we will display in the submenu
    DEFVIEW_ARRANGESORT_MAX = DEFVIEW_ARRANGESORT_MAXENUM + 1, // Reserve one extra for the current sort-by column
    DVIDM_ARRANGESORT_LAST = FCIDM_SHVIEWLAST,
    DVIDM_ARRANGESORT_FIRST = DVIDM_ARRANGESORT_LAST - (DEFVIEW_ARRANGESORT_MAX - 1),
    DVIDM_COMMDLG_SELECT = DVIDM_ARRANGESORT_FIRST - 1,
    DEFVIEW_CLIENT_MAX = 0x100,
    DVIDM_CLIENT_LAST = DVIDM_COMMDLG_SELECT - 1,
    DVIDM_CLIENT_FIRST = DVIDM_CLIENT_LAST - (DEFVIEW_CLIENT_MAX - 1),

    DVIDM_CONTEXTMENU_LAST = DVIDM_CLIENT_FIRST - 1,
    // FIXME: FCIDM_SHVIEWFIRST is 0 and using that with QueryContextMenu is a
    // bad idea because it hides bugs related to the ids in ici.lpVerb.
    // CONTEXT_MENU_BASE_ID acknowledges this but failed to apply the fix everywhere.
    DVIDM_CONTEXTMENU_FIRST = FCIDM_SHVIEWFIRST,
};
#undef FCIDM_SHVIEWLAST // Don't use this constant, change DVIDM_CONTEXTMENU_LAST if you need a new id.

struct LISTVIEW_SORT_INFO
{
    INT8    Direction;
    bool    bLoadedFromViewState;
    bool    bColumnIsFolderColumn;
    UINT8   Reserved; // Unused
    INT     ListColumn;
    INT     FolderColumn; // Only valid during a sorting operation

    enum { UNSPECIFIEDCOLUMN = -1 };
    void Reset()
    {
        *(UINT*)this = 0;
        ListColumn = UNSPECIFIEDCOLUMN;
    }
};

// For the context menu of the def view, the id of the items are based on 1 because we need
// to call TrackPopupMenu and let it use the 0 value as an indication that the menu was canceled
#define CONTEXT_MENU_BASE_ID 1
#define DEFVIEW_ENUM_BATCH_ITEMS 8
#define DEFVIEW_ENUM_BATCH_MS 2

struct PERSISTCOLUMNS
{
    enum { MAXCOUNT = 100 };
    static const UINT SIG = ('R' << 0) | ('O' << 8) | ('S' << 16) | (('c') << 24);
    UINT Signature;
    UINT Count;
    UINT Columns[MAXCOUNT];
};

struct PERSISTCLASSICVIEWSTATE
{
    static const UINT SIG = ('R' << 0) | ('O' << 8) | ('S' << 16) | (('c' ^ 'v' ^ 's') << 24);
    UINT Signature;
    WORD SortColId;
    INT8 SortDir;
    static const UINT VALIDFWF = FWF_AUTOARRANGE | FWF_SNAPTOGRID | FWF_NOGROUPING; // Note: The desktop applies FWF_NOICONS when appropriate
    FOLDERSETTINGS FolderSettings;
};

static UINT
GetContextMenuFlags(IShellBrowser *pSB, SFGAOF sfgao)
{
    UINT cmf = CMF_NORMAL;
    if (GetKeyState(VK_SHIFT) < 0)
        cmf |= CMF_EXTENDEDVERBS;
    if (sfgao & SFGAO_CANRENAME)
        cmf |= CMF_CANRENAME;
    HWND hwnd = NULL;
    if (pSB && SUCCEEDED(pSB->GetControlWindow(FCW_TREE, &hwnd)) && hwnd)
        cmf |= CMF_EXPLORE;
    return cmf;
}

// Convert client coordinates to listview coordinates
static void
ClientToListView(HWND hwndLV, POINT *ppt)
{
    POINT Origin = {};

    // FIXME: LVM_GETORIGIN is broken. See CORE-17266
    if (!ListView_GetOrigin(hwndLV, &Origin))
        return;

    ppt->x += Origin.x;
    ppt->y += Origin.y;
}

static HBITMAP
CreateDragIconBitmap(HIMAGELIST himl, INT iIcon, SIZE *pSize)
{
    INT cx, cy;
    if (!ImageList_GetIconSize(himl, &cx, &cy) || cx <= 0 || cy <= 0)
        return NULL;

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    DWORD *pBlack = NULL, *pWhite = NULL, *pImage = NULL;
    HDC hdc = CreateCompatibleDC(NULL);
    if (!hdc)
        return NULL;
    HBITMAP hbmBlack = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (void **)&pBlack, NULL, 0);
    HBITMAP hbmWhite = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (void **)&pWhite, NULL, 0);
    HBITMAP hbmImage = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (void **)&pImage, NULL, 0);
    if (hbmBlack && hbmWhite && hbmImage && pBlack && pWhite && pImage)
    {
        HGDIOBJ hbmOld = SelectObject(hdc, hbmBlack);
        PatBlt(hdc, 0, 0, cx, cy, BLACKNESS);
        ImageList_Draw(himl, iIcon, hdc, 0, 0, ILD_NORMAL);
        SelectObject(hdc, hbmWhite);
        PatBlt(hdc, 0, 0, cx, cy, WHITENESS);
        ImageList_Draw(himl, iIcon, hdc, 0, 0, ILD_NORMAL);
        SelectObject(hdc, hbmOld);
        GdiFlush();

        for (INT i = 0; i < cx * cy; ++i)
        {
            DWORD Black = pBlack[i], White = pWhite[i], Pixel = 0;
            INT Alpha = 0;
            for (INT Shift = 0; Shift < 24; Shift += 8)
                Alpha += 255 - (INT)((White >> Shift) & 0xFF) + (INT)((Black >> Shift) & 0xFF);
            Alpha = min(max(Alpha / 3, 0), 255);
            if (Alpha)
            {
                for (INT Shift = 0; Shift < 24; Shift += 8)
                    Pixel |= (DWORD)min((INT)((Black >> Shift) & 0xFF) * 255 / Alpha, 255) << Shift;
                Pixel |= (DWORD)Alpha << 24;
            }
            pImage[i] = Pixel;
        }
        pSize->cx = cx;
        pSize->cy = cy;
    }
    else if (hbmImage)
    {
        DeleteObject(hbmImage);
        hbmImage = NULL;
    }
    if (hbmBlack)
        DeleteObject(hbmBlack);
    if (hbmWhite)
        DeleteObject(hbmWhite);
    DeleteDC(hdc);
    return hbmImage;
}

// Helper struct to automatically cleanup the IContextMenu
// We want to explicitly reset the Site, so there are no circular references
struct MenuCleanup
{
    CComPtr<IContextMenu> &m_pCM;
    HMENU &m_hMenu;

    MenuCleanup(CComPtr<IContextMenu> &pCM, HMENU& menu)
        : m_pCM(pCM), m_hMenu(menu)
    {
    }
    ~MenuCleanup()
    {
        if (m_pCM)
        {
            IUnknown_SetSite(m_pCM, NULL);
            m_pCM.Release();
        }
        if (m_hMenu)
        {
            DestroyMenu(m_hMenu);
            m_hMenu = NULL;
        }
    }
};

static LPCWSTR GetSortColumnGlyph(IShellFolder2 *pFolder, HRESULT FoldCol)
{
    SHCOLUMNID scid;

    if (pFolder && SUCCEEDED(FoldCol) && SUCCEEDED(pFolder->MapColumnToSCID(FoldCol, &scid)) &&
        scid.fmtid == FMTID_Storage)
    {
        switch (scid.pid)
        {
            case PID_STG_NAME: return L"text_case_title_16_regular";
            case PID_STG_SIZE: return L"hard_drive_16_regular";
            case PID_STG_STORAGETYPE: return L"document_16_regular";
            case PID_STG_WRITETIME: return L"calendar_clock_16_regular";
        }
    }
    return L"arrow_sort_down_lines_16_regular";
}

static BOOL AppendMenuItem(HMENU hMenu, UINT MF, UINT Id, LPCWSTR String, SIZE_T Data = 0)
{
    MENUITEMINFOW mii;
    mii.cbSize = sizeof(mii);
    mii.fMask = MIIM_TYPE | MIIM_ID | MIIM_DATA | MIIM_STATE;
    mii.fState = MF & (MFS_CHECKED | MFS_DISABLED);
    mii.fType = MF & ~mii.fState;
    mii.wID = Id;
    mii.dwTypeData = const_cast<LPWSTR>(String);
    mii.dwItemData = Data;
    return InsertMenuItemW(hMenu, -1, TRUE, &mii);
}

static SIZE_T GetMenuItemDataById(HMENU hMenu, UINT Id)
{
    MENUITEMINFOW mii;
    mii.cbSize = FIELD_OFFSET(MENUITEMINFOW, hbmpItem);
    mii.fMask = MIIM_DATA;
    if (GetMenuItemInfoW(hMenu, Id, FALSE, &mii))
        return mii.dwItemData;
    else
        return 0;
}

static HMENU GetSubmenuByID(HMENU hmenu, UINT id)
{
    MENUITEMINFOW mii = {sizeof(mii), MIIM_SUBMENU};
    if (::GetMenuItemInfoW(hmenu, id, FALSE, &mii))
        return mii.hSubMenu;

    return NULL;
}

/* ReallyGetMenuItemID returns the id of an item even if it opens a submenu,
   GetMenuItemID returns -1 if the specified item opens a submenu */
static UINT ReallyGetMenuItemID(HMENU hmenu, int i)
{
    MENUITEMINFOW mii = {sizeof(mii), MIIM_ID};
    if (::GetMenuItemInfoW(hmenu, i, TRUE, &mii))
        return mii.wID;

    return UINT_MAX;
}

static UINT CalculateCharWidth(HWND hwnd)
{
    UINT ret = 0;
    HDC hDC = GetDC(hwnd);
    if (hDC)
    {
        HGDIOBJ hOrg = SelectObject(hDC, (HGDIOBJ)SendMessage(hwnd, WM_GETFONT, 0, 0));
        ret = GdiGetCharDimensions(hDC, NULL, NULL);
        SelectObject(hDC, hOrg);
        ReleaseDC(hwnd, hDC);
    }
    return ret;
}

static inline COLORREF GetViewColor(COLORREF Clr, UINT SysFallback)
{
    return Clr != CLR_INVALID ? Clr : GetSysColor(SysFallback);
}

static const INT HostLabelPadding = 5;

static COLORREF BlendHeaderColor(COLORREF Back, COLORREF Ink, INT Alpha)
{
    return RGB((GetRValue(Back) * (255 - Alpha) + GetRValue(Ink) * Alpha) / 255,
               (GetGValue(Back) * (255 - Alpha) + GetGValue(Ink) * Alpha) / 255,
               (GetBValue(Back) * (255 - Alpha) + GetBValue(Ink) * Alpha) / 255);
}

#define VID_Default ( *(const SHELLVIEWID*)&IID_CDefView )
extern HRESULT ShellViewIdToFolderViewMode(const SHELLVIEWID *pVid);
extern const SHELLVIEWID* FolderViewModeToShellViewId(UINT FVM);

class CDefView :
    public CWindowImpl<CDefView, CWindow, CControlWinTraits>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IShellView3,
    public IFolderView2,
    public IShellFolderView,
    public IOleCommandTarget,
    public IDropTarget,
    public IDropSource,
    public IViewObject,
    public IServiceProvider,
    public IFolderFilterSite,
    public IPersistHistory,
    public IPersistFolder,
    public IVisualProperties
{
private:
    CComPtr<IShellFolder>     m_pSFParent;
    CComPtr<IEnumIDList>      m_pEnumIDList;
    CComPtr<IShellFolder2>    m_pSF2Parent;
    CComPtr<IShellDetails>    m_pSDParent;
    CComPtr<IShellFolderViewCB> m_pShellFolderViewCB;
    CComPtr<IUnknown>         m_punkCreationCB;
    CComPtr<IFolderViewSettings> m_pViewSettings;
    CComPtr<IShellBrowser>    m_pShellBrowser;
    CComPtr<ICommDlgBrowser>  m_pCommDlgBrowser;
    CComPtr<IFolderFilter>    m_pFolderFilter;
    CComPtr<IShellFolderViewDual> m_pShellFolderViewDual;
    ClipboardViewerChain      m_ClipboardChain;
    CListView                 m_ListView;
    HFONT                     m_ListFont;
    COLORREF                  m_VisualColors[VPCF_TEXTBACKGROUND + 1];
    BOOL                      m_HeaderStyled;
    BOOL                      m_HostRowImages;
    BOOL                      m_HostRowAero = FALSE;
    BOOL                      m_AeroList = FALSE;
    BOOL                      m_HostGrid;
    BOOL                      m_HostGridTracking;
    LPARAM                    m_HostGridHot;
    BOOL                      m_FillComplete;
    INT                       m_HeaderHot;
    HIMAGELIST                m_ViewImageList;
    INT                       m_ViewImageListSlot;
    HWND                      m_hWndParent;
    FOLDERSETTINGS            m_FolderSettings;
    HMENU                     m_hMenu;                // Handle to the menu bar of the browser
    HMENU                     m_hMenuArrangeModes;    // Handle to the popup menu with the arrange modes
    HMENU                     m_hMenuViewModes;       // Handle to the popup menu with the view modes
    HMENU                     m_hContextMenu;         // Handle to the open context menu
    BOOL                      m_bmenuBarInitialized;
    UINT                      m_idClientLast;
    UINT                      m_uState;
    UINT                      m_cidl;
    PCUITEMID_CHILD          *m_apidl;
    PIDLIST_ABSOLUTE          m_pidlParent;
    HDPA                      m_LoadColumnsList;
    HDPA                      m_ListToFolderColMap;
    LISTVIEW_SORT_INFO        m_sortInfo;
    ULONG                     m_hNotify;            // Change notification handle
    HACCEL                    m_hAccel;
    DWORD                     m_dwAspects;
    DWORD                     m_dwAdvf;
    CComPtr<IAdviseSink>      m_pAdvSink;
    // for drag and drop
    CComPtr<IDataObject>      m_pSourceDataObject;
    CComPtr<IDropTarget>      m_pCurDropTarget;     // The sub-item, which is currently dragged over
    CComPtr<IDataObject>      m_pCurDataObject;     // The dragged data-object
    CComPtr<IDropTargetHelper> m_pDropTargetHelper;
    LONG                      m_iDragOverItem;      // Dragged over item's index, if m_pCurDropTarget != NULL
    UINT                      m_cScrollDelay;       // Send a WM_*SCROLL msg every 250 ms during drag-scroll
    POINT                     m_ptLastMousePos;     // Mouse position at last DragOver call
    POINT                     m_ptFirstMousePos;    // Mouse position when the drag operation started
    DWORD                     m_grfKeyState;
    //
    CComPtr<IContextMenu>     m_pCM;
    CComPtr<IContextMenu>     m_pFileMenu;

    BOOL                      m_isEditing;
    signed char               m_SpecialFolder;
    bool                      m_isFullStatusBar;
    bool                      m_ScheduledStatusbarUpdate;
    bool                      m_HasCutItems;
    bool                      m_IsComputerFolder;
    bool                      m_ComputerNeedsFinalArrange;
    struct COMPUTER_TILE
    {
        PITEMID_CHILD pidl;
        INT iconSize;
        HICON icon;
        INT drawWidth;
        INT drawHeight;
        WCHAR name[MAX_PATH];
        BOOL hasSpace;
        ULARGE_INTEGER freeBytes;
        ULARGE_INTEGER totalBytes;
    };
    CSimpleArray<COMPUTER_TILE> m_ComputerTiles;
    LVTILEVIEWINFO             m_BeforeContentLayout = {};
    bool                       m_HasExplorerTileColumns = false;
    INT                        m_ExplorerTileTypeColumn = -1;
    struct CONTENT_COLUMN
    {
        INT index;
        WCHAR label[64];
    };
    enum { ContentDate, ContentSize, ContentColumnCount };
    CONTENT_COLUMN             m_ContentColumns[ContentColumnCount] = {};
    bool                      m_ExplorerMaterialActive;
    COLORREF                  m_ExplorerMaterialBack;
    INT                       m_ExplorerMaterialOpacity;
    HWND                      m_ExplorerBackdropWindow;
    RECT                      m_ComputerFoldersHeader;
    RECT                      m_ComputerDrivesHeader;
    RECT                      m_ComputerLocationsHeader;

    CLSID m_Category;
    BOOL  m_Destroyed;
    BOOL  m_FillListIsRefresh;
    ULONG m_FillListGeneration;
    BOOL m_ChangeAddedDuringFill;
    DWORD m_dwPositionCookie;
    struct ITEM_POSITION
    {
        PITEMID_CHILD pidl;
        POINT point;
    };
    CSimpleArray<ITEM_POSITION> m_SavedItemPositions;
    SFVM_CUSTOMVIEWINFO_DATA  m_viewinfo_data;

    HICON                     m_hMyComputerIcon;

    void SetViewImageList(INT slot, HIMAGELIST icons, BOOL acquired);
    HRESULT SetViewMode(UINT mode, INT size, bool resizeIcons);
    HRESULT _MergeToolbar();
    void _MergeMenus();
    void _UnmergeMenus();
    BOOL _Sort(int Col = -1);
    HRESULT _DoFolderViewCB(UINT uMsg, WPARAM wParam, LPARAM lParam);
    HRESULT _DoNotifyCB(UINT uMsg, WPARAM wParam, LPARAM lParam);
    HRESULT _GetSnapToGrid();
    void _MoveSelectionOnAutoArrange(POINT pt);
    INT _FindInsertableIndexFromPoint(POINT pt);
    void _HandleStatusBarResize(int width);
    void _ForceStatusBarResize();
    void _DoCopyToMoveToFolder(BOOL bCopy);
    HRESULT ContinueFillList(ULONG Generation);
    void FinishFillList();
    void ClearSavedItemPositions();
    POINT GetItemPositionOrigin();
    void CaptureItemPositions();
    void ApplySavedItemPositions();
    void UpdateSavedItemPosition(INT nItem);
    void SaveItemPosition(PCUITEMID_CHILD pidl, const POINT &point);
    int AddChangedItem(PCUITEMID_CHILD pidl);
    BOOL RestoreItemPosition(INT nItem);
    void SetExactItemPosition(INT nItem, POINT *ppt);
    void MoveItemToFreeSlot(INT nItem, const POINT *desired = NULL);
    UINT GetListWorkAreas(RECT *prcAreas);
    void PlaceItemsInWorkAreas();
    HRESULT LoadItemPositions(IStream *pStream);
    HRESULT SaveItemPositions(IStream *pStream);
    void FireFolderViewEvent(DISPID dispid);
    void CancelFillList();
    bool IsComputerTileView() const;
    bool IsCabinetContentView() const;
    void ResizeContentRows();
    void UpdateExplorerTileLineCount();
    void DrawContentDetails(const NMLVCUSTOMDRAW &draw);
    UINT ComputerViewDpi() const;
    bool LoadExplorerContentMaterial();
    void ClearExplorerContentBackdrop(bool RestoreNonClient);
    void RefreshExplorerContentAppearance();
    COLORREF ComputerViewBackgroundColor() const;
    COLORREF ExplorerContentTextColor() const;
    HICON GetComputerItemIcon(PCUITEMID_CHILD pidl, INT size, INT &drawWidth, INT &drawHeight);
    const COMPUTER_TILE *GetComputerTile(PCUITEMID_CHILD pidl, INT iconSize);
    void ClearComputerTiles();
    void ArrangeComputerView();
    INT ComputerItemFromPoint(POINT point);
    void DrawComputerHeader(HDC hdc, const RECT &rect, UINT id);
    void DrawHostComputerCard(NMLVCUSTOMDRAW *pDraw, PCUITEMID_CHILD pidl);
    BOOL HostAeroLook();
    BOOL HostListLook() { return m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID && !HostAeroLook(); }
    void ArrangeAeroComputerView();
    void DrawAeroComputerHeader(HDC hdc, RECT rect, UINT id, UINT count);
    void DrawAeroComputerItem(NMLVCUSTOMDRAW *pDraw, PCUITEMID_CHILD pidl);
    void DrawAeroListItem(NMLVCUSTOMDRAW *pDraw);
    void DrawAeroListIcon(NMLVCUSTOMDRAW *pDraw);
    void DrawComputerItem(NMLVCUSTOMDRAW *pDraw);
    BOOL IsDesktop() const { return m_FolderSettings.fFlags & FWF_DESKTOP; }

    inline BOOL IsSpecialFolder(int &csidl) const
    {
        csidl = m_SpecialFolder;
        return m_SpecialFolder >= 0;
    }

public:
    CDefView();
    ~CDefView();
    void SetCreationCallback(IShellFolderViewCB *pCallback);
    HRESULT WINAPI Initialize(IShellFolder *shellFolder);
    HRESULT IncludeObject(PCUITEMID_CHILD pidl);
    HRESULT OnDefaultCommand();
    HRESULT OnStateChange(UINT uFlags);
    void UpdateStatusbar();
    void UpdateStatusbarLocation();
    void CheckToolbar();
    BOOL CreateList();
    void UpdateListColors();
    void UpdateHostHeader();
    void UpdateHostRows();
    void UpdateHostGrid();
    void ApplyHostColumnWidths();
    COLORREF HostSecondaryText();
    BOOL HostSpecLook();
    BOOL DrawHostThemedItem(HDC hdc, const RECT &Cell, UINT ItemState, BOOL Hot, COLORREF *Text);
    void DrawHostRowSelection(NMLVCUSTOMDRAW *pDraw);
    void DrawHostGridItem(NMLVCUSTOMDRAW *pDraw);
    INT HostGridItemFromPoint(POINT pt);
    void SetHostGridHot(INT item);
    static LRESULT CALLBACK HostGridProc(HWND List, UINT Msg, WPARAM wParam, LPARAM lParam, UINT_PTR Id,
                                         DWORD_PTR Data);
    void PaintHostHeader(HWND Header, HDC Target);
    void PaintHostEmptyState(HDC Target, const RECT &Client);
    static LRESULT CALLBACK HostHeaderProc(HWND Header, UINT Msg, WPARAM wParam, LPARAM lParam, UINT_PTR Id,
                                           DWORD_PTR Data);
    BOOL InitList();
    static INT CALLBACK ListViewCompareItems(LPARAM lParam1, LPARAM lParam2, LPARAM lpData);

    HRESULT MapFolderColumnToListColumn(UINT FoldCol);
    HRESULT MapListColumnToFolderColumn(UINT ListCol);
    HRESULT GetDetailsByFolderColumn(PCUITEMID_CHILD pidl, UINT FoldCol, SHELLDETAILS &sd);
    HRESULT GetDetailsByListColumn(PCUITEMID_CHILD pidl, UINT ListCol, SHELLDETAILS &sd);
    HRESULT LoadColumn(UINT FoldCol, UINT ListCol, BOOL Insert, UINT ForceWidth = 0);
    HRESULT LoadColumns(SIZE_T *pColList = NULL, UINT ColListCount = 0);
    UINT GenericFolderColumns(SIZE_T *Columns);
    UINT                      m_TemplateTypeColumn = (UINT)-1;
    BOOL                      m_TemplateColumns = FALSE;
    BOOL                      m_HostColumnWidths = FALSE;
    COLORREF                  m_HostSubitemText = CLR_INVALID;
    COLORREF                  m_HostSelectedText = CLR_INVALID;
    HFONT                     m_HostNameFont = NULL;
    INT                       m_HostSpecLook = -1;
    INT                       m_HostAeroLook = -1;
    RECT                      m_AeroHeaders[3] = {};
    UINT                      m_AeroCounts[3] = {};
    HFONT                     m_HostNameBase = NULL;
    void ColumnListChanged();
    SFGAOF GetItemAttributes(PCUITEMID_CHILD pidl, UINT Query);
    SFGAOF GetItemAttributes(int i, UINT Query);
    void RefreshGhostedState();
    PCUITEMID_CHILD _PidlByItem(int i);
    PCUITEMID_CHILD _PidlByItem(LVITEM& lvItem);
    int LV_FindItemByPidl(PCUITEMID_CHILD pidl);
    int LV_AddItem(PCUITEMID_CHILD pidl);
    BOOLEAN LV_DeleteItem(PCUITEMID_CHILD pidl);
    BOOLEAN LV_RenameItem(PCUITEMID_CHILD pidlOld, PCUITEMID_CHILD pidlNew);
    BOOL LV_UpdateItem(INT nItem, PCUITEMID_CHILD pidl);
    BOOL LV_UpdateItem(PCUITEMID_CHILD pidl);
    void LV_RefreshItem(INT iItem);
    void LV_RefreshItems();
    HRESULT FillList(BOOL IsRefreshCommand = TRUE);
    HRESULT FillFileMenu();
    HRESULT FillEditMenu();
    HRESULT FillViewMenu();
    HRESULT FillArrangeAsMenu(HMENU hmenuArrange);
    HRESULT CheckViewMode(HMENU hmenuView);
    void CheckDesktopViewMenu(HMENU hmenuView);
    void ToggleDesktopIcons();
    LRESULT DoColumnContextMenu(LRESULT lParam);
    HRESULT SelectAndPositionItem(int Idx, UINT fSVSI, POINT *ppt);
    UINT GetSelections();
    SFGAOF GetSelectionAttributes(SFGAOF Query);
    HRESULT OpenSelectedItems(PCSTR pszVerb = NULL);
    void OnDeactivate();
    void DoActivate(UINT uState);
    HRESULT drag_notify_subitem(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect);
    HRESULT InvokeContextMenuCommand(CComPtr<IContextMenu>& pCM, LPCSTR lpVerb, POINT* pt = NULL, bool TryMapVerb = false);
    HRESULT GetViewItems(UINT uFlags, CSimpleArray<PCUITEMID_CHILD> &Items);
    HRESULT FindListColumnByKey(REFPROPERTYKEY key, int *pListCol);
    void ApplyFolderFlags(DWORD dwOldFlags);
    LRESULT OnExplorerCommand(UINT uCommand, BOOL bUseSelection);
    FOLDERVIEWMODE GetDefaultViewMode();
    HRESULT GetDefaultViewStream(DWORD Stgm, IStream **ppStream);
    HRESULT LoadViewState();
    HRESULT SaveViewState(IStream *pStream);
    void UpdateFolderViewFlags();
    UINT GetItemActivateFlags();

    DWORD GetCommDlgViewFlags()
    {
        CComPtr<ICommDlgBrowser2> pcdb2;
        if (m_pCommDlgBrowser && SUCCEEDED(m_pCommDlgBrowser->QueryInterface(IID_PPV_ARG(ICommDlgBrowser2, &pcdb2))))
        {
            DWORD flags;
            if (SUCCEEDED(pcdb2->GetViewFlags(&flags)))
                return flags;
        }
        return 0;
    }

    static inline bool IsSupportedFolderViewMode(int Mode)
    {
        return Mode >= FVM_FIRST && Mode <= FVM_DETAILS; // We don't support Tile nor Thumbstrip
    }

    // *** IOleWindow methods ***
    STDMETHOD(GetWindow)(HWND *lphwnd) override;
    STDMETHOD(ContextSensitiveHelp)(BOOL fEnterMode) override;

    // *** IShellView methods ***
    STDMETHOD(TranslateAccelerator)(MSG *pmsg) override;
    STDMETHOD(EnableModeless)(BOOL fEnable) override;
    STDMETHOD(UIActivate)(UINT uState) override;
    STDMETHOD(Refresh)() override;
    STDMETHOD(CreateViewWindow)(IShellView *psvPrevious, LPCFOLDERSETTINGS pfs, IShellBrowser *psb, RECT *prcView, HWND *phWnd) override;
    STDMETHOD(DestroyViewWindow)() override;
    STDMETHOD(GetCurrentInfo)(LPFOLDERSETTINGS pfs) override;
    STDMETHOD(AddPropertySheetPages)(DWORD dwReserved, LPFNSVADDPROPSHEETPAGE pfn, LPARAM lparam) override;
    STDMETHOD(SaveViewState)() override;
    STDMETHOD(SelectItem)(PCUITEMID_CHILD pidlItem, SVSIF uFlags) override;
    STDMETHOD(GetItemObject)(UINT uItem, REFIID riid, void **ppv) override;

    // *** IShellView2 methods ***
    STDMETHOD(GetView)(SHELLVIEWID *pVid, ULONG view_type) override;
    STDMETHOD(CreateViewWindow2)(LPSV2CVW2_PARAMS view_params) override;
    STDMETHOD(HandleRename)(LPCITEMIDLIST pidl) override;
    STDMETHOD(SelectAndPositionItem)(LPCITEMIDLIST item, UINT flags, POINT *point) override;

    // *** IShellView3 methods ***
    STDMETHOD(CreateViewWindow3)(
        IShellBrowser *psb,
        IShellView *psvPrevious,
        SV3CVW3_FLAGS view_flags,
        FOLDERFLAGS mask,
        FOLDERFLAGS flags,
        FOLDERVIEWMODE mode,
        const SHELLVIEWID *view_id,
        const RECT *prcView,
        HWND *hwnd) override;

    // *** IFolderView methods ***
    STDMETHOD(GetCurrentViewMode)(UINT *pViewMode) override;
    STDMETHOD(SetCurrentViewMode)(UINT ViewMode) override;
    STDMETHOD(GetFolder)(REFIID riid, void **ppv) override;
    STDMETHOD(Item)(int iItemIndex, PITEMID_CHILD *ppidl) override;
    STDMETHOD(ItemCount)(UINT uFlags, int *pcItems) override;
    STDMETHOD(Items)(UINT uFlags, REFIID riid, void **ppv) override;
    STDMETHOD(GetSelectionMarkedItem)(int *piItem) override;
    STDMETHOD(GetFocusedItem)(int *piItem) override;
    STDMETHOD(GetItemPosition)(PCUITEMID_CHILD pidl, POINT *ppt) override;
    STDMETHOD(GetSpacing)(POINT *ppt) override;

    // *** IVisualProperties methods ***
    STDMETHOD(SetWatermark)(HBITMAP hbmp, VPWATERMARKFLAGS vpwf) override;
    STDMETHOD(SetColor)(VPCOLORFLAGS vpcf, COLORREF cr) override;
    STDMETHOD(GetColor)(VPCOLORFLAGS vpcf, COLORREF *pcr) override;
    STDMETHOD(SetItemHeight)(int cyItemInPixels) override;
    STDMETHOD(GetItemHeight)(int *cyItemInPixels) override;
    STDMETHOD(SetFont)(const LOGFONTW *plf, BOOL bRedraw) override;
    STDMETHOD(GetFont)(LOGFONTW *plf) override;
    STDMETHOD(SetTheme)(LPCWSTR pszSubAppName, LPCWSTR pszSubIdList) override;
    STDMETHOD(GetDefaultSpacing)(POINT *ppt) override;
    STDMETHOD(GetAutoArrange)() override;
    STDMETHOD(SelectItem)(int iItem, DWORD dwFlags) override;
    STDMETHOD(SelectAndPositionItems)(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, POINT *apt, DWORD dwFlags) override;

    // *** IFolderView2 methods ***
    STDMETHOD(SetGroupBy)(REFPROPERTYKEY key, BOOL ascending) override;
    STDMETHOD(GetGroupBy)(PROPERTYKEY *pkey, BOOL *ascending) override;
    STDMETHOD(SetViewProperty)(PCUITEMID_CHILD pidl, REFPROPERTYKEY propkey, REFPROPVARIANT propvar) override;
    STDMETHOD(GetViewProperty)(PCUITEMID_CHILD pidl, REFPROPERTYKEY propkey, PROPVARIANT *propvar) override;
    STDMETHOD(SetTileViewProperties)(PCUITEMID_CHILD pidl, LPCWSTR prop_list) override;
    STDMETHOD(SetExtendedTileViewProperties)(PCUITEMID_CHILD pidl, LPCWSTR prop_list) override;
    STDMETHOD(SetText)(FVTEXTTYPE type, LPCWSTR text) override;
    STDMETHOD(SetCurrentFolderFlags)(DWORD mask, DWORD flags) override;
    STDMETHOD(GetCurrentFolderFlags)(DWORD *flags) override;
    STDMETHOD(GetSortColumnCount)(int *columns) override;
    STDMETHOD(SetSortColumns)(const SORTCOLUMN *columns, int count) override;
    STDMETHOD(GetSortColumns)(SORTCOLUMN *columns, int count) override;
    STDMETHOD(GetItem)(int item, REFIID riid, void **ppv) override;
    STDMETHOD(GetVisibleItem)(int start, BOOL previous, int *item) override;
    STDMETHOD(GetSelectedItem)(int start, int *item) override;
    STDMETHOD(GetSelection)(BOOL none_implies_folder, IShellItemArray **array) override;
    STDMETHOD(GetSelectionState)(PCUITEMID_CHILD pidl, DWORD *flags) override;
    STDMETHOD(InvokeVerbOnSelection)(LPCSTR verb) override;
    STDMETHOD(SetViewModeAndIconSize)(FOLDERVIEWMODE mode, int size) override;
    STDMETHOD(GetViewModeAndIconSize)(FOLDERVIEWMODE *mode, int *size) override;
    STDMETHOD(SetGroupSubsetCount)(UINT visible_rows) override;
    STDMETHOD(GetGroupSubsetCount)(UINT *visible_rows) override;
    STDMETHOD(IsMoveInSameFolder)() override;
    STDMETHOD(DoRename)() override;

    // *** IShellFolderView methods ***
    STDMETHOD(Rearrange)(LPARAM sort) override;
    STDMETHOD(GetArrangeParam)(LPARAM *sort) override;
    STDMETHOD(ArrangeGrid)() override;
    STDMETHOD(AutoArrange)() override;
    STDMETHOD(AddObject)(PITEMID_CHILD pidl, UINT *item) override;
    STDMETHOD(GetObject)(PITEMID_CHILD *pidl, UINT item) override;
    STDMETHOD(RemoveObject)(PITEMID_CHILD pidl, UINT *item) override;
    STDMETHOD(GetObjectCount)(UINT *count) override;
    STDMETHOD(SetObjectCount)(UINT count, UINT flags) override;
    STDMETHOD(UpdateObject)(PITEMID_CHILD pidl_old, PITEMID_CHILD pidl_new, UINT *item) override;
    STDMETHOD(RefreshObject)(PITEMID_CHILD pidl, UINT *item) override;
    STDMETHOD(SetRedraw)(BOOL redraw) override;
    STDMETHOD(GetSelectedCount)(UINT *count) override;
    STDMETHOD(GetSelectedObjects)(PCUITEMID_CHILD **pidl, UINT *items) override;
    STDMETHOD(IsDropOnSource)(IDropTarget *drop_target) override;
    STDMETHOD(GetDragPoint)(POINT *pt) override;
    STDMETHOD(GetDropPoint)(POINT *pt) override;
    STDMETHOD(MoveIcons)(IDataObject *obj) override;
    STDMETHOD(SetItemPos)(PCUITEMID_CHILD pidl, POINT *pt) override;
    STDMETHOD(IsBkDropTarget)(IDropTarget *drop_target) override;
    STDMETHOD(SetClipboard)(BOOL move) override;
    STDMETHOD(SetPoints)(IDataObject *obj) override;
    STDMETHOD(GetItemSpacing)(ITEMSPACING *spacing) override;
    STDMETHOD(SetCallback)(IShellFolderViewCB *new_cb, IShellFolderViewCB **old_cb) override;
    STDMETHOD(Select)(UINT flags) override;
    STDMETHOD(QuerySupport)(UINT *support) override;
    STDMETHOD(SetAutomationObject)(IDispatch *disp) override;

    // *** IOleCommandTarget methods ***
    STDMETHOD(QueryStatus)(const GUID *pguidCmdGroup, ULONG cCmds, OLECMD prgCmds[], OLECMDTEXT *pCmdText) override;
    STDMETHOD(Exec)(const GUID *pguidCmdGroup, DWORD nCmdID, DWORD nCmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut) override;

    // *** IDropTarget methods ***
    STDMETHOD(DragEnter)(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override;
    STDMETHOD(DragOver)(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override;
    STDMETHOD(DragLeave)() override;
    STDMETHOD(Drop)(IDataObject *pDataObj, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect) override;

    // *** IDropSource methods ***
    STDMETHOD(QueryContinueDrag)(BOOL fEscapePressed, DWORD grfKeyState) override;
    STDMETHOD(GiveFeedback)(DWORD dwEffect) override;

    // *** IViewObject methods ***
    STDMETHOD(Draw)(DWORD dwDrawAspect, LONG lindex, void *pvAspect, DVTARGETDEVICE *ptd,
                                           HDC hdcTargetDev, HDC hdcDraw, LPCRECTL lprcBounds, LPCRECTL lprcWBounds,
                                           BOOL (STDMETHODCALLTYPE *pfnContinue)(ULONG_PTR dwContinue), ULONG_PTR dwContinue) override;
    STDMETHOD(GetColorSet)(DWORD dwDrawAspect, LONG lindex, void *pvAspect,
            DVTARGETDEVICE *ptd, HDC hicTargetDev, LOGPALETTE **ppColorSet) override;
    STDMETHOD(Freeze)(DWORD dwDrawAspect, LONG lindex, void *pvAspect, DWORD *pdwFreeze) override;
    STDMETHOD(Unfreeze)(DWORD dwFreeze) override;
    STDMETHOD(SetAdvise)(DWORD aspects, DWORD advf, IAdviseSink *pAdvSink) override;
    STDMETHOD(GetAdvise)(DWORD *pAspects, DWORD *pAdvf, IAdviseSink **ppAdvSink) override;

    // *** IServiceProvider methods ***
    STDMETHOD(QueryService)(REFGUID guidService, REFIID riid, void **ppvObject) override;

    // *** IFolderFilterSite methods ***
    STDMETHOD(SetFilter)(IUnknown *punk) override;

    STDMETHOD(GetClassID)(CLSID *pClassID) override;
    STDMETHOD(Initialize)(PCIDLIST_ABSOLUTE pidl) override;
    STDMETHOD(LoadHistory)(IStream *pStream, IBindCtx *pbc) override;
    STDMETHOD(SaveHistory)(IStream *pStream) override;
    STDMETHOD(SetPositionCookie)(DWORD dwPositioncookie) override;
    STDMETHOD(GetPositionCookie)(DWORD *pdwPositioncookie) override;

    // Message handlers
    LRESULT OnShowWindow(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnGetDlgCode(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSysColorChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnGetShellBrowser(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnNCCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnContextMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSetFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnKillFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnNotify(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnChangeNotify(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnUpdateStatusbar(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnFillList(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnFillBackgroundMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnArrangeComputer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnMenuMessage(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnSettingChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnDisplayChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnInitMenuPopup(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnChangeCBChain(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);
    LRESULT OnDrawClipboard(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled);

    virtual VOID OnFinalMessage(HWND) override;

    static ATL::CWndClassInfo& GetWndClassInfo()
    {
        static ATL::CWndClassInfo wc =
        {
            {   sizeof(WNDCLASSEX), CS_PARENTDC, StartWindowProc,
                0, 0, NULL, NULL,
                LoadCursor(NULL, IDC_ARROW), NULL, NULL, L"SHELLDLL_DefView", NULL
            },
            NULL, NULL, IDC_ARROW, TRUE, 0, _T("")
        };
        return wc;
    }

    virtual WNDPROC GetWindowProc() override
    {
        return WindowProc;
    }

    static LRESULT CALLBACK WindowProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
    {
        CDefView *pThis;
        LRESULT  result;

        // Must hold a reference during message handling
        pThis = reinterpret_cast<CDefView *>(hWnd);
        pThis->AddRef();
        result = CWindowImpl<CDefView, CWindow, CControlWinTraits>::WindowProc(hWnd, uMsg, wParam, lParam);
        pThis->Release();
        return result;
    }

    BEGIN_MSG_MAP(CDefView)
    MESSAGE_HANDLER(WM_SIZE, OnSize)
    MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
    MESSAGE_HANDLER(WM_KILLFOCUS, OnKillFocus)
    MESSAGE_HANDLER(WM_NCCREATE, OnNCCreate)
    MESSAGE_HANDLER(WM_CREATE, OnCreate)
    MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
    MESSAGE_HANDLER(WM_NOTIFY, OnNotify)
    MESSAGE_HANDLER(WM_COMMAND, OnCommand)
    MESSAGE_HANDLER(SHV_CHANGE_NOTIFY, OnChangeNotify)
    MESSAGE_HANDLER(SHV_UPDATESTATUSBAR, OnUpdateStatusbar)
    MESSAGE_HANDLER(SHV_FILL_LIST, OnFillList)
    MESSAGE_HANDLER(SHV_ARRANGE_COMPUTER, OnArrangeComputer)
    MESSAGE_HANDLER(SHV_FILL_BACKGROUND_MENU, OnFillBackgroundMenu)
    MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
    MESSAGE_HANDLER(WM_DRAWITEM, OnMenuMessage)
    MESSAGE_HANDLER(WM_MEASUREITEM, OnMenuMessage)
    MESSAGE_HANDLER(WM_SHOWWINDOW, OnShowWindow)
    MESSAGE_HANDLER(WM_GETDLGCODE, OnGetDlgCode)
    MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
    MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
    MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
    MESSAGE_HANDLER(WM_SYSCOLORCHANGE, OnSysColorChange)
    MESSAGE_HANDLER(WM_THEMECHANGED, OnThemeChanged)
    MESSAGE_HANDLER(CWM_GETISHELLBROWSER, OnGetShellBrowser)
    MESSAGE_HANDLER(WM_SETTINGCHANGE, OnSettingChange)
    MESSAGE_HANDLER(WM_DISPLAYCHANGE, OnDisplayChange)
    MESSAGE_HANDLER(WM_INITMENUPOPUP, OnInitMenuPopup)
    MESSAGE_HANDLER(WM_CHANGECBCHAIN, OnChangeCBChain)
    MESSAGE_HANDLER(WM_DRAWCLIPBOARD, OnDrawClipboard)
    END_MSG_MAP()

    BEGIN_COM_MAP(CDefView)
    // Windows returns E_NOINTERFACE for IOleWindow
    // COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IOleWindow)
    COM_INTERFACE_ENTRY_IID(IID_IShellView, IShellView)
    COM_INTERFACE_ENTRY_IID(IID_CDefView, IShellView)
    COM_INTERFACE_ENTRY_IID(IID_IShellView2, IShellView2)
    COM_INTERFACE_ENTRY_IID(IID_IShellView3, IShellView3)
    COM_INTERFACE_ENTRY_IID(IID_IFolderView, IFolderView)
    COM_INTERFACE_ENTRY_IID(IID_IFolderView2, IFolderView2)
    COM_INTERFACE_ENTRY_IID(IID_IFolderFilterSite, IFolderFilterSite)
    COM_INTERFACE_ENTRY_IID(IID_IShellFolderView, IShellFolderView)
    COM_INTERFACE_ENTRY_IID(IID_IOleCommandTarget, IOleCommandTarget)
    COM_INTERFACE_ENTRY_IID(IID_IDropTarget, IDropTarget)
    COM_INTERFACE_ENTRY_IID(IID_IDropSource, IDropSource)
    COM_INTERFACE_ENTRY_IID(IID_IViewObject, IViewObject)
    COM_INTERFACE_ENTRY_IID(IID_IServiceProvider, IServiceProvider)
    COM_INTERFACE_ENTRY_IID(IID_IPersistHistory, IPersistHistory)
    COM_INTERFACE_ENTRY_IID(IID_IPersist, IPersistFolder)
    COM_INTERFACE_ENTRY_IID(IID_IPersistFolder, IPersistFolder)
    COM_INTERFACE_ENTRY_IID(IID_IVisualProperties, IVisualProperties)
    END_COM_MAP()
};

#define ID_LISTVIEW     1

// windowsx.h
#define GET_WM_COMMAND_ID(wp, lp)       LOWORD(wp)
#define GET_WM_COMMAND_HWND(wp, lp)     (HWND)(lp)
#define GET_WM_COMMAND_CMD(wp, lp)      HIWORD(wp)

typedef void (CALLBACK *PFNSHGETSETTINGSPROC)(LPSHELLFLAGSTATE lpsfs, DWORD dwMask);

CDefView::CDefView() :
    m_ListView(),
    m_ListFont(NULL),
    m_HeaderStyled(FALSE),
    m_HostRowImages(FALSE),
    m_HostGrid(FALSE),
    m_HostGridTracking(FALSE),
    m_HostGridHot(0),
    m_FillComplete(FALSE),
    m_HeaderHot(-1),
    m_ViewImageList(NULL),
    m_ViewImageListSlot(LVSIL_NORMAL),
    m_hWndParent(NULL),
    m_hMenu(NULL),
    m_hMenuArrangeModes(NULL),
    m_hMenuViewModes(NULL),
    m_hContextMenu(NULL),
    m_bmenuBarInitialized(FALSE),
    m_idClientLast(DVIDM_CLIENT_FIRST),
    m_uState(0),
    m_cidl(0),
    m_apidl(NULL),
    m_pidlParent(NULL),
    m_LoadColumnsList(NULL),
    m_hNotify(0),
    m_hAccel(NULL),
    m_dwAspects(0),
    m_dwAdvf(0),
    m_iDragOverItem(0),
    m_cScrollDelay(0),
    m_isEditing(FALSE),
    m_SpecialFolder(-1),
    m_isFullStatusBar(true),
    m_ScheduledStatusbarUpdate(false),
    m_HasCutItems(false),
    m_IsComputerFolder(false),
    m_ComputerNeedsFinalArrange(false),
    m_ExplorerMaterialActive(false),
    m_ExplorerMaterialBack(0),
    m_ExplorerMaterialOpacity(255),
    m_ExplorerBackdropWindow(NULL),
    m_Destroyed(FALSE),
    m_FillListIsRefresh(FALSE),
    m_FillListGeneration(0),
    m_ChangeAddedDuringFill(FALSE),
    m_dwPositionCookie(0)
{
    ZeroMemory(&m_FolderSettings, sizeof(m_FolderSettings));
    m_FolderSettings.ViewMode = FVM_TILE;
    m_FolderSettings.fFlags = FWF_USESEARCHFOLDER;
    ZeroMemory(&m_ptLastMousePos, sizeof(m_ptLastMousePos));
    ZeroMemory(&m_Category, sizeof(m_Category));
    SetRectEmpty(&m_ComputerFoldersHeader);
    SetRectEmpty(&m_ComputerDrivesHeader);
    SetRectEmpty(&m_ComputerLocationsHeader);
    m_viewinfo_data.clrText = CLR_INVALID;
    m_viewinfo_data.clrTextBack = CLR_INVALID;
    m_viewinfo_data.hbmBack = NULL;
    for (UINT i = 0; i < _countof(m_VisualColors); ++i)
        m_VisualColors[i] = CLR_INVALID;

    m_sortInfo.Reset();
    m_ListToFolderColMap = DPA_Create(0);
    m_hMyComputerIcon = LoadIconW(shell32_hInstance, MAKEINTRESOURCEW(IDI_SHELL_COMPUTER_DESKTOP));
}

CDefView::~CDefView()
{
    TRACE(" destroying IShellView(%p)\n", this);

    ClearSavedItemPositions();

    _DoFolderViewCB(SFVM_VIEWRELEASE, 0, 0);

    if (m_HostNameFont)
        ::DeleteObject(m_HostNameFont);

    if (m_viewinfo_data.hbmBack)
    {
        ::DeleteObject(m_viewinfo_data.hbmBack);
        m_viewinfo_data.hbmBack = NULL;
    }

    if (m_hWnd)
    {
        DestroyViewWindow();
    }

    SHFree(m_apidl);
    DPA_Destroy(m_LoadColumnsList);
    DPA_Destroy(m_ListToFolderColMap);
    if (m_ListFont)
        ::DeleteObject(m_ListFont);
}

HRESULT WINAPI CDefView::Initialize(IShellFolder *shellFolder)
{
    CLSID clsid;

    m_pSFParent = shellFolder;
    shellFolder->QueryInterface(IID_PPV_ARG(IShellFolder2, &m_pSF2Parent));
    shellFolder->QueryInterface(IID_PPV_ARG(IShellDetails, &m_pSDParent));
    m_IsComputerFolder = SUCCEEDED(IUnknown_GetClassID(shellFolder, &clsid)) && IsEqualCLSID(clsid, CLSID_MyComputer);
    m_ComputerNeedsFinalArrange = m_IsComputerFolder;

    return S_OK;
}

bool CDefView::IsComputerTileView() const
{
    return m_IsComputerFolder && m_FolderSettings.ViewMode == FVM_ICON;
}

static bool IsComputerDriveItem(PCUITEMID_CHILD pidl)
{
    return _ILIsDrive(pidl) && _ILIsPidlSimple(pidl);
}

static bool IsComputerDeviceItem(PCUITEMID_CHILD pidl)
{
    return IsComputerDriveItem(pidl) || (pidl && pidl->mkid.cb > sizeof(WORD) && pidl->mkid.abID[0] == PT_DELEGATE);
}

static bool IsComputerFolderItem(PCUITEMID_CHILD pidl)
{
    return _ILIsDrive(pidl) && !_ILIsPidlSimple(pidl);
}

UINT CDefView::ComputerViewDpi() const
{
    HDC hdc = ::GetDC(m_ListView);
    UINT dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc)
        ::ReleaseDC(m_ListView, hdc);
    return dpi ? dpi : 96;
}

static bool IsExplorerCabinetWindow(HWND Window)
{
    WCHAR ClassName[32];

    return GetClassNameW(Window, ClassName, _countof(ClassName)) &&
           (!lstrcmpW(ClassName, L"CabinetWClass") ||
            !lstrcmpW(ClassName, L"ExploreWClass"));
}

bool CDefView::IsCabinetContentView() const
{
    return m_FolderSettings.ViewMode == FVM_CONTENT &&
           IsExplorerCabinetWindow(::GetAncestor(m_hWnd, GA_ROOT));
}

void CDefView::ResizeContentRows()
{
    if (m_ListView.SendMessage(LVM_GETVIEW) != LV_VIEW_TILE)
        return;

    if (!m_BeforeContentLayout.cbSize)
    {
        LVTILEVIEWINFO previous = {sizeof(previous), LVTVIM_TILESIZE | LVTVIM_LABELMARGIN};
        if (!m_ListView.SendMessage(LVM_GETTILEVIEWINFO, 0, reinterpret_cast<LPARAM>(&previous)))
            return;
        m_BeforeContentLayout = previous;
    }

    RECT bounds = {};
    ::GetWindowRect(m_ListView, &bounds);
    const int width = max(1, bounds.right - bounds.left -
                            2 * GetSystemMetrics(SM_CXEDGE) - GetSystemMetrics(SM_CXVSCROLL));
    const UINT dpi = ComputerViewDpi();
    LVTILEVIEWINFO layout = m_BeforeContentLayout;
    layout.dwFlags |= LVTVIF_FIXEDSIZE;
    layout.sizeTile.cx = width;
    layout.sizeTile.cy = max(layout.sizeTile.cy, MulDiv(42, dpi, 96));
    layout.rcLabelMargin.right = width >= MulDiv(300, dpi, 96) ? width / 2 : 0;
    m_ListView.SendMessage(LVM_SETTILEVIEWINFO, 0, reinterpret_cast<LPARAM>(&layout));
}

void CDefView::UpdateExplorerTileLineCount()
{
    if (!m_HasExplorerTileColumns)
        return;

    LVTILEVIEWINFO settings = {sizeof(settings), LVTVIM_COLUMNS};
    settings.cLines = m_FolderSettings.ViewMode == FVM_TILE ?
                     (m_ExplorerTileTypeColumn > 0) + (m_ContentColumns[ContentSize].index > 0) : 1;
    m_ListView.SendMessage(LVM_SETTILEVIEWINFO, 0, reinterpret_cast<LPARAM>(&settings));
}

void CDefView::DrawContentDetails(const NMLVCUSTOMDRAW &draw)
{
    LVTILEVIEWINFO layout = {sizeof(layout), LVTVIM_LABELMARGIN};
    if (!m_ListView.SendMessage(LVM_GETTILEVIEWINFO, 0, reinterpret_cast<LPARAM>(&layout)) ||
        !layout.rcLabelMargin.right)
        return;

    if ((!m_ContentColumns[ContentDate].label[0] && !m_ContentColumns[ContentSize].label[0]) ||
        !draw.nmcd.lItemlParam || m_ListView.GetItemData(draw.nmcd.dwItemSpec) != (DWORD_PTR)draw.nmcd.lItemlParam)
        return;

    CComHeapPtr<ITEMIDLIST> pidl(ILClone(reinterpret_cast<PCUITEMID_CHILD>(draw.nmcd.lItemlParam)));
    if (!pidl)
        return;

    const RECT &row = draw.nmcd.rc;
    RECT display = {max(row.left, row.right - layout.rcLabelMargin.right), row.top + 2, row.right - 4, row.bottom};
    const int lineHeight = max(1, (row.bottom - display.top) / static_cast<int>(_countof(m_ContentColumns)));
    const int oldMode = SetBkMode(draw.nmcd.hdc, TRANSPARENT);
    for (UINT i = 0; i < _countof(m_ContentColumns); ++i)
    {
        const CONTENT_COLUMN column = m_ContentColumns[i];
        if (!column.label[0])
            continue;

        WCHAR value[128] = {}, text[200];
        if (i == ContentSize && m_pSF2Parent)
        {
            const SHCOLUMNID property = {PKEY_Size.fmtid, PKEY_Size.pid};
            CComVariant size;
            if (SUCCEEDED(m_pSF2Parent->GetDetailsEx(pidl, &property, &size)) && size.vt == VT_UI8)
                StrFormatByteSizeW(size.ullVal, value, _countof(value));
        }
        if (!value[0])
        {
            SHELLDETAILS details;
            if (FAILED(GetDetailsByListColumn(pidl, column.index, details)) ||
                FAILED(StrRetToBufW(&details.str, pidl, value, _countof(value))) || !value[0])
                continue;
        }
        if (FAILED(StringCchPrintfW(text, _countof(text), L"%s: %s", column.label, value)))
            continue;

        display.bottom = min(display.top + lineHeight, row.bottom);
        DrawTextW(draw.nmcd.hdc, text, -1, &display, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        display.top += lineHeight;
    }
    SetBkMode(draw.nmcd.hdc, oldMode);
}

static bool IsHighContrastEnabled()
{
    HIGHCONTRASTW HighContrast = { sizeof(HighContrast) };

    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(HighContrast),
                                 &HighContrast, 0) &&
           (HighContrast.dwFlags & HCF_HIGHCONTRASTON);
}

bool CDefView::LoadExplorerContentMaterial()
{
    return DwmSettingsLoadSchemeMaterial(DwmSettingsReadColorScheme(),
                                         &m_ExplorerMaterialBack,
                                         &m_ExplorerMaterialOpacity);
}

void CDefView::ClearExplorerContentBackdrop(bool RestoreNonClient)
{
    HWND Window = m_ExplorerBackdropWindow;

    m_ExplorerBackdropWindow = NULL;
    m_ExplorerMaterialActive = false;
    if (!::IsWindow(Window) || GetPropW(Window, ExplorerContentBackdropOwner) != m_hWnd)
        return;

    RemovePropW(Window, ExplorerContentBackdropOwner);
    DwmSettingsClearContentBackdrop(Window);
    if (RestoreNonClient)
        SendMessageW(Window, WM_THEMECHANGED, 0, 0);
    ::RedrawWindow(Window, NULL, NULL,
                   RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
}

void CDefView::RefreshExplorerContentAppearance()
{
    HWND Root = GetAncestor(m_hWnd, GA_ROOT);
    bool WasActive = m_ExplorerMaterialActive;
    bool Eligible;

    Eligible = !(m_FolderSettings.fFlags & (FWF_DESKTOP | FWF_TRANSPARENT)) &&
               m_viewinfo_data.hbmBack == NULL && m_VisualColors[VPCF_BACKGROUND] == CLR_INVALID &&
               !IsHighContrastEnabled() &&
               ::IsWindow(Root) && IsExplorerCabinetWindow(Root) &&
               GetPropW(Root, DWM_PROP_CONTENT_BACKDROP) && LoadExplorerContentMaterial();

    if (!Eligible)
    {
        ClearExplorerContentBackdrop(true);
    }
    else
    {
        if (m_ExplorerBackdropWindow && m_ExplorerBackdropWindow != Root)
            ClearExplorerContentBackdrop(true);
        m_ExplorerBackdropWindow = Root;
        m_ExplorerMaterialActive = true;

        if (!SetPropW(Root, ExplorerContentBackdropOwner, m_hWnd) ||
            !DwmSettingsSetContentBackdrop(Root, m_ExplorerMaterialBack,
                                           m_ExplorerMaterialOpacity))
        {
            ClearExplorerContentBackdrop(true);
        }
    }

    if (!WasActive && !m_ExplorerMaterialActive)
    {
        if (m_ListView.IsWindow())
            UpdateListColors();
        return;
    }

    if (m_ListView.IsWindow())
    {
        UpdateListColors();
        m_ListView.InvalidateRect(NULL, TRUE);
    }
    if (::IsWindow(Root))
        ::RedrawWindow(Root, NULL, NULL, RDW_INVALIDATE | RDW_FRAME);
}

COLORREF CDefView::ComputerViewBackgroundColor() const
{
    if (m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID)
        return m_VisualColors[VPCF_BACKGROUND];
    if (m_ExplorerMaterialActive)
        return m_ExplorerMaterialBack;
    return GetViewColor(m_viewinfo_data.clrTextBack, COLOR_WINDOW);
}

COLORREF CDefView::ExplorerContentTextColor() const
{
    if (m_VisualColors[VPCF_TEXT] != CLR_INVALID)
        return m_VisualColors[VPCF_TEXT];
    if (!m_ExplorerMaterialActive)
        return GetViewColor(m_viewinfo_data.clrText, COLOR_WINDOWTEXT);

    const INT Brightness = GetRValue(m_ExplorerMaterialBack) * 299 +
                           GetGValue(m_ExplorerMaterialBack) * 587 +
                           GetBValue(m_ExplorerMaterialBack) * 114;
    return Brightness < 128000 ? RGB(255, 255, 255) : RGB(0, 0, 0);
}

HICON CDefView::GetComputerItemIcon(PCUITEMID_CHILD pidl, INT size, INT &drawWidth, INT &drawHeight)
{
    CComPtr<IExtractIconW> extractIcon;
    HICON icon = NULL;
    WCHAR location[MAX_PATH];
    INT iconIndex;
    UINT flags;

    drawWidth = drawHeight = size;
    HRESULT hr = m_pSFParent->GetUIObjectOf(m_ListView, 1, &pidl, IID_NULL_PPV_ARG(IExtractIconW, &extractIcon));
    if (SUCCEEDED(hr))
        hr = extractIcon->GetIconLocation(GIL_FORSHELL, location, _countof(location), &iconIndex, &flags);
    if (SUCCEEDED(hr))
    {
        HRESULT extractHr = extractIcon->Extract(location, iconIndex, &icon, NULL, MAKELONG(size, GetSystemMetrics(SM_CXSMICON)));
        if (!icon || extractHr != S_OK)
        {
            if (icon)
                DestroyIcon(icon);
            icon = NULL;
            if (!(flags & GIL_NOTFILENAME))
                SHDefExtractIconW(location, iconIndex, flags, &icon, NULL, MAKELONG(size, GetSystemMetrics(SM_CXSMICON)));
        }
    }
    if (icon)
        return icon;

    const INT image = SHMapPIDLToSystemImageListIndex(m_pSFParent, pidl, 0);
    HIMAGELIST imageList = ListView_GetImageList(m_ListView, LVSIL_NORMAL);
    if (imageList && image >= 0)
    {
        ImageList_GetIconSize(imageList, &drawWidth, &drawHeight);
        icon = ImageList_GetIcon(imageList, image, ILD_TRANSPARENT);
    }
    return icon;
}

void CDefView::ArrangeComputerView()
{
    if (!IsComputerTileView() || !m_ListView)
        return;
    if (HostAeroLook())
    {
        ArrangeAeroComputerView();
        return;
    }

    const UINT dpi = ComputerViewDpi();
    const BOOL host = m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID;
    const INT margin = MulDiv(host ? 16 : 14, dpi, 96);
    const INT marginRight = host ? MulDiv(2 + 14, dpi, 96) : margin;
    const INT headerHeight = MulDiv(host ? 20 : 25, dpi, 96);
    const INT headerGap = MulDiv(host ? 10 : 9, dpi, 96);
    const INT headerIndent = host ? MulDiv(8, dpi, 96) : 0;
    const INT minTileWidth = MulDiv(host ? 260 : 198, dpi, 96);
    const INT tileGap = host ? MulDiv(8, dpi, 96) : 0;
    const INT tileHeight = MulDiv(host ? 71 : 68, dpi, 96) + tileGap;
    const INT groupGap = MulDiv(host ? 18 : 8, dpi, 96) - tileGap;
    RECT client;
    ::GetClientRect(m_ListView, &client);

    /* Fit compact tiles, then share the remaining width between columns. */
    const INT availableWidth = max(0, client.right - margin - marginRight);
    const INT columns = max(1, (availableWidth + tileGap) / (minTileWidth + tileGap));
    const INT tileWidth = host ? (availableWidth + tileGap) / columns : max(minTileWidth, availableWidth / columns);
    INT listIconWidth = GetSystemMetrics(SM_CXICON);
    INT listIconHeight;
    HIMAGELIST imageList = ListView_GetImageList(m_ListView, LVSIL_NORMAL);
    if (imageList)
        ImageList_GetIconSize(imageList, &listIconWidth, &listIconHeight);
    const INT spacingWidth = tileWidth - tileGap, spacingHeight = tileHeight - tileGap;
    const INT itemPositionOffset = (spacingWidth - listIconWidth) / 2;
    INT folderCount = 0, driveCount = 0, locationCount = 0;
    const INT itemCount = m_ListView.GetItemCount();
    for (INT i = 0; i < itemCount; ++i)
    {
        PCUITEMID_CHILD pidl = _PidlByItem(i);
        if (IsComputerFolderItem(pidl))
            ++folderCount;
        else if (IsComputerDeviceItem(pidl))
            ++driveCount;
        else
            ++locationCount;
    }

    m_ListView.ModifyStyle(LVS_AUTOARRANGE, 0);
    m_ListView.SetRedraw(FALSE);
    ListView_SetIconSpacing(m_ListView, spacingWidth, spacingHeight);

    /* SetItemPosition takes client coordinates, while the group layout is in
     * unscrolled view coordinates. Redraw is disabled so the scroll position
     * stays fixed until all items have been moved and the range is updated. */
    const INT scrollX = ::GetScrollPos(m_ListView, SB_HORZ);
    const INT scrollY = ::GetScrollPos(m_ListView, SB_VERT);
    SetRectEmpty(&m_ComputerFoldersHeader);
    SetRectEmpty(&m_ComputerDrivesHeader);
    SetRectEmpty(&m_ComputerLocationsHeader);

    INT y = host ? MulDiv(6 + 6, dpi, 96) : margin;
    if (folderCount)
    {
        SetRect(&m_ComputerFoldersHeader, margin + headerIndent, y, client.right - marginRight, y + headerHeight);
        y += headerHeight + headerGap;
        INT slot = 0;
        for (INT i = 0; i < itemCount; ++i)
        {
            if (!IsComputerFolderItem(_PidlByItem(i)))
                continue;
            POINT point = { margin + ((slot % columns) * tileWidth) + itemPositionOffset, y + ((slot / columns) * tileHeight) + (host ? 0 : 2) };
            point.x -= scrollX;
            point.y -= scrollY;
            m_ListView.SetItemPosition(i, &point);
            ++slot;
        }
        y += (((folderCount + columns - 1) / columns) * tileHeight) + groupGap;
    }

    if (driveCount)
    {
        SetRect(&m_ComputerDrivesHeader, margin + headerIndent, y, client.right - marginRight, y + headerHeight);
        y += headerHeight + headerGap;
        INT slot = 0;
        for (INT i = 0; i < itemCount; ++i)
        {
            if (!IsComputerDeviceItem(_PidlByItem(i)))
                continue;
            POINT point = { margin + ((slot % columns) * tileWidth) + itemPositionOffset, y + ((slot / columns) * tileHeight) + (host ? 0 : 2) };
            point.x -= scrollX;
            point.y -= scrollY;
            m_ListView.SetItemPosition(i, &point);
            ++slot;
        }
        y += (((driveCount + columns - 1) / columns) * tileHeight) + groupGap;
    }

    if (locationCount)
    {
        SetRect(&m_ComputerLocationsHeader, margin + headerIndent, y, client.right - marginRight, y + headerHeight);
        y += headerHeight + headerGap;
        INT slot = 0;
        for (INT i = 0; i < itemCount; ++i)
        {
            PCUITEMID_CHILD pidl = _PidlByItem(i);
            if (IsComputerFolderItem(pidl) || IsComputerDeviceItem(pidl))
                continue;
            POINT point = { margin + ((slot % columns) * tileWidth) + itemPositionOffset, y + ((slot / columns) * tileHeight) + (host ? 0 : 2) };
            point.x -= scrollX;
            point.y -= scrollY;
            m_ListView.SetItemPosition(i, &point);
            ++slot;
        }
    }

    m_ListView.SetRedraw(TRUE);
}

INT CDefView::ComputerItemFromPoint(POINT point)
{
    if (!IsComputerTileView())
        return -1;

    const DWORD spacing = ListView_GetItemSpacing(m_ListView, FALSE);
    const INT tileWidth = LOWORD(spacing);
    const INT tileHeight = HIWORD(spacing);
    INT iconWidth = GetSystemMetrics(SM_CXICON);
    INT iconHeight;
    HIMAGELIST imageList = ListView_GetImageList(m_ListView, LVSIL_NORMAL);
    if (imageList)
        ImageList_GetIconSize(imageList, &iconWidth, &iconHeight);
    const INT itemPositionOffset = (tileWidth - iconWidth) / 2;

    for (INT i = 0; i < m_ListView.GetItemCount(); ++i)
    {
        POINT position;
        if (!m_ListView.GetItemPosition(i, &position))
            continue;
        const INT top = position.y - (m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID ? 0 : 2);
        RECT tile = { position.x - itemPositionOffset, top, position.x - itemPositionOffset + tileWidth, top + tileHeight };
        if (PtInRect(&tile, point))
            return i;
    }
    return -1;
}

void CDefView::DrawComputerHeader(HDC hdc, const RECT &rect, UINT id)
{
    if (IsRectEmpty(&rect))
        return;

    WCHAR text[96];
    if (!LoadStringW(shell32_hInstance, id, text, _countof(text)))
        return;

    HFONT font = (HFONT)m_ListView.SendMessage(WM_GETFONT), strong = NULL;
    if (m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID)
    {
        LOGFONTW face = {};
        if (!font || ::GetObjectW(font, sizeof(face), &face) != sizeof(face))
            SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(face), &face, 0);
        face.lfHeight = -MulDiv(14, ComputerViewDpi(), 96);
        face.lfWeight = FW_SEMIBOLD;
        strong = CreateFontIndirectW(&face);
        if (strong)
            font = strong;
    }
    HGDIOBJ oldFont = font ? SelectObject(hdc, font) : NULL;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, ExplorerContentTextColor());

    RECT textRect = rect;
    DrawTextW(hdc, text, -1, &textRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_CALCRECT);
    const INT textHeight = textRect.bottom - textRect.top;
    textRect.top = rect.top + ((rect.bottom - rect.top - textHeight) / 2);
    textRect.bottom = textRect.top + textHeight;
    DrawTextW(hdc, text, -1, &textRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    if (!strong)
    {
        RECT lineRect = rect;
        lineRect.left = min(textRect.right + MulDiv(10, ComputerViewDpi(), 96), rect.right);
        lineRect.top = rect.top + ((rect.bottom - rect.top) / 2);
        lineRect.bottom = lineRect.top + 1;
        FillRect(hdc, &lineRect, GetSysColorBrush(COLOR_3DSHADOW));
    }

    if (oldFont)
        SelectObject(hdc, oldFont);
    if (strong)
        DeleteObject(strong);
}

const CDefView::COMPUTER_TILE *CDefView::GetComputerTile(PCUITEMID_CHILD pidl, INT iconSize)
{
    UINT size = ILGetSize(pidl);
    for (int i = 0; i < m_ComputerTiles.GetSize(); i++)
    {
        const COMPUTER_TILE &tile = m_ComputerTiles[i];
        if (tile.iconSize == iconSize && ILGetSize(tile.pidl) == size && !memcmp(tile.pidl, pidl, size))
            return &m_ComputerTiles[i];
    }

    COMPUTER_TILE tile = {};
    tile.pidl = ILClone(pidl);
    if (!tile.pidl)
        return NULL;
    tile.iconSize = iconSize;
    tile.icon = GetComputerItemIcon(pidl, iconSize, tile.drawWidth, tile.drawHeight);

    SHELLDETAILS details;
    if (SUCCEEDED(GetDetailsByFolderColumn(pidl, 0, details)))
        StrRetToStrNW(tile.name, _countof(tile.name), &details.str, NULL);

    WCHAR drive[MAX_PATH];
    if (IsComputerDriveItem(pidl) && _ILGetDrive(pidl, drive, _countof(drive)))
        tile.hasSpace = GetDiskFreeSpaceExW(drive, &tile.freeBytes, &tile.totalBytes, NULL) && tile.totalBytes.QuadPart;

    if (!m_ComputerTiles.Add(tile))
    {
        if (tile.icon)
            DestroyIcon(tile.icon);
        ILFree(tile.pidl);
        return NULL;
    }
    return &m_ComputerTiles[m_ComputerTiles.GetSize() - 1];
}

void CDefView::ClearComputerTiles()
{
    for (int i = 0; i < m_ComputerTiles.GetSize(); i++)
    {
        if (m_ComputerTiles[i].icon)
            DestroyIcon(m_ComputerTiles[i].icon);
        ILFree(m_ComputerTiles[i].pidl);
    }
    m_ComputerTiles.RemoveAll();
}

void CDefView::DrawHostComputerCard(NMLVCUSTOMDRAW *pDraw, PCUITEMID_CHILD pidl)
{
    const UINT dpi = ComputerViewDpi();
    const DWORD spacing = ListView_GetItemSpacing(m_ListView, FALSE);
    const INT iconSize = MulDiv(40, dpi, 96);
    const COLORREF back = m_VisualColors[VPCF_BACKGROUND], text = ExplorerContentTextColor();
    const BOOL dark = GetRValue(back) * 299 + GetGValue(back) * 587 + GetBValue(back) * 114 < 128000;
    const COLORREF white = RGB(255, 255, 255), black = RGB(0, 0, 0);
    const BOOL selected = !!(pDraw->nmcd.uItemState & CDIS_SELECTED);
    const BOOL hot = !!(pDraw->nmcd.uItemState & CDIS_HOT);
    HDC hdc = pDraw->nmcd.hdc;
    INT iconWidth = GetSystemMetrics(SM_CXICON), iconHeight;
    HIMAGELIST imageList = ListView_GetImageList(m_ListView, LVSIL_NORMAL);
    POINT position;
    RECT card, inner;

    if (imageList)
        ImageList_GetIconSize(imageList, &iconWidth, &iconHeight);
    if (!m_ListView.GetItemPosition((INT)pDraw->nmcd.dwItemSpec, &position))
        return;
    card.left = position.x - (LOWORD(spacing) - iconWidth) / 2;
    card.top = position.y;
    card.right = card.left + LOWORD(spacing);
    card.bottom = card.top + HIWORD(spacing);

    COLORREF fill = dark ? BlendHeaderColor(back, white, 0x11) : BlendHeaderColor(back, white, 0xD1);
    if (selected)
        fill = ShellFrame::AccentSubtle(back, dark, hot);
    else if (hot)
        fill = BlendHeaderColor(back, dark ? white : black, dark ? 0x11 : 0x0B);
    ShellFrame::FillRoundSmooth(hdc, card, (float)MulDiv(8, dpi, 96), BlendHeaderColor(back, dark ? white : black, 0x11));
    inner = card;
    InflateRect(&inner, -1, -1);
    ShellFrame::FillRoundSmooth(hdc, inner, (float)MulDiv(8, dpi, 96) - 1.0f, fill);

    const COMPUTER_TILE *tile = GetComputerTile(pidl, iconSize);
    if (!tile)
        return;
    const INT padX = MulDiv(14, dpi, 96), padY = MulDiv(10, dpi, 96);
    const INT middle = (card.top + card.bottom) / 2;
    if (tile->icon)
        DrawIconEx(hdc, card.left + padX + (iconSize - tile->drawWidth) / 2, middle - tile->drawHeight / 2, tile->icon,
                   tile->drawWidth, tile->drawHeight, 0, NULL, DI_NORMAL);

    RECT textRect = {card.left + padX + iconSize + MulDiv(12, dpi, 96), card.top + padY, card.right - padX,
                     card.bottom - padY};
    LOGFONTW face = {};
    HFONT listFont = (HFONT)m_ListView.SendMessage(WM_GETFONT), body, caption;
    if (!listFont || ::GetObjectW(listFont, sizeof(face), &face) != sizeof(face))
        SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(face), &face, 0);
    face.lfWeight = FW_NORMAL;
    face.lfHeight = -MulDiv(14, dpi, 96);
    body = CreateFontIndirectW(&face);
    face.lfHeight = -MulDiv(12, dpi, 96);
    caption = CreateFontIndirectW(&face);
    HGDIOBJ oldFont = SelectObject(hdc, body);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, text);

    const BOOL drive = IsComputerDriveItem(pidl) && tile->hasSpace;
    RECT nameRect = textRect;
    if (drive)
        nameRect.bottom = nameRect.top + MulDiv(20, dpi, 96);
    DrawTextW(hdc, tile->name, -1, &nameRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (drive)
    {
        const ULONGLONG total = tile->totalBytes.QuadPart, freeBytes = min(total, tile->freeBytes.QuadPart);
        RECT track = {textRect.left, nameRect.bottom + MulDiv(6, dpi, 96), textRect.right,
                      nameRect.bottom + MulDiv(6 + 4, dpi, 96)};
        ShellFrame::FillRoundSmooth(hdc, track, (float)(track.bottom - track.top) / 2,
                                    BlendHeaderColor(back, dark ? white : black, dark ? 0x28 : 0x1A));
        if (total)
        {
            RECT used = track;
            used.right = used.left + (INT)(((total - freeBytes) * (ULONGLONG)(track.right - track.left)) / total);
            if (used.right > used.left)
                ShellFrame::FillRoundSmooth(hdc, used, (float)(used.bottom - used.top) / 2,
                                            ShellFrame::AccentFromPalette(dark));
        }

        WCHAR freeText[32], totalText[32], format[80], capacityText[128];
        StrFormatByteSizeW(freeBytes, freeText, _countof(freeText));
        StrFormatByteSizeW(total, totalText, _countof(totalText));
        if (LoadStringW(shell32_hInstance, IDS_COMPUTER_FREE_SPACE, format, _countof(format)))
            StringCchPrintfW(capacityText, _countof(capacityText), format, freeText, totalText);
        else
            StringCchPrintfW(capacityText, _countof(capacityText), L"%s / %s", freeText, totalText);
        RECT capacityRect = {textRect.left, track.bottom + MulDiv(5, dpi, 96), textRect.right,
                             track.bottom + MulDiv(5 + 16, dpi, 96)};
        SelectObject(hdc, caption);
        SetTextColor(hdc, BlendHeaderColor(back, text, dark ? 0xB8 : 0x9E));
        DrawTextW(hdc, capacityText, -1, &capacityRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    SelectObject(hdc, oldFont);
    DeleteObject(body);
    DeleteObject(caption);
    if ((pDraw->nmcd.uItemState & CDIS_FOCUS) && selected && ::GetFocus() == m_ListView)
    {
        RECT ring = card;
        InflateRect(&ring, 1, 1);
        DrawFocusRect(hdc, &ring);
    }
}

BOOL CDefView::HostAeroLook()
{
    if (m_HostAeroLook < 0)
    {
        typedef HRESULT(WINAPI * PFN_ACTIVE_LAUNCHER)(LNT_LAUNCHER *);
        HMODULE engine = LoadLibraryW(L"lnttheme.dll");
        PFN_ACTIVE_LAUNCHER active =
            engine ? (PFN_ACTIVE_LAUNCHER)GetProcAddress(engine, "LntThemeGetActiveLauncher") : NULL;
        LNT_LAUNCHER launcher;

        m_HostAeroLook = active && active(&launcher) == S_OK && launcher == LntLauncherAero;
        if (engine)
            FreeLibrary(engine);
    }
    return m_HostAeroLook > 0 && m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID;
}

static UINT AeroComputerGroup(PCUITEMID_CHILD pidl)
{
    WCHAR drive[MAX_PATH];

    if (!IsComputerDriveItem(pidl))
        return IsComputerDeviceItem(pidl) ? 1 : 2;
    return _ILGetDrive(pidl, drive, _countof(drive)) && GetDriveTypeW(drive) == DRIVE_FIXED ? 0 : 1;
}

void CDefView::ArrangeAeroComputerView()
{
    const UINT dpi = ComputerViewDpi();
    const INT left = MulDiv(15, dpi, 96), width = MulDiv(255, dpi, 96), height = MulDiv(56, dpi, 96);
    const INT header = MulDiv(26, dpi, 96), itemCount = m_ListView.GetItemCount();
    const INT scrollX = ::GetScrollPos(m_ListView, SB_HORZ), scrollY = ::GetScrollPos(m_ListView, SB_VERT);
    HIMAGELIST imageList = ListView_GetImageList(m_ListView, LVSIL_NORMAL);
    INT iconWidth = GetSystemMetrics(SM_CXICON), iconHeight, y = MulDiv(4, dpi, 96);
    RECT client;

    ::GetClientRect(m_ListView, &client);
    if (imageList)
        ImageList_GetIconSize(imageList, &iconWidth, &iconHeight);
    const INT columns = max(1, (client.right - left) / width);

    m_ListView.ModifyStyle(LVS_AUTOARRANGE, 0);
    m_ListView.SetRedraw(FALSE);
    ListView_SetIconSpacing(m_ListView, width, height);
    for (UINT group = 0; group < _countof(m_AeroHeaders); group++)
    {
        INT slot = 0;

        for (INT i = 0; i < itemCount; ++i)
        {
            if (AeroComputerGroup(_PidlByItem(i)) != group)
                continue;
            POINT point = { left + (slot % columns) * width + (width - iconWidth) / 2 - scrollX,
                            y + header + (slot / columns) * height - scrollY };
            m_ListView.SetItemPosition(i, &point);
            ++slot;
        }
        m_AeroCounts[group] = slot;
        SetRectEmpty(&m_AeroHeaders[group]);
        if (!slot)
            continue;
        SetRect(&m_AeroHeaders[group], 0, y, client.right, y + header);
        y += header + (slot + columns - 1) / columns * height + MulDiv(2, dpi, 96);
    }
    m_ListView.SetRedraw(TRUE);
}

void CDefView::DrawAeroComputerHeader(HDC hdc, RECT rect, UINT id, UINT count)
{
    const UINT dpi = ComputerViewDpi();
    const INT middle = (rect.top + rect.bottom) / 2, size = MulDiv(6, dpi, 96);
    WCHAR format[96], text[128];
    LOGFONTW face = {};
    SIZE extent = {};

    if (IsRectEmpty(&rect) || !LoadStringW(shell32_hInstance, id, format, _countof(format)))
        return;
    StringCchPrintfW(text, _countof(text), format, count);
    HFONT listFont = (HFONT)m_ListView.SendMessage(WM_GETFONT);
    if (!listFont || ::GetObjectW(listFont, sizeof(face), &face) != sizeof(face))
        SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(face), &face, 0);
    face.lfHeight = -MulDiv(15, dpi, 96);
    face.lfWeight = FW_NORMAL;
    HFONT font = CreateFontIndirectW(&face);
    HGDIOBJ oldFont = SelectObject(hdc, font);

    HBRUSH ink = CreateSolidBrush(RGB(0x40, 0x40, 0x40)), light = CreateSolidBrush(RGB(0xE2, 0xE2, 0xE2));
    for (INT row = 0; row < size; ++row)
    {
        RECT run = { MulDiv(15, dpi, 96) - row, middle - size / 2 + row, MulDiv(16, dpi, 96), middle - size / 2 + row + 1 };
        FillRect(hdc, &run, ink);
    }
    rect.left = MulDiv(22, dpi, 96);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0x00, 0x33, 0x99));
    DrawTextW(hdc, text, -1, &rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    GetTextExtentPoint32W(hdc, text, lstrlenW(text), &extent);
    RECT line = { rect.left + extent.cx + MulDiv(7, dpi, 96), middle + 1, rect.right - MulDiv(7, dpi, 96), middle + 2 };
    if (line.right > line.left)
        FillRect(hdc, &line, light);
    DeleteObject(ink);
    DeleteObject(light);
    SelectObject(hdc, oldFont);
    DeleteObject(font);
}

static COLORREF AeroRamp(COLORREF from, COLORREF to, INT at, INT span)
{
    return BlendHeaderColor(from, to, span > 1 ? at * 255 / (span - 1) : 0);
}

static void FillAeroRow(HDC hdc, INT left, INT top, INT right, COLORREF color)
{
    RECT row = { left, top, right, top + 1 };
    HBRUSH brush = CreateSolidBrush(color);

    FillRect(hdc, &row, brush);
    DeleteObject(brush);
}

static void DrawAeroSpaceBar(HDC hdc, const RECT &bar, ULONGLONG used, ULONGLONG total)
{
    const BOOL low = total - used <= total / 10;
    const INT height = bar.bottom - bar.top - 2, half = height / 2;
    const INT end = bar.left + 1 + (INT)(used * (ULONGLONG)(bar.right - bar.left - 2) / total);
    HBRUSH frame = CreateSolidBrush(RGB(0xBC, 0xBC, 0xBC));

    FrameRect(hdc, &bar, frame);
    DeleteObject(frame);
    for (INT row = 0; row < height; ++row)
    {
        const INT y = bar.top + 1 + row;
        COLORREF edge, core;

        if (row < half)
        {
            edge = low ? AeroRamp(RGB(0xF2, 0x7C, 0x7C), RGB(0xE0, 0x4A, 0x4A), row, half) :
                         AeroRamp(RGB(0x35, 0xCC, 0xF2), RGB(0x30, 0xB0, 0xD6), row, half);
            core = low ? AeroRamp(RGB(0xFA, 0xA8, 0xA8), RGB(0xEC, 0x70, 0x70), row, half) :
                         AeroRamp(RGB(0x68, 0xE0, 0xF8), RGB(0x64, 0xD4, 0xE8), row, half);
        }
        else
        {
            edge = low ? RGB(0xA8, 0x10, 0x10) : AeroRamp(RGB(0x00, 0x5E, 0x80), RGB(0x00, 0x48, 0x6A), row - half, height - half);
            core = low ? RGB(0xD0, 0x26, 0x26) : AeroRamp(RGB(0x12, 0x9E, 0xB6), RGB(0x00, 0x98, 0xB0), row - half, height - half);
        }
        FillAeroRow(hdc, bar.left + 1, y, bar.right - 1, row < half ? RGB(0xFB, 0xFB, 0xFB) : AeroRamp(RGB(0xF8, 0xF8, 0xF8), RGB(0xFF, 0xFF, 0xFF), row - half, height - half));
        for (INT x = bar.left + 1; x < end; ++x)
        {
            const INT side = min(x - bar.left - 1, end - 1 - x), reach = min(7, max(1, (end - bar.left - 1) / 2));

            SetPixelV(hdc, x, y, side >= reach ? core : AeroRamp(edge, core, side, reach + 1));
        }
    }
}

static void DrawAeroSelection(HDC hdc, const RECT &cell, BOOL selected, BOOL hot, BOOL focus)
{
    static const struct
    {
        COLORREF from, to, edge;
    } looks[] = { { RGB(0xFA, 0xFB, 0xFD), RGB(0xEB, 0xF3, 0xFD), RGB(0xB8, 0xD6, 0xFB) },
                  { RGB(0xDC, 0xEB, 0xFC), RGB(0xC1, 0xDB, 0xFC), RGB(0x7D, 0xA2, 0xCE) },
                  { RGB(0xF8, 0xF8, 0xF8), RGB(0xE5, 0xE5, 0xE5), RGB(0xD9, 0xD9, 0xD9) } };
    const auto &look = looks[!selected ? 0 : focus || hot ? 1 : 2];
    HPEN pen = CreatePen(PS_SOLID, 1, look.edge);
    HGDIOBJ oldPen = SelectObject(hdc, pen), oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));

    for (INT y = cell.top + 1; y < cell.bottom - 1; ++y)
        FillAeroRow(hdc, cell.left + 1, y, cell.right - 1, AeroRamp(look.from, look.to, y - cell.top, cell.bottom - cell.top));
    RoundRect(hdc, cell.left, cell.top, cell.right, cell.bottom, 4, 4);
    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

void CDefView::DrawAeroListItem(NMLVCUSTOMDRAW *pDraw)
{
    const BOOL selected = !!(pDraw->nmcd.uItemState & CDIS_SELECTED);
    const BOOL hot = m_HostGridHot && pDraw->nmcd.lItemlParam == m_HostGridHot;
    HWND header = ListView_GetHeader(m_ListView.m_hWnd);
    RECT cell = pDraw->nmcd.rc, column;

    if (selected || hot)
    {
        const INT count = m_FolderSettings.ViewMode == FVM_DETAILS && header ? Header_GetItemCount(header) : 0;

        if (count > 0 && Header_GetItemRect(header, Header_OrderToIndex(header, count - 1), &column))
        {
            ::MapWindowPoints(header, m_ListView, (POINT *)&column, 2);
            cell.right = column.right;
            if (Header_GetItemRect(header, Header_OrderToIndex(header, 0), &column))
            {
                ::MapWindowPoints(header, m_ListView, (POINT *)&column, 2);
                cell.left = column.left + MulDiv(3, GetDpiForWindow(m_ListView), 96);
            }
        }
        DrawAeroSelection(pDraw->nmcd.hdc, cell, selected, hot, ::GetFocus() == m_ListView);
    }
    pDraw->nmcd.uItemState &= ~CDIS_SELECTED;
    pDraw->clrText = RGB(0, 0, 0);
    pDraw->clrTextBk = CLR_NONE;
}

void CDefView::DrawAeroListIcon(NMLVCUSTOMDRAW *pDraw)
{
    LVITEMW item = { LVIF_IMAGE | LVIF_STATE, (INT)pDraw->nmcd.dwItemSpec };
    const BOOL large = m_FolderSettings.ViewMode == FVM_ICON || m_FolderSettings.ViewMode == FVM_TILE;
    HIMAGELIST icons = ListView_GetImageList(m_ListView, large ? LVSIL_NORMAL : LVSIL_SMALL);
    INT width, height;
    RECT rect;

    item.stateMask = LVIS_OVERLAYMASK | LVIS_CUT | LVIS_SELECTED;
    if (!icons || !ListView_GetItem(m_ListView, &item) || (item.state & (LVIS_SELECTED | LVIS_CUT)) != LVIS_SELECTED ||
        !ImageList_GetIconSize(icons, &width, &height) ||
        !ListView_GetItemRect(m_ListView, item.iItem, &rect, LVIR_ICON))
        return;
    if (large)
        OffsetRect(&rect, (rect.right - rect.left - width) / 2, (rect.bottom - rect.top - height) / 2);
    ImageList_Draw(icons, item.iImage, pDraw->nmcd.hdc, rect.left, rect.top,
                   ILD_TRANSPARENT | (item.state & LVIS_OVERLAYMASK));
}

void CDefView::DrawAeroComputerItem(NMLVCUSTOMDRAW *pDraw, PCUITEMID_CHILD pidl)
{
    const UINT dpi = ComputerViewDpi();
    const DWORD spacing = ListView_GetItemSpacing(m_ListView, FALSE);
    const INT iconSize = MulDiv(48, dpi, 96), line = MulDiv(16, dpi, 96);
    const BOOL selected = !!(pDraw->nmcd.uItemState & CDIS_SELECTED), hot = !!(pDraw->nmcd.uItemState & CDIS_HOT);
    const COMPUTER_TILE *tile = GetComputerTile(pidl, iconSize);
    HIMAGELIST imageList = ListView_GetImageList(m_ListView, LVSIL_NORMAL);
    INT iconWidth = GetSystemMetrics(SM_CXICON), iconHeight;
    HDC hdc = pDraw->nmcd.hdc;
    POINT position;

    if (imageList)
        ImageList_GetIconSize(imageList, &iconWidth, &iconHeight);
    if (!tile || !m_ListView.GetItemPosition((INT)pDraw->nmcd.dwItemSpec, &position))
        return;
    position.x -= (LOWORD(spacing) - iconWidth) / 2;
    RECT cell = { position.x + 1, position.y + 1, position.x + LOWORD(spacing) - 2, position.y + HIWORD(spacing) - 1 };
    if (selected || hot)
        DrawAeroSelection(hdc, cell, selected, hot, TRUE);
    const INT middle = position.y + HIWORD(spacing) / 2;
    if (tile->icon)
        DrawIconEx(hdc, position.x + MulDiv(4, dpi, 96) + (iconSize - tile->drawWidth) / 2, middle - tile->drawHeight / 2,
                   tile->icon, tile->drawWidth, tile->drawHeight, 0, NULL, DI_NORMAL);

    const BOOL drive = IsComputerDriveItem(pidl) && tile->hasSpace;
    RECT text = { position.x + MulDiv(56, dpi, 96), middle - line / 2, position.x + MulDiv(245, dpi, 96), middle + line / 2 };
    HFONT font = (HFONT)m_ListView.SendMessage(WM_GETFONT);
    HGDIOBJ oldFont = font ? SelectObject(hdc, font) : NULL;

    if (drive)
        OffsetRect(&text, 0, -MulDiv(16, dpi, 96));
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(0, 0, 0));
    DrawTextW(hdc, tile->name, -1, &text, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (drive)
    {
        const ULONGLONG total = tile->totalBytes.QuadPart, freeBytes = min(total, tile->freeBytes.QuadPart);
        const RECT bar = { text.left, middle - MulDiv(6, dpi, 96), text.right, middle + MulDiv(7, dpi, 96) };
        WCHAR freeText[32], totalText[32], format[80], capacity[128];

        if (total)
            DrawAeroSpaceBar(hdc, bar, total - freeBytes, total);
        StrFormatByteSizeW(freeBytes, freeText, _countof(freeText));
        StrFormatByteSizeW(total, totalText, _countof(totalText));
        if (!LoadStringW(shell32_hInstance, IDS_COMPUTER_FREE_SPACE, format, _countof(format)))
            StringCchCopyW(format, _countof(format), L"%s / %s");
        StringCchPrintfW(capacity, _countof(capacity), format, freeText, totalText);
        OffsetRect(&text, 0, MulDiv(31, dpi, 96));
        SetTextColor(hdc, RGB(0x6D, 0x6D, 0x6D));
        DrawTextW(hdc, capacity, -1, &text, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
    }
    if (oldFont)
        SelectObject(hdc, oldFont);
}

void CDefView::DrawComputerItem(NMLVCUSTOMDRAW *pDraw)
{
    const INT item = (INT)pDraw->nmcd.dwItemSpec;
    PCUITEMID_CHILD pidl = _PidlByItem(item);
    if (!pidl)
        return;
    if (HostAeroLook())
    {
        DrawAeroComputerItem(pDraw, pidl);
        return;
    }
    if (m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID)
    {
        DrawHostComputerCard(pDraw, pidl);
        return;
    }

    const UINT dpi = ComputerViewDpi();
    const INT padding = MulDiv(6, dpi, 96);
    const INT iconSize = MulDiv(48, dpi, 96);
    const INT textGap = MulDiv(10, dpi, 96);
    RECT itemRect = pDraw->nmcd.rc;
    InflateRect(&itemRect, -padding, -padding);

    const BOOL selected = !!(pDraw->nmcd.uItemState & CDIS_SELECTED);
    const BOOL hot = !!(pDraw->nmcd.uItemState & CDIS_HOT);
    HIGHCONTRASTW highContrast = { sizeof(highContrast) };
    const BOOL isHighContrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(highContrast), &highContrast, 0) &&
                                (highContrast.dwFlags & HCF_HIGHCONTRASTON);
    if (selected || hot)
    {
        const COLORREF background = ComputerViewBackgroundColor();
        COLORREF fillColor, borderColor;
        if (isHighContrast && selected)
        {
            fillColor = GetSysColor(COLOR_HIGHLIGHT);
            borderColor = GetSysColor(COLOR_HIGHLIGHTTEXT);
        }
        else
        {
            const BOOL darkView = GetRValue(background) + GetGValue(background) + GetBValue(background) < (128 * 3);
            const INT delta = selected && hot ? 32 : selected ? 24 : 14;
            const INT direction = darkView ? 1 : -1;
            fillColor = RGB(max(0, min(255, GetRValue(background) + direction * delta)), max(0, min(255, GetGValue(background) + direction * delta)), max(0, min(255, GetBValue(background) + direction * delta)));
            borderColor = RGB(max(0, min(255, GetRValue(fillColor) + direction * 16)), max(0, min(255, GetGValue(fillColor) + direction * 16)), max(0, min(255, GetBValue(fillColor) + direction * 16)));
        }

        HBRUSH fillBrush = CreateSolidBrush(fillColor);
        HPEN borderPen = CreatePen(PS_SOLID, 1, borderColor);
        HGDIOBJ oldBrush = SelectObject(pDraw->nmcd.hdc, fillBrush);
        HGDIOBJ oldPen = SelectObject(pDraw->nmcd.hdc, borderPen);
        const INT radius = max(4, MulDiv(6, dpi, 96));
        RoundRect(pDraw->nmcd.hdc, itemRect.left, itemRect.top, itemRect.right, itemRect.bottom, radius, radius);
        SelectObject(pDraw->nmcd.hdc, oldPen);
        SelectObject(pDraw->nmcd.hdc, oldBrush);
        DeleteObject(borderPen);
        DeleteObject(fillBrush);
    }

    const COMPUTER_TILE *tile = GetComputerTile(pidl, iconSize);
    if (!tile)
        return;
    const INT iconLeft = itemRect.left + ((iconSize - tile->drawWidth) / 2);
    const INT iconTop = itemRect.top + ((itemRect.bottom - itemRect.top - tile->drawHeight) / 2);
    if (tile->icon)
        DrawIconEx(pDraw->nmcd.hdc, iconLeft, iconTop, tile->icon, tile->drawWidth, tile->drawHeight, 0, NULL, DI_NORMAL);

    RECT textRect = itemRect;
    textRect.left += iconSize + textGap;
    SetBkMode(pDraw->nmcd.hdc, TRANSPARENT);
    SetTextColor(pDraw->nmcd.hdc, isHighContrast && selected ?
                 GetSysColor(COLOR_HIGHLIGHTTEXT) : ExplorerContentTextColor());

    RECT nameRect = textRect;
    if (!IsComputerDriveItem(pidl))
        nameRect.top += ((nameRect.bottom - nameRect.top) - MulDiv(20, dpi, 96)) / 2;
    nameRect.bottom = nameRect.top + MulDiv(20, dpi, 96);
    DrawTextW(pDraw->nmcd.hdc, tile->name, -1, &nameRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (IsComputerDriveItem(pidl))
    {
        ULARGE_INTEGER freeBytes = tile->freeBytes, totalBytes = tile->totalBytes;
        if (tile->hasSpace)
        {
            RECT barRect = textRect;
            barRect.top += MulDiv(24, dpi, 96);
            barRect.bottom = barRect.top + max(4, MulDiv(10, dpi, 96));
            barRect.right -= padding;
            const COLORREF viewColor = ComputerViewBackgroundColor();
            const BOOL darkView = GetRValue(viewColor) + GetGValue(viewColor) + GetBValue(viewColor) < (128 * 3);
            HBRUSH remainingBrush = CreateSolidBrush(RGB(227, 228, 231));
            FillRect(pDraw->nmcd.hdc, &barRect, remainingBrush);

            const ULONGLONG usedBytes = totalBytes.QuadPart - min(totalBytes.QuadPart, freeBytes.QuadPart);
            RECT usedRect = barRect;
            usedRect.right = usedRect.left + (INT)((usedBytes * (barRect.right - barRect.left)) / totalBytes.QuadPart);
            const BOOL lowSpace = freeBytes.QuadPart <= totalBytes.QuadPart / 10;
            HBRUSH usedBrush = CreateSolidBrush(lowSpace ? RGB(203, 52, 52) :
                                                darkView ? RGB(84, 167, 212) : RGB(42, 130, 218));
            FillRect(pDraw->nmcd.hdc, &usedRect, usedBrush);
            DeleteObject(usedBrush);
            DeleteObject(remainingBrush);

            WCHAR freeText[32], totalText[32], format[80], capacityText[128];
            StrFormatByteSizeW(freeBytes.QuadPart, freeText, _countof(freeText));
            StrFormatByteSizeW(totalBytes.QuadPart, totalText, _countof(totalText));
            if (LoadStringW(shell32_hInstance, IDS_COMPUTER_FREE_SPACE, format, _countof(format)))
                StringCchPrintfW(capacityText, _countof(capacityText), format, freeText, totalText);
            else
                StringCchPrintfW(capacityText, _countof(capacityText), L"%s / %s", freeText, totalText);
            RECT capacityRect = textRect;
            capacityRect.top = barRect.bottom + MulDiv(3, dpi, 96);
            DrawTextW(pDraw->nmcd.hdc, capacityText, -1, &capacityRect, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
    }

    if ((pDraw->nmcd.uItemState & CDIS_FOCUS) && (pDraw->nmcd.uItemState & CDIS_SELECTED))
        DrawFocusRect(pDraw->nmcd.hdc, &itemRect);
}

// ##### helperfunctions for communication with ICommDlgBrowser #####

HRESULT CDefView::IncludeObject(PCUITEMID_CHILD pidl)
{
    HRESULT ret = S_OK;
    if (m_pCommDlgBrowser && !(GetCommDlgViewFlags() & CDB2GVF_NOINCLUDEITEM))
    {
        TRACE("ICommDlgBrowser::IncludeObject pidl=%p\n", pidl);
        ret = m_pCommDlgBrowser->IncludeObject(this, pidl);
        TRACE("-- returns 0x%08x\n", ret);
    }
    else if (m_pFolderFilter)
    {
        ret = m_pFolderFilter->ShouldShow(m_pSFParent, m_pidlParent, pidl);
    }
    return ret;
}

HRESULT CDefView::OnDefaultCommand()
{
    HRESULT ret = S_FALSE;

    if (m_pCommDlgBrowser.p != NULL)
    {
        TRACE("ICommDlgBrowser::OnDefaultCommand\n");
        ret = m_pCommDlgBrowser->OnDefaultCommand(this);
        TRACE("-- returns 0x%08x\n", ret);
    }

    return ret;
}

HRESULT CDefView::OnStateChange(UINT uFlags)
{
    HRESULT ret = S_FALSE;

    if (m_pCommDlgBrowser.p != NULL)
    {
        TRACE("ICommDlgBrowser::OnStateChange flags=%x\n", uFlags);
        ret = m_pCommDlgBrowser->OnStateChange(this, uFlags);
        TRACE("--\n");
    }

    return ret;
}
/**********************************************************
 *    set the toolbar of the filedialog buttons
 *
 * - activates the buttons from the shellbrowser according to
 *   the view state
 */
void CDefView::CheckToolbar()
{
    LRESULT result;

    TRACE("\n");

    if (m_pCommDlgBrowser != NULL)
    {
        m_pShellBrowser->SendControlMsg(FCW_TOOLBAR, TB_CHECKBUTTON,
                                      FCIDM_TB_SMALLICON, (m_FolderSettings.ViewMode == FVM_LIST) ? TRUE : FALSE, &result);
        m_pShellBrowser->SendControlMsg(FCW_TOOLBAR, TB_CHECKBUTTON,
                                      FCIDM_TB_REPORTVIEW, (m_FolderSettings.ViewMode == FVM_DETAILS) ? TRUE : FALSE, &result);
        m_pShellBrowser->SendControlMsg(FCW_TOOLBAR, TB_ENABLEBUTTON,
                                      FCIDM_TB_SMALLICON, TRUE, &result);
        m_pShellBrowser->SendControlMsg(FCW_TOOLBAR, TB_ENABLEBUTTON,
                                      FCIDM_TB_REPORTVIEW, TRUE, &result);
    }
}

void CDefView::UpdateStatusbar()
{
    WCHAR szFormat[MAX_PATH];
    WCHAR szPartText[MAX_PATH];
    UINT cSelectedItems;

    if (!m_ListView)
        return;

    cSelectedItems = m_ListView.GetSelectedCount();
    if (cSelectedItems)
    {
        LoadStringW(shell32_hInstance, IDS_OBJECTS_SELECTED, szFormat, _countof(szFormat));
        StringCchPrintfW(szPartText, _countof(szPartText), szFormat, cSelectedItems);
    }
    else
    {
        LoadStringW(shell32_hInstance, IDS_OBJECTS, szFormat, _countof(szFormat));
        StringCchPrintfW(szPartText, _countof(szPartText), szFormat, m_ListView.GetItemCount());
    }

    LRESULT lResult;
    m_pShellBrowser->SendControlMsg(FCW_STATUS, SB_SETTEXT, 0, (LPARAM)szPartText, &lResult);

    // Don't bother with the extra processing if we only have one StatusBar part
    if (m_isFullStatusBar)
    {
        UINT64 uTotalFileSize = 0;
        WORD uFileFlags = LVNI_ALL;
        INT nItem = -1;
        bool bIsOnlyFoldersSelected = true;

        // If we have something selected then only count selected file sizes
        if (cSelectedItems)
        {
            uFileFlags = LVNI_SELECTED;
        }

        while ((nItem = m_ListView.GetNextItem(nItem, uFileFlags)) >= 0)
        {
            PCUITEMID_CHILD pidl = _PidlByItem(nItem);

            uTotalFileSize += _ILGetFileSize(pidl, NULL, 0);

            if (!_ILIsFolder(pidl))
            {
                bIsOnlyFoldersSelected = false;
            }
        }

        // Don't show the file size text if there is 0 bytes in the folder
        // OR we only have folders selected
        if ((cSelectedItems && !bIsOnlyFoldersSelected) || uTotalFileSize)
            StrFormatByteSizeW(uTotalFileSize, szPartText, _countof(szPartText));
        else
            *szPartText = 0;

        m_pShellBrowser->SendControlMsg(FCW_STATUS, SB_SETTEXT, 1, (LPARAM)szPartText, &lResult);
    }

    SFGAOF att = 0;
    if (cSelectedItems > 0)
    {
        UINT maxquery = 42; // Checking the attributes can be slow, only check small selections (_DoCopyToMoveToFolder will verify the full array)
        att = SFGAO_CANCOPY | SFGAO_CANMOVE;
        if (cSelectedItems <= maxquery && (!GetSelections() || FAILED(m_pSFParent->GetAttributesOf(m_cidl, m_apidl, &att))))
            att = 0;
    }
    m_pShellBrowser->SendControlMsg(FCW_TOOLBAR, TB_ENABLEBUTTON, FCIDM_SHVIEW_COPYTO, (att & SFGAO_CANCOPY) != 0, &lResult);
    m_pShellBrowser->SendControlMsg(FCW_TOOLBAR, TB_ENABLEBUTTON, FCIDM_SHVIEW_MOVETO, (att & SFGAO_CANMOVE) != 0, &lResult);
}

void CDefView::UpdateStatusbarLocation()
{
    LRESULT lResult;
    LPARAM pIcon = NULL;
    WCHAR szPartText[MAX_PATH];
    *szPartText = 0;
    if (m_isFullStatusBar)
    {
        // If we are in a Recycle Bin then show no text for the location part
        int csidl;
        if (!IsSpecialFolder(csidl) || (csidl != CSIDL_NETWORK && csidl != CSIDL_BITBUCKET))
        {
            LoadStringW(shell32_hInstance, IDS_MYCOMPUTER, szPartText, _countof(szPartText));
            pIcon = (LPARAM)m_hMyComputerIcon;
        }
        /*else if (csidl == CSIDL_NETWORK) // TODO: Figure out the type of share (My Computer/Local Intranet/Internet?)
        {
            ImageList_GetIconSize(ListView_GetImageList(m_ListView, LVSIL_SMALL), &x, &y);
            pIcon = (LPARAM)LoadImage(shell32_hInstance, MAKEINTRESOURCEW(IDI_SHELL_MY_NETWORK_PLACES),
                                      IMAGE_ICON, x, y, LR_SHARED);
        }*/
    }
    m_pShellBrowser->SendControlMsg(FCW_STATUS, SB_SETICON, 2, pIcon, &lResult);
    m_pShellBrowser->SendControlMsg(FCW_STATUS, SB_SETTEXT, 2, (LPARAM)szPartText, &lResult);
}

LRESULT CDefView::OnUpdateStatusbar(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    m_ScheduledStatusbarUpdate = false;
    UpdateStatusbar();
    return 0;
}

LRESULT CDefView::OnArrangeComputer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    ArrangeComputerView();
    if (IsComputerTileView())
        m_ListView.InvalidateRect(NULL, TRUE);
    return 0;
}


// ##### helperfunctions for initializing the view #####

// creates the list view window
BOOL CDefView::CreateList()
{
    DWORD dwStyle, dwExStyle, ListExStyle;
    TRACE("%p\n", this);

    dwStyle = WS_TABSTOP | WS_CHILDWINDOW | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | LVS_SHAREIMAGELISTS | LVS_EDITLABELS;
    if (!(m_FolderSettings.fFlags & FWF_NOICONS))
        dwStyle |= WS_VISIBLE;
    dwExStyle = (m_FolderSettings.fFlags & FWF_NOCLIENTEDGE) ? 0 : WS_EX_CLIENTEDGE;
    ListExStyle = LVS_EX_INFOTIP | LVS_EX_LABELTIP;

    if (m_FolderSettings.fFlags & FWF_DESKTOP)
    {
        m_FolderSettings.fFlags |= FWF_NOCLIENTEDGE;
        dwStyle |= LVS_ALIGNLEFT | LVS_NOSCROLL;
        // LVS_EX_REGIONAL?
    }
    else
    {
        dwStyle |= LVS_SHOWSELALWAYS; // MSDN says FWF_SHOWSELALWAYS is deprecated, always turn on for folders
        dwStyle |= (m_FolderSettings.fFlags & FWF_ALIGNLEFT) ? LVS_ALIGNLEFT : LVS_ALIGNTOP;
#if 0 // FIXME: Temporarily disabled until ListView is fixed (CORE-19624, CORE-19818)
        ListExStyle |= LVS_EX_DOUBLEBUFFER;
#endif
    }

    switch (m_FolderSettings.ViewMode)
    {
        case FVM_ICON:
            dwStyle |= LVS_ICON;
            break;
        case FVM_DETAILS:
            dwStyle |= LVS_REPORT;
            break;
        case FVM_SMALLICON:
            dwStyle |= LVS_SMALLICON;
            break;
        case FVM_LIST:
            dwStyle |= LVS_LIST;
            break;
        default:
            dwStyle |= LVS_LIST;
            break;
    }

    if ((m_FolderSettings.fFlags & FWF_AUTOARRANGE) && !IsComputerTileView())
        dwStyle |= LVS_AUTOARRANGE;

    if (m_FolderSettings.fFlags & FWF_SNAPTOGRID)
        ListExStyle |= LVS_EX_SNAPTOGRID;

    if (m_FolderSettings.fFlags & FWF_SINGLESEL)
        dwStyle |= LVS_SINGLESEL;

    if (m_FolderSettings.fFlags & FWF_FULLROWSELECT)
        ListExStyle |= LVS_EX_FULLROWSELECT;

    ListExStyle |= GetItemActivateFlags();
    if (ListExStyle & LVS_EX_ONECLICKACTIVATE)
        ListExStyle |= SHELL_GetIconUnderlineFlags();

    if (m_FolderSettings.fFlags & FWF_NOCOLUMNHEADER)
        dwStyle |= LVS_NOCOLUMNHEADER;

    if (m_FolderSettings.fFlags & FWF_NOSCROLL)
        dwStyle |= LVS_NOSCROLL;

#if 0
    // FIXME: Because this is a negative, everyone gets the new flag by default unless they
    // opt out. This code should be enabled when shell looks like Vista instead of 2003
    if (!(m_FolderSettings.fFlags & FWF_NOHEADERINALLVIEWS))
        ListExStyle |= LVS_EX_HEADERINALLVIEWS;
#endif

    if (m_FolderSettings.fFlags & FWF_NOCLIENTEDGE)
        dwExStyle &= ~WS_EX_CLIENTEDGE;

    RECT rcListView = {0,0,0,0};
    m_ListView.Create(m_hWnd, rcListView, L"FolderView", dwStyle, dwExStyle, ID_LISTVIEW);

    if (!m_ListView)
        return FALSE;

    m_ListView.SetExtendedListViewStyle(ListExStyle);
    UpdateHostHeader();

    /* Enumeration finishes asynchronously, after the desktop can be shown.
     * Make its list view transparent before the first paint instead of
     * covering the wallpaper with COLOR_WINDOW until FinishFillList. */
    if (m_FolderSettings.fFlags & FWF_DESKTOP)
        UpdateListColors();

    /*  UpdateShellSettings(); */
    return TRUE;
}

void CDefView::UpdateListColors()
{
    if (m_FolderSettings.fFlags & FWF_DESKTOP)
    {
        /* Check if drop shadows option is enabled */
        BOOL bDropShadow = FALSE;
        DWORD cbDropShadow = sizeof(bDropShadow);

        /*
         * The desktop ListView always take the default desktop colours, by
         * remaining transparent and letting user32/win32k paint itself the
         * desktop background color, if any.
         */
        m_ListView.SetBkColor(CLR_NONE);

        SHGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                     L"ListviewShadow", NULL, &bDropShadow, &cbDropShadow);
        if (bDropShadow)
        {
            /* Set the icon background transparent */
            m_ListView.SetTextBkColor(CLR_NONE);
            m_ListView.SetTextColor(RGB(255, 255, 255));
            m_ListView.SetExtendedListViewStyle(LVS_EX_TRANSPARENTSHADOWTEXT, LVS_EX_TRANSPARENTSHADOWTEXT);
        }
        else
        {
            /* Set the icon background as the same colour as the desktop */
            COLORREF crDesktop = GetSysColor(COLOR_DESKTOP);
            m_ListView.SetTextBkColor(crDesktop);
            if (GetRValue(crDesktop) + GetGValue(crDesktop) + GetBValue(crDesktop) > 128 * 3)
                m_ListView.SetTextColor(RGB(0, 0, 0));
            else
                m_ListView.SetTextColor(RGB(255, 255, 255));
            m_ListView.SetExtendedListViewStyle(0, LVS_EX_TRANSPARENTSHADOWTEXT);
        }
    }
    else
    {
        m_ListView.SetTextBkColor(ComputerViewBackgroundColor());
        m_ListView.SetTextColor(ExplorerContentTextColor());

        // Background is painted by the parent via WM_PRINTCLIENT
        m_ListView.SetExtendedListViewStyle(LVS_EX_TRANSPARENTBKGND, LVS_EX_TRANSPARENTBKGND);
    }
}

// adds all needed columns to the shellview
BOOL CDefView::InitList()
{
    HIMAGELIST big_icons, small_icons;

    TRACE("%p\n", this);

    m_ListView.DeleteAllItems();

    Shell_GetImageLists(&big_icons, &small_icons);
    m_ListView.SetImageList(big_icons, LVSIL_NORMAL);
    m_ListView.SetImageList(small_icons, LVSIL_SMALL);

    m_hMenuArrangeModes = CreateMenu();

    SIZE_T *pColumns = m_LoadColumnsList ? (SIZE_T*)DPA_GetPtrPtr(m_LoadColumnsList) : NULL;
    UINT ColumnCount = pColumns ? DPA_GetPtrCount(m_LoadColumnsList) : 0;
    SIZE_T Template[4];
    const UINT TemplateCount = GenericFolderColumns(Template);
    m_TemplateColumns = FALSE;
    if (!pColumns && TemplateCount > 1)
    {
        pColumns = Template;
        ColumnCount = TemplateCount;
        m_TemplateColumns = ColumnCount == _countof(Template);
    }
    else if (!pColumns)
        ColumnCount = 0;
    m_HostColumnWidths = m_TemplateColumns;
    LoadColumns(pColumns, ColumnCount);
    if (m_FolderSettings.ViewMode == FVM_CONTENT)
        SetCurrentViewMode(FVM_CONTENT);
    if (m_sortInfo.bColumnIsFolderColumn)
    {
        m_sortInfo.bColumnIsFolderColumn = FALSE;
        HRESULT hr = MapFolderColumnToListColumn(m_sortInfo.ListColumn);
        m_sortInfo.ListColumn = SUCCEEDED(hr) ? hr : 0;
    }
    return TRUE;
}

/**********************************************************
* Column handling
*/
static HRESULT SHGetLVColumnSubItem(HWND List, UINT Col)
{
    LVCOLUMN lvc;
    lvc.mask = LVCF_SUBITEM;
    if (!ListView_GetColumn(List, Col, &lvc))
        return E_FAIL;
    else
        return lvc.iSubItem;
}

HRESULT CDefView::MapFolderColumnToListColumn(UINT FoldCol)
{
    // This function is only called during column management, performance is not critical.
    for (UINT i = 0;; ++i)
    {
        HRESULT r = SHGetLVColumnSubItem(m_ListView.m_hWnd, i);
        if ((UINT)r == FoldCol)
            return i;
        else if (FAILED(r))
            return r;
    }
}

HRESULT CDefView::MapListColumnToFolderColumn(UINT ListCol)
{
    // This function is called every time a LVITEM::iSubItem is mapped to
    // a folder column (calls to GetDetailsOf etc.) and should be fast.
    if (m_ListToFolderColMap)
    {
        UINT count = DPA_GetPtrCount(m_ListToFolderColMap);
        if (ListCol < count)
        {
            HRESULT col = (INT)(INT_PTR)DPA_FastGetPtr(m_ListToFolderColMap, ListCol);
            assert(col >= 0 && col == SHGetLVColumnSubItem(m_ListView.m_hWnd, ListCol));
            return col;
        }
        else if (count)
        {
            TRACE("m_ListToFolderColMap cache miss while mapping %d\n", ListCol);
        }
    }
    return SHGetLVColumnSubItem(m_ListView.m_hWnd, ListCol);
}

HRESULT CDefView::GetDetailsByFolderColumn(PCUITEMID_CHILD pidl, UINT FoldCol, SHELLDETAILS &sd)
{
    // According to learn.microsoft.com/en-us/windows/win32/shell/sfvm-getdetailsof
    // the query order is IShellFolder2, IShellDetails, SFVM_GETDETAILSOF.
    HRESULT hr = E_FAIL;
    if (m_pSF2Parent)
    {
        hr = m_pSF2Parent->GetDetailsOf(pidl, FoldCol, &sd);
    }
    if (FAILED(hr) && m_pSDParent)
    {
        hr = m_pSDParent->GetDetailsOf(pidl, FoldCol, &sd);
    }
#if 0 // TODO
    if (FAILED(hr))
    {
        FIXME("Try SFVM_GETDETAILSOF\n");
    }
#endif
    return hr;
}

HRESULT CDefView::GetDetailsByListColumn(PCUITEMID_CHILD pidl, UINT ListCol, SHELLDETAILS &sd)
{
    HRESULT hr = MapListColumnToFolderColumn(ListCol);
    if (SUCCEEDED(hr))
        return GetDetailsByFolderColumn(pidl, hr, sd);
    ERR("Unable to determine folder column from list column %d\n", (int) ListCol);
    return hr;
}

UINT CDefView::GenericFolderColumns(SIZE_T *Columns)
{
    const PROPERTYKEY *const keys[] = {&PKEYSHELL32_Name, &PKEY_DateModified, &PKEY_ItemTypeText, &PKEY_Size};
    CComPtr<IExplorerBrowser> browser;
    UINT count = 0;

    m_TemplateTypeColumn = (UINT)-1;
    if (!m_pSF2Parent || !m_pShellBrowser ||
        FAILED(m_pShellBrowser->QueryInterface(IID_PPV_ARG(IExplorerBrowser, &browser))))
        return 0;
    for (UINT key = 0; key < _countof(keys); ++key)
    {
        for (UINT column = 0; column < 64; ++column)
        {
            SHCOLUMNID scid;

            if (FAILED(m_pSF2Parent->MapColumnToSCID(column, &scid)))
                break;
            if (IsEqualPropertyKey(scid, *keys[key]))
            {
                if (keys[key] == &PKEY_ItemTypeText)
                    m_TemplateTypeColumn = column;
                Columns[count++] = column;
                break;
            }
        }
    }
    if (count && LOWORD(Columns[0]) != 0)
        count = 0;
    return count;
}

HRESULT CDefView::LoadColumn(UINT FoldCol, UINT ListCol, BOOL Insert, UINT ForceWidth)
{
    WCHAR buf[MAX_PATH];
    SHELLDETAILS sd;
    HRESULT hr;

    sd.str.uType = !STRRET_WSTR; // Make sure "uninitialized" uType is not WSTR
    hr = GetDetailsByFolderColumn(NULL, FoldCol, sd);
    if (FAILED(hr))
        return hr;
    hr = StrRetToStrNW(buf, _countof(buf), &sd.str, NULL);
    if (FAILED(hr))
        return hr;
    if (FoldCol == m_TemplateTypeColumn)
        LoadStringW(shell32_hInstance, IDS_SHV_COLUMN_TYPE, buf, _countof(buf));

    UINT chavewidth = CalculateCharWidth(m_ListView.m_hWnd);
    if (!chavewidth)
        chavewidth = 6; // 6 is a reasonable default fallback

    LVCOLUMN lvc;
    lvc.mask = LVCF_TEXT | LVCF_FMT | LVCF_WIDTH | LVCF_SUBITEM;
    lvc.pszText = buf;
    lvc.fmt = sd.fmt;
    lvc.cx = ForceWidth ? ForceWidth : (sd.cxChar * chavewidth); // FIXME: DPI?
    lvc.iSubItem = FoldCol; // Used by MapFolderColumnToListColumn & MapListColumnToFolderColumn
    if ((int)ListCol == -1)
    {
        assert(Insert); // You can insert at the end but you can't change something that is not there
        if (Insert)
            ListCol = 0x7fffffff;
    }
    if (Insert)
        ListView_InsertColumn(m_ListView.m_hWnd, ListCol, &lvc);
    else
        ListView_SetColumn(m_ListView.m_hWnd, ListCol, &lvc);
    return S_OK;
}

HRESULT CDefView::LoadColumns(SIZE_T *pColList, UINT ColListCount)
{
    HWND hWndHdr = ListView_GetHeader(m_ListView.m_hWnd);
    UINT newColCount = 0, oldColCount = Header_GetItemCount(hWndHdr);
    UINT width = 0, foldCol, i;
    HRESULT hr = S_FALSE;

    m_ListView.SetRedraw(FALSE);
    for (i = 0, foldCol = 0;; ++foldCol)
    {
        if (newColCount >= 0xffff)
            break; // CompareIDs limit reached

        if (pColList)
        {
            if (i >= ColListCount)
                break;
            width = HIWORD(pColList[i]);
            foldCol = LOWORD(pColList[i++]);
        }

        SHCOLSTATEF state = 0;
        if (!m_pSF2Parent || FAILED(m_pSF2Parent->GetDefaultColumnState(foldCol, &state)))
            state = SHCOLSTATE_TYPE_STR | SHCOLSTATE_ONBYDEFAULT;

        if (foldCol == 0)
        {
            // Force the first column
        }
        else if (state & SHCOLSTATE_HIDDEN)
        {
            continue;
        }
        else if (!pColList && !(state & SHCOLSTATE_ONBYDEFAULT))
        {
            continue;
        }

        bool insert = newColCount >= oldColCount;
        UINT listCol = insert ? -1 : newColCount;
        hr = LoadColumn(foldCol, listCol, insert, width);
        if (FAILED(hr))
        {
            if (!pColList)
                hr = S_OK; // No more items, we are done
            break;
        }
        ++newColCount;
    }
    for (i = newColCount; i < oldColCount; ++i)
    {
        ListView_DeleteColumn(m_ListView.m_hWnd, i);
    }

    m_ListView.SetRedraw(TRUE);
    ColumnListChanged();
    assert(SUCCEEDED(MapFolderColumnToListColumn(0))); // We don't allow turning off the Name column
    if (m_LoadColumnsList)
    {
        DPA_Destroy(m_LoadColumnsList);
        m_LoadColumnsList = NULL;
    }
    return hr;
}

void CDefView::ColumnListChanged()
{
    HDPA cache = m_ListToFolderColMap;
    m_ListToFolderColMap = NULL; // No cache while we are building the cache
    DPA_DeleteAllPtrs(cache);
    for (UINT i = 0;; ++i)
    {
        HRESULT hr = MapListColumnToFolderColumn(i);
        if (FAILED(hr))
            break; // No more columns
        if (!DPA_SetPtr(cache, i, (void*)(INT_PTR) hr))
            break; // Cannot allow holes in the cache, must stop now.
    }
    m_ListToFolderColMap = cache;

    const bool cabinet = IsExplorerCabinetWindow(::GetAncestor(m_hWnd, GA_ROOT));
    const PROPERTYKEY *const keys[] = {&PKEY_DateModified, &PKEY_Size};
    for (UINT i = 0; i < _countof(keys); ++i)
    {
        CONTENT_COLUMN column = {-1};
        if (cabinet && SUCCEEDED(FindListColumnByKey(*keys[i], &column.index)))
        {
            SHELLDETAILS heading;
            if (SUCCEEDED(GetDetailsByListColumn(NULL, column.index, heading)))
                StrRetToBufW(&heading.str, NULL, column.label, _countof(column.label));
        }
        m_ContentColumns[i] = column;
    }

    m_HasExplorerTileColumns = cabinet && !m_IsComputerFolder;
    if (m_HasExplorerTileColumns)
    {
        m_ExplorerTileTypeColumn = -1;
        FindListColumnByKey(PKEY_ItemTypeText, &m_ExplorerTileTypeColumn);
        UpdateExplorerTileLineCount();
    }

    for (;;)
    {
        if (!RemoveMenu(m_hMenuArrangeModes, 0, MF_BYPOSITION))
            break;
    }
    HMENU hMenu = GetSubmenuByID(m_hMenu, FCIDM_MENU_VIEW);
    if (hMenu)
    {
        hMenu = GetSubmenuByID(hMenu, FCIDM_SHVIEW_ARRANGE);
        for (UINT i = DVIDM_ARRANGESORT_FIRST; i <= DVIDM_ARRANGESORT_LAST && hMenu; ++i)
        {
            RemoveMenu(hMenu, i, MF_BYCOMMAND);
        }
        if ((int) GetMenuItemID(hMenu, 0) <= 0)
            RemoveMenu(hMenu, 0, MF_BYPOSITION); // Separator
    }
    WCHAR buf[MAX_PATH];
    LVCOLUMN lvc;
    lvc.mask = LVCF_TEXT;
    lvc.pszText = buf;
    lvc.cchTextMax = _countof(buf);
    for (UINT listCol = 0; listCol < DEFVIEW_ARRANGESORT_MAXENUM; ++listCol)
    {
        if (!ListView_GetColumn(m_ListView.m_hWnd, listCol, &lvc))
            break;
        HRESULT foldCol = MapListColumnToFolderColumn(listCol);
        assert(SUCCEEDED(foldCol));
        DBG_UNREFERENCED_LOCAL_VARIABLE(foldCol);
        AppendMenuItem(m_hMenuArrangeModes, MF_STRING,
                       DVIDM_ARRANGESORT_FIRST + listCol, lvc.pszText, listCol);
        ShellFrame::SetMenuGlyph(m_hMenuArrangeModes, DVIDM_ARRANGESORT_FIRST + listCol, FALSE,
                                 GetSortColumnGlyph(m_pSF2Parent, foldCol));
    }

    ListView_RedrawItems(m_ListView.m_hWnd, 0, 0x7fffffff);
    m_ListView.InvalidateRect(NULL, TRUE);
}

/*************************************************************************
 * ShellView_ListViewCompareItems
 *
 * Compare Function for the Listview (FileOpen Dialog)
 *
 * PARAMS
 *     lParam1       [I] the first ItemIdList to compare with
 *     lParam2       [I] the second ItemIdList to compare with
 *     lpData        [I] The column ID for the header Ctrl to process
 *
 * RETURNS
 *     A negative value if the first item should precede the second,
 *     a positive value if the first item should follow the second,
 *     or zero if the two items are equivalent
 */
INT CALLBACK CDefView::ListViewCompareItems(LPARAM lParam1, LPARAM lParam2, LPARAM lpData)
{
    PCUIDLIST_RELATIVE pidl1 = reinterpret_cast<PCUIDLIST_RELATIVE>(lParam1);
    PCUIDLIST_RELATIVE pidl2 = reinterpret_cast<PCUIDLIST_RELATIVE>(lParam2);
    CDefView *pThis = reinterpret_cast<CDefView*>(lpData);

    HRESULT hres = pThis->m_pSFParent->CompareIDs(pThis->m_sortInfo.FolderColumn, pidl1, pidl2);
    if (FAILED_UNEXPECTEDLY(hres))
        return 0;

    SHORT nDiff = HRESULT_CODE(hres);
    return nDiff * pThis->m_sortInfo.Direction;
}

BOOL CDefView::_Sort(int Col)
{
    HWND hHeader;
    HDITEM hColumn;
    int prevCol = m_sortInfo.ListColumn;
    m_sortInfo.bLoadedFromViewState = FALSE;

    // FIXME: Is this correct? Who sets this style?
    // And if it is set, should it also block sorting using the menu?
    // Any why should it block sorting when the view is loaded initially?
    if (m_ListView.GetWindowLongPtr(GWL_STYLE) & LVS_NOSORTHEADER)
        return TRUE;

    hHeader = ListView_GetHeader(m_ListView.m_hWnd);
    if (Col != -1)
    {
        if (Col >= Header_GetItemCount(hHeader))
        {
            ERR("Sort column out of range\n");
            return FALSE;
        }

        if (prevCol == Col)
            m_sortInfo.Direction *= -1;
        else
            m_sortInfo.Direction = 0;
        m_sortInfo.ListColumn = Col;
    }
    if (!m_sortInfo.Direction)
        m_sortInfo.Direction += 1;

    /* If the sorting column changed, remove the sorting style from the old column */
    if (prevCol != -1 && prevCol != m_sortInfo.ListColumn)
    {
        hColumn.mask = HDI_FORMAT;
        Header_GetItem(hHeader, prevCol, &hColumn);
        hColumn.fmt &= ~(HDF_SORTUP | HDF_SORTDOWN);
        Header_SetItem(hHeader, prevCol, &hColumn);
    }

    /* Set the sorting style on the new column */
    hColumn.mask = HDI_FORMAT;
    Header_GetItem(hHeader, m_sortInfo.ListColumn, &hColumn);
    hColumn.fmt &= ~(HDF_SORTDOWN | HDF_SORTUP);
    hColumn.fmt |= (m_sortInfo.Direction > 0 ?  HDF_SORTUP : HDF_SORTDOWN);
    Header_SetItem(hHeader, m_sortInfo.ListColumn, &hColumn);

    m_sortInfo.FolderColumn = MapListColumnToFolderColumn(m_sortInfo.ListColumn);
    ASSERT(m_sortInfo.Direction == 1 || m_sortInfo.Direction == -1);
    return m_ListView.SortItems(ListViewCompareItems, this);
}

SFGAOF CDefView::GetItemAttributes(PCUITEMID_CHILD pidl, UINT Query)
{
    SFGAOF Attr = (SFGAOF)Query;
    return SUCCEEDED(m_pSFParent->GetAttributesOf(1, &pidl, &Attr)) ? (Attr & Query) : 0;
}

SFGAOF CDefView::GetItemAttributes(int i, UINT Query)
{
    PCUITEMID_CHILD pItem = _PidlByItem(i);
    return pItem ? GetItemAttributes(pItem, Query) : 0;
}

PCUITEMID_CHILD CDefView::_PidlByItem(int i)
{
    if (!m_ListView)
        return nullptr;
    return reinterpret_cast<PCUITEMID_CHILD>(m_ListView.GetItemData(i));
}

PCUITEMID_CHILD CDefView::_PidlByItem(LVITEM& lvItem)
{
    if (!m_ListView)
        return nullptr;
    return reinterpret_cast<PCUITEMID_CHILD>(lvItem.lParam);
}

int CDefView::LV_FindItemByPidl(PCUITEMID_CHILD pidl)
{
    ASSERT(m_ListView && m_pSFParent);

    int cItems = m_ListView.GetItemCount();
    LPARAM lParam = m_pSF2Parent ? SHCIDS_CANONICALONLY : 0;
    for (int i = 0; i < cItems; i++)
    {
        PCUITEMID_CHILD currentpidl = _PidlByItem(i);
        HRESULT hr = m_pSFParent->CompareIDs(lParam, pidl, currentpidl);
        if (SUCCEEDED(hr))
        {
            if (hr == S_EQUAL)
                return i;
        }
        else
        {
#if DBG
            for (i = 0; pidl && i < cItems; i++)
            {
                currentpidl = _PidlByItem(i);
                if (currentpidl && currentpidl->mkid.cb == pidl->mkid.cb && !memcmp(currentpidl, pidl, pidl->mkid.cb))
                    DbgPrint("Matched item #%d, broken CompareIDs?\n", i);
            }
#endif
            break;
        }
    }
    return -1;
}

int CDefView::LV_AddItem(PCUITEMID_CHILD pidl)
{
    WCHAR text[MAX_PATH];
    LVITEMW lvItem;

    TRACE("(%p)(pidl=%p)\n", this, pidl);

    ASSERT(m_ListView);

    if (_DoFolderViewCB(SFVM_ADDINGOBJECT, 0, (LPARAM)pidl) == S_FALSE)
        return -1;

    lvItem.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_PARAM;
    if (m_HasExplorerTileColumns)
    {
        lvItem.mask |= LVIF_COLUMNS;
        lvItem.cColumns = I_COLUMNSCALLBACK;
    }
    lvItem.iItem = m_ListView.GetItemCount();             // add item to lists end
    lvItem.iSubItem = 0;
    lvItem.lParam = reinterpret_cast<LPARAM>(ILClone(pidl)); // set item's data
    lvItem.pszText = LPSTR_TEXTCALLBACKW;                 // get text on a callback basis
    /* List mode measures every callback label before its first paint. Resolve
       labels while the enumeration is already split into bounded batches. */
    if (m_FolderSettings.ViewMode == FVM_LIST)
    {
        SHELLDETAILS details;

        if (SUCCEEDED(GetDetailsByListColumn(pidl, 0, details)) &&
            SUCCEEDED(StrRetToBufW(&details.str, pidl, text, _countof(text))))
        {
            lvItem.pszText = text;
        }
    }
    lvItem.iImage = I_IMAGECALLBACK;
    lvItem.stateMask = LVIS_CUT;
    if (m_HasCutItems)
    {
        lvItem.mask |= LVIF_STATE;
        lvItem.state = GetItemAttributes(pidl, SFGAO_HIDDEN | SFGAO_GHOSTED) ? LVIS_CUT : 0;
    }

    return m_ListView.InsertItem(&lvItem);
}

BOOLEAN CDefView::LV_DeleteItem(PCUITEMID_CHILD pidl)
{
    int nIndex;

    TRACE("(%p)(pidl=%p)\n", this, pidl);

    ASSERT(m_ListView);

    nIndex = LV_FindItemByPidl(pidl);
    if (nIndex < 0)
        return FALSE;

    _DoFolderViewCB(SFVM_REMOVINGOBJECT, 0, (LPARAM)pidl);

    return m_ListView.DeleteItem(nIndex);
}

BOOLEAN CDefView::LV_RenameItem(PCUITEMID_CHILD pidlOld, PCUITEMID_CHILD pidlNew)
{
    int nItem;
    LVITEMW lvItem;

    TRACE("(%p)(pidlold=%p pidlnew=%p)\n", this, pidlOld, pidlNew);

    ASSERT(m_ListView);

    nItem = LV_FindItemByPidl(pidlOld);

    if (-1 != nItem)
    {
        CComHeapPtr<ITEMIDLIST_RELATIVE> newPidl(ILClone(pidlNew));
        if (!newPidl)
            return FALSE;

        int nExisting = LV_FindItemByPidl(pidlNew);
        if (nExisting >= 0 && nExisting != nItem)
        {
            PCUITEMID_CHILD existingPidl = _PidlByItem(nExisting);
            if (existingPidl)
                _DoFolderViewCB(SFVM_REMOVINGOBJECT, 0, (LPARAM)existingPidl);
            if (!m_ListView.DeleteItem(nExisting))
                return FALSE;
            if (nExisting < nItem)
                --nItem;
        }

        lvItem.mask = LVIF_PARAM; // only the pidl
        lvItem.iItem = nItem;
        lvItem.iSubItem = 0;
        if (!m_ListView.GetItem(&lvItem))
            return FALSE;

        // Store old pidl until new item is replaced
        LPVOID oldPidl = reinterpret_cast<LPVOID>(lvItem.lParam);

        lvItem.mask = LVIF_PARAM | LVIF_IMAGE | LVIF_TEXT;
        lvItem.iItem = nItem;
        lvItem.iSubItem = 0;
        lvItem.lParam = reinterpret_cast<LPARAM>(newPidl.m_pData);
        lvItem.pszText = LPSTR_TEXTCALLBACKW;
        lvItem.iImage = SHMapPIDLToSystemImageListIndex(m_pSFParent, pidlNew, 0);
        if (!m_ListView.SetItem(&lvItem))
            return FALSE;
        newPidl.Detach();
        m_ListView.Update(nItem);

        // Now that the new item is in place, we can safely release the old pidl
        SHFree(oldPidl);

        return TRUE; // FIXME: better handling
    }

    return FALSE;
}

BOOL CDefView::LV_UpdateItem(INT nItem, PCUITEMID_CHILD pidl)
{
    BOOL bResult = FALSE;
    LVITEMW lvItem;
    if (nItem >= 0)
    {
        _DoFolderViewCB(SFVM_UPDATINGOBJECT, nItem, (LPARAM)pidl);

        lvItem.mask = LVIF_IMAGE;
        lvItem.iItem = nItem;
        lvItem.iSubItem = 0;
        lvItem.iImage = SHMapPIDLToSystemImageListIndex(m_pSFParent, pidl, 0);
        lvItem.stateMask = LVIS_CUT;
        if (m_HasCutItems)
        {
            lvItem.mask |= LVIF_STATE;
            lvItem.state = GetItemAttributes(pidl, SFGAO_HIDDEN | SFGAO_GHOSTED) ? LVIS_CUT : 0;
        }
        PCUITEMID_CHILD pidlOld = _PidlByItem(nItem);
        if (pidlOld && (lvItem.lParam = reinterpret_cast<LPARAM>(ILClone(pidl))) != NULL)
            lvItem.mask |= LVIF_PARAM;
        bResult = m_ListView.SetItem(&lvItem);
        if (bResult && lvItem.lParam && pidlOld)
            ILFree(const_cast<PUITEMID_CHILD>(pidlOld));
        for (UINT i = 0; m_ListView.SetItemText(nItem, i, LPSTR_TEXTCALLBACK); ++i) {} // Update all columns
    }
    return bResult;
}

BOOL CDefView::LV_UpdateItem(PCUITEMID_CHILD pidl)
{
    TRACE("(%p)(pidl=%p)\n", this, pidl);
    ASSERT(m_ListView);
    INT nItem = LV_FindItemByPidl(pidl);
    return nItem >= 0 ? LV_UpdateItem(nItem, pidl) : FALSE;
}

void CDefView::LV_RefreshItem(INT iItem)
{
    ASSERT(m_ListView);

    LVITEMW lvItem = { LVIF_IMAGE };
    lvItem.iItem = iItem;
    lvItem.iImage = I_IMAGECALLBACK;
    m_ListView.SetItem(&lvItem);
    for (UINT iCol = 0; m_ListView.SetItemText(iItem, iCol, LPSTR_TEXTCALLBACK); ++iCol) {}
    m_ListView.Update(iItem);
}

void CDefView::LV_RefreshItems()
{
    ASSERT(m_ListView);

    for (INT iItem = -1;;)
    {
        iItem = ListView_GetNextItem(m_ListView, iItem, LVNI_ALL);
        if (iItem == -1)
            break;

        LV_RefreshItem(iItem);
    }
}

///
// - gets the objectlist from the shellfolder
// - sorts the list
// - fills the list into the view
void CDefView::CancelFillList()
{
    if (++m_FillListGeneration == 0)
        ++m_FillListGeneration;
    m_pEnumIDList.Release();
}

void CDefView::FinishFillList()
{
    int sortCol = -1;

    if (!m_FillListIsRefresh && !m_sortInfo.bLoadedFromViewState)
    {
        m_sortInfo.Direction = 0;
        sortCol = 0;
        if (m_pSF2Parent)
        {
            ULONG folderSortCol = sortCol, dummy;
            HRESULT hr = m_pSF2Parent->GetDefaultColumn(NULL, &folderSortCol, &dummy);
            if (SUCCEEDED(hr))
                hr = MapFolderColumnToListColumn(folderSortCol);
            if (SUCCEEDED(hr))
                sortCol = (int)hr;
        }
    }
    _Sort(sortCol);

    if (m_viewinfo_data.hbmBack)
    {
        ::DeleteObject(m_viewinfo_data.hbmBack);
        m_viewinfo_data.hbmBack = NULL;
    }

    m_viewinfo_data.cbSize = sizeof(m_viewinfo_data);
    _DoFolderViewCB(SFVM_GET_CUSTOMVIEWINFO, 0, (LPARAM)&m_viewinfo_data);

    m_FillComplete = TRUE;
    RefreshExplorerContentAppearance();
    if (!(m_FolderSettings.fFlags & FWF_DESKTOP))
        m_ListView.InvalidateRect(NULL, TRUE);

    if (m_FillListIsRefresh)
        UpdateStatusbarLocation();
    UpdateStatusbar();

    _DoFolderViewCB(SFVM_LISTREFRESHED, 0, 0);

    ApplySavedItemPositions();
    ArrangeComputerView();
    if (m_ListView.GetItemCount() > 0 && m_ListView.GetNextItem(-1, LVNI_FOCUSED) < 0)
        m_ListView.SetItemState(0, LVIS_FOCUSED, LVIS_FOCUSED);
    FireFolderViewEvent(DISPID_FILELISTENUMDONE);
}

void CDefView::ClearSavedItemPositions()
{
    for (int i = 0; i < m_SavedItemPositions.GetSize(); ++i)
        ILFree(m_SavedItemPositions[i].pidl);
    m_SavedItemPositions.RemoveAll();
}

/* Places are saved from the main display's corner, because the desktop's own corner moves with the other displays */
POINT CDefView::GetItemPositionOrigin()
{
    RECT rcAreas[LV_MAX_WORKAREAS];
    MONITORINFO info = { sizeof(info) };
    POINT origin = { 0, 0 };

    if (!IsDesktop())
        return origin;
    if (GetListWorkAreas(rcAreas))
    {
        origin.x = rcAreas[0].left;
        origin.y = rcAreas[0].top;
    }
    else if (GetSystemMetrics(SM_CMONITORS) > 1 &&
             GetMonitorInfoW(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &info))
    {
        origin.x = info.rcWork.left - GetSystemMetrics(SM_XVIRTUALSCREEN);
        origin.y = info.rcWork.top - GetSystemMetrics(SM_YVIRTUALSCREEN);
    }
    return origin;
}

void CDefView::CaptureItemPositions()
{
    const POINT origin = GetItemPositionOrigin();

    ClearSavedItemPositions();
    if (!m_ListView || GetAutoArrange() == S_OK || IsComputerTileView())
        return;

    for (int i = 0; i < m_ListView.GetItemCount(); ++i)
    {
        ITEM_POSITION position;
        PCUITEMID_CHILD pidl = _PidlByItem(i);
        if (!pidl || !m_ListView.GetItemPosition(i, &position.point))
            continue;
        position.point.x -= origin.x;
        position.point.y -= origin.y;
        position.pidl = ILClone(pidl);
        if (position.pidl && !m_SavedItemPositions.Add(position))
            ILFree(position.pidl);
    }
}

void CDefView::UpdateSavedItemPosition(INT nItem)
{
    POINT point;
    PCUITEMID_CHILD pidl = _PidlByItem(nItem);
    if (pidl && m_ListView.GetItemPosition(nItem, &point))
        SaveItemPosition(pidl, point);
}

void CDefView::SaveItemPosition(PCUITEMID_CHILD pidl, const POINT &point)
{
    if ((m_FillComplete && !m_SavedItemPositions.GetSize()) || GetAutoArrange() == S_OK || IsComputerTileView())
        return;

    const POINT origin = GetItemPositionOrigin();
    const POINT saved = { point.x - origin.x, point.y - origin.y };
    const LPARAM lParam = m_pSF2Parent ? SHCIDS_CANONICALONLY : 0;
    for (int i = 0; i < m_SavedItemPositions.GetSize(); ++i)
    {
        if (m_pSFParent->CompareIDs(lParam, m_SavedItemPositions[i].pidl, pidl) == S_EQUAL)
        {
            m_SavedItemPositions[i].point = saved;
            return;
        }
    }

    ITEM_POSITION position;
    position.point = saved;
    position.pidl = ILClone(pidl);
    if (position.pidl && !m_SavedItemPositions.Add(position))
        ILFree(position.pidl);
}

void CDefView::SetExactItemPosition(INT nItem, POINT *ppt)
{
    const DWORD ExStyle = m_ListView.SetExtendedListViewStyle(0, LVS_EX_SNAPTOGRID);
    m_ListView.SetItemPosition(nItem, ppt);
    if (ExStyle & LVS_EX_SNAPTOGRID)
        m_ListView.SetExtendedListViewStyle(LVS_EX_SNAPTOGRID, LVS_EX_SNAPTOGRID);
}

BOOL CDefView::RestoreItemPosition(INT nItem)
{
    PCUITEMID_CHILD pidl = nItem >= 0 && m_SavedItemPositions.GetSize() ? _PidlByItem(nItem) : NULL;
    if (!pidl || GetAutoArrange() == S_OK || IsComputerTileView() ||
        (m_FolderSettings.ViewMode != FVM_ICON && m_FolderSettings.ViewMode != FVM_SMALLICON))
    {
        return FALSE;
    }

    const LPARAM lParam = m_pSF2Parent ? SHCIDS_CANONICALONLY : 0;
    for (int i = 0; i < m_SavedItemPositions.GetSize(); ++i)
    {
        if (m_pSFParent->CompareIDs(lParam, m_SavedItemPositions[i].pidl, pidl) == S_EQUAL)
        {
            const POINT origin = GetItemPositionOrigin();
            POINT point = { m_SavedItemPositions[i].point.x + origin.x, m_SavedItemPositions[i].point.y + origin.y };
            SetExactItemPosition(nItem, &point);
            return TRUE;
        }
    }
    return FALSE;
}

int CDefView::AddChangedItem(PCUITEMID_CHILD pidl)
{
    if (m_pEnumIDList)
        m_ChangeAddedDuringFill = TRUE;

    const int nItem = LV_AddItem(pidl);
    if (!RestoreItemPosition(nItem))
        MoveItemToFreeSlot(nItem);
    return nItem;
}

void CDefView::ApplySavedItemPositions()
{
    if (m_ListView && GetAutoArrange() == S_FALSE && !IsComputerTileView())
    {
        const INT nCount = m_ListView.GetItemCount();
        const POINT origin = GetItemPositionOrigin();
        CComHeapPtr<BOOL> pbPlaced;
        if (nCount > 0)
            pbPlaced.AllocateBytes(nCount * sizeof(BOOL));
        if (pbPlaced)
            ZeroMemory(pbPlaced, nCount * sizeof(BOOL));

        for (int i = 0; i < m_SavedItemPositions.GetSize(); ++i)
        {
            int nItem = LV_FindItemByPidl(m_SavedItemPositions[i].pidl);
            if (nItem >= 0)
            {
                POINT point = { m_SavedItemPositions[i].point.x + origin.x, m_SavedItemPositions[i].point.y + origin.y };
                SetExactItemPosition(nItem, &point);
                if (pbPlaced && nItem < nCount)
                    pbPlaced[nItem] = TRUE;
            }
        }

        if (pbPlaced && m_SavedItemPositions.GetSize() > 0)
        {
            for (INT i = 0; i < nCount; ++i)
            {
                if (!pbPlaced[i])
                    MoveItemToFreeSlot(i);
            }
        }
        PlaceItemsInWorkAreas();
    }
    ClearSavedItemPositions();
}

UINT CDefView::GetListWorkAreas(RECT *prcAreas)
{
    UINT nAreas = 0;

    if (!m_ListView)
        return 0;
    m_ListView.SendMessage(LVM_GETNUMBEROFWORKAREAS, 0, (LPARAM)&nAreas);
    nAreas = min(nAreas, (UINT)LV_MAX_WORKAREAS);
    if (nAreas)
        m_ListView.SendMessage(LVM_GETWORKAREAS, nAreas, (LPARAM)prcAreas);
    return nAreas;
}

static BOOL PointInWorkAreas(const RECT *prcAreas, UINT nAreas, POINT pt)
{
    if (!nAreas)
        return TRUE;
    for (UINT i = 0; i < nAreas; ++i)
    {
        if (PtInRect(&prcAreas[i], pt))
            return TRUE;
    }
    return FALSE;
}

void CDefView::PlaceItemsInWorkAreas()
{
    RECT rcAreas[LV_MAX_WORKAREAS];
    UINT nAreas = GetListWorkAreas(rcAreas);

    if (!nAreas && IsDesktop() && m_ListView && m_ListView.GetClientRect(&rcAreas[0]))
        nAreas = 1;
    if (!nAreas || GetAutoArrange() == S_OK || IsComputerTileView())
        return;
    for (INT i = 0; i < m_ListView.GetItemCount(); ++i)
    {
        POINT pt;
        if (m_ListView.GetItemPosition(i, &pt) && !PointInWorkAreas(rcAreas, nAreas, pt))
            MoveItemToFreeSlot(i);
    }
}

void CDefView::MoveItemToFreeSlot(INT nItem, const POINT *desired)
{
    if (nItem < 0 || !m_ListView || GetAutoArrange() == S_OK || IsComputerTileView())
        return;
    if (m_FolderSettings.ViewMode != FVM_ICON && m_FolderSettings.ViewMode != FVM_SMALLICON)
        return;

    const INT nCount = m_ListView.GetItemCount();
    RECT rcIcon, rcClient;
    POINT ptItem, ptOrigin;
    if (!ListView_GetItemRect(m_ListView, nItem, &rcIcon, LVIR_ICON) ||
        !ListView_GetItemPosition(m_ListView, nItem, &ptItem) ||
        !ListView_GetOrigin(m_ListView, &ptOrigin) ||
        !m_ListView.GetClientRect(&rcClient))
    {
        return;
    }

    const INT dx = rcIcon.left - ptItem.x, dy = rcIcon.top - ptItem.y;
    const INT cxIcon = rcIcon.right - rcIcon.left, cyIcon = rcIcon.bottom - rcIcon.top;
    auto IsFree = [&](POINT pt) -> BOOL
    {
        RECT rcSlot = { pt.x + dx, pt.y + dy, pt.x + dx + cxIcon, pt.y + dy + cyIcon };
        for (INT i = 0; i < nCount; ++i)
        {
            RECT rcOther, rcHit;
            if (i != nItem && ListView_GetItemRect(m_ListView, i, &rcOther, LVIR_ICON) &&
                IntersectRect(&rcHit, &rcSlot, &rcOther))
            {
                return FALSE;
            }
        }
        return TRUE;
    };

    RECT rcAreas[LV_MAX_WORKAREAS];
    UINT nAreas = GetListWorkAreas(rcAreas);
    if (!desired && IsFree(ptItem) && PointInWorkAreas(nAreas ? rcAreas : &rcClient, nAreas ? nAreas : 1, ptItem))
        return;

    RECT rcBounds;
    if (!ListView_GetItemRect(m_ListView, nItem, &rcBounds, LVIR_BOUNDS))
        return;
    const INT cx = rcBounds.right - rcBounds.left, cy = rcBounds.bottom - rcBounds.top;
    if (cx <= 0 || cy <= 0)
        return;

    if (desired)
    {
        if (!nAreas)
            rcAreas[nAreas++] = rcClient;

        RECT requested = rcBounds;
        OffsetRect(&requested, desired->x - ptItem.x, desired->y - ptItem.y);
        for (UINT i = 0; i < nAreas; ++i)
        {
            const RECT &area = rcAreas[i];
            if (requested.left >= area.left && requested.top >= area.top &&
                requested.right <= area.right && requested.bottom <= area.bottom)
            {
                POINT position = *desired;
                m_ListView.SetItemPosition(nItem, &position);
                return;
            }
        }

        const DWORD spacing = ListView_GetItemSpacing(m_ListView, m_FolderSettings.ViewMode == FVM_SMALLICON);
        const INT stepX = max(cx, (INT)LOWORD(spacing)), stepY = max(cy, (INT)HIWORD(spacing));
        POINT nearest = {};
        double bestDistance = 0;
        BOOL found = FALSE;
        for (UINT i = 0; i < nAreas; ++i)
        {
            const RECT &area = rcAreas[i];
            for (LONG y = area.top; y <= area.bottom - cy; y += stepY)
            {
                for (LONG x = area.left; x <= area.right - cx; x += stepX)
                {
                    POINT slot = {x + ptItem.x - rcBounds.left, y + ptItem.y - rcBounds.top};
                    const double deltaX = (double)slot.x - desired->x;
                    const double deltaY = (double)slot.y - desired->y;
                    const double distance = deltaX * deltaX + deltaY * deltaY;
                    if ((!found || distance < bestDistance) && IsFree(slot))
                    {
                        nearest = slot;
                        bestDistance = distance;
                        found = TRUE;
                    }
                }
            }
        }
        if (found)
            m_ListView.SetItemPosition(nItem, &nearest);
        return;
    }

    const RECT rcLayout = nAreas ? rcAreas[0] : rcClient;
    const BOOL bAlignLeft = (m_ListView.GetStyle() & LVS_ALIGNMASK) == LVS_ALIGNLEFT;
    const INT nLines = max(1, bAlignLeft ? (INT)((rcLayout.bottom - rcLayout.top) / cy)
                                         : (INT)((rcLayout.right - rcLayout.left) / cx));
    for (INT nSlot = 0; nSlot <= nCount + nLines; ++nSlot)
    {
        const INT nMajor = nSlot / nLines, nMinor = nSlot % nLines;
        POINT pt;
        pt.x = rcLayout.left + (bAlignLeft ? nMajor : nMinor) * cx + (ptItem.x - rcBounds.left) - ptOrigin.x;
        pt.y = rcLayout.top + (bAlignLeft ? nMinor : nMajor) * cy + (ptItem.y - rcBounds.top) - ptOrigin.y;
        if (IsFree(pt))
        {
            m_ListView.SetItemPosition(nItem, &pt);
            return;
        }
    }
}

HRESULT CDefView::LoadItemPositions(IStream *pStream)
{
    ClearSavedItemPositions();
    for (;;)
    {
        PIDLIST_RELATIVE pidl = NULL;
        HRESULT hr = ILLoadFromStream(pStream, &pidl);
        if (FAILED(hr))
            return hr;

        ITEM_POSITION position;
        ULONG read = 0;
        hr = pStream->Read(&position.point, sizeof(position.point), &read);
        if (!pidl)
        {
            if (FAILED(hr) || read != sizeof(position.point))
                return S_OK;
            continue;
        }
        if (FAILED(hr) || read != sizeof(position.point) || ILIsEmpty(pidl) || !ILIsSingle(pidl))
        {
            ILFree(pidl);
            ClearSavedItemPositions();
            return FAILED(hr) ? hr : HResultFromWin32(ERROR_INVALID_DATA);
        }
        position.pidl = static_cast<PITEMID_CHILD>(pidl);
        if (!m_SavedItemPositions.Add(position))
        {
            ILFree(pidl);
            return E_OUTOFMEMORY;
        }
    }
}

HRESULT CDefView::SaveItemPositions(IStream *pStream)
{
    const POINT origin = GetItemPositionOrigin();
    HRESULT hr = S_OK;
    for (int i = 0; SUCCEEDED(hr) && i < m_ListView.GetItemCount(); ++i)
    {
        POINT point;
        PCUITEMID_CHILD pidl = _PidlByItem(i);
        if (!pidl || !m_ListView.GetItemPosition(i, &point))
            continue;
        point.x -= origin.x;
        point.y -= origin.y;
        hr = ILSaveToStream(pStream, pidl);
        if (SUCCEEDED(hr))
            hr = pStream->Write(&point, sizeof(point), NULL);
    }
    return hr;
}

void CDefView::FireFolderViewEvent(DISPID dispid)
{
    CComPtr<IConnectionPointContainer> pCPC;
    CComPtr<IConnectionPoint> pCP;
    CComPtr<IEnumConnections> pEnum;
    CONNECTDATA cd;

    if (!m_pShellFolderViewDual ||
        FAILED(m_pShellFolderViewDual->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &pCPC))) ||
        FAILED(pCPC->FindConnectionPoint(DIID_DShellFolderViewEvents, &pCP)) ||
        FAILED(pCP->EnumConnections(&pEnum)))
    {
        return;
    }

    while (pEnum->Next(1, &cd, NULL) == S_OK)
    {
        CComPtr<IDispatch> pDispatch;
        if (SUCCEEDED(cd.pUnk->QueryInterface(IID_PPV_ARG(IDispatch, &pDispatch))))
        {
            DISPPARAMS params = {};
            pDispatch->Invoke(dispid, IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD, &params, NULL, NULL, NULL);
        }
        cd.pUnk->Release();
    }
}

HRESULT CDefView::ContinueFillList(ULONG Generation)
{
    CComPtr<IEnumIDList> Enumerator;
    PITEMID_CHILD pidl;
    ULONG Fetched;
    ULONG BatchCount = 0;
    DWORD BatchStart;
    HRESULT hr = S_OK;
    BOOL Complete = FALSE;

    if (Generation != m_FillListGeneration || !m_pEnumIDList ||
        m_Destroyed || !m_ListView)
    {
        return E_ABORT;
    }

    Enumerator = m_pEnumIDList;
    m_ListView.SetRedraw(FALSE);
    BatchStart = GetTickCount();
    do
    {
        pidl = NULL;
        Fetched = 0;
        hr = Enumerator->Next(1, &pidl, &Fetched);
        if (hr != S_OK || Fetched == 0)
        {
            Complete = TRUE;
            break;
        }

        if (IncludeObject(pidl) == S_OK && m_ListView &&
            !(m_ChangeAddedDuringFill && LV_FindItemByPidl(pidl) >= 0))
        {
            RestoreItemPosition(LV_AddItem(pidl));
        }
        SHFree(pidl);
        ++BatchCount;

        if (Generation != m_FillListGeneration || m_Destroyed || !m_ListView)
            break;
    } while (BatchCount < DEFVIEW_ENUM_BATCH_ITEMS &&
             GetTickCount() - BatchStart < DEFVIEW_ENUM_BATCH_MS);

    if (m_ListView)
    {
        m_ListView.SetRedraw(TRUE);
        m_ListView.InvalidateRect(NULL, FALSE);
        /* Posted continuation messages run before WM_PAINT. Make the first
           batch visible instead of leaving an empty view until enumeration. */
        if ((ULONG)m_ListView.GetItemCount() <= BatchCount)
            m_ListView.UpdateWindow();
    }

    if (Generation != m_FillListGeneration || m_Destroyed || !m_ListView)
        return E_ABORT;

    if (Complete)
    {
        m_pEnumIDList.Release();
        FinishFillList();
        return hr == S_FALSE ? S_OK : hr;
    }

    if (!PostMessage(SHV_FILL_LIST, 0, Generation))
    {
        m_pEnumIDList.Release();
        return HRESULT_FROM_WIN32(GetLastError());
    }
    return S_OK;
}

HRESULT CDefView::FillList(BOOL IsRefreshCommand)
{
    CComPtr<IEnumIDList> Enumerator;
    DWORD dFlags = SHCONTF_NONFOLDERS |
        ((m_FolderSettings.fFlags & FWF_NOSUBFOLDERS) ? 0 : SHCONTF_FOLDERS);
    HRESULT hr;

    TRACE("%p\n", this);

    CancelFillList();
    ClearComputerTiles();
    m_FillComplete = FALSE;
    m_FillListIsRefresh = IsRefreshCommand;
    if (IsComputerTileView())
        m_ComputerNeedsFinalArrange = true;

    SHELLSTATE shellstate;
    SHGetSetSettings(&shellstate, SSF_SHOWALLOBJECTS | SSF_SHOWSUPERHIDDEN, FALSE);
    if (GetCommDlgViewFlags() & CDB2GVF_SHOWALLFILES)
        shellstate.fShowAllObjects = shellstate.fShowSuperHidden = TRUE;

    if (shellstate.fShowAllObjects)
    {
        dFlags |= SHCONTF_INCLUDEHIDDEN;
        m_ListView.SendMessageW(LVM_SETCALLBACKMASK, LVIS_CUT, 0);
    }
    if (shellstate.fShowSuperHidden)
    {
        dFlags |= SHCONTF_INCLUDESUPERHIDDEN;
        m_ListView.SendMessageW(LVM_SETCALLBACKMASK, LVIS_CUT, 0);
    }

    // get the itemlist from the shfolder
    hr = m_pSFParent->EnumObjects(m_hWnd, dFlags, &Enumerator);
    if (hr != S_OK)
    {
        if (hr == S_FALSE)
        {
            FinishFillList();
            return S_OK;
        }
        return hr;
    }
    if (!Enumerator)
        return E_UNEXPECTED;

    m_pEnumIDList = Enumerator;
    m_ChangeAddedDuringFill = FALSE;
    if (!PostMessage(SHV_FILL_LIST, 0, m_FillListGeneration))
        return ContinueFillList(m_FillListGeneration);
    return S_OK;
}

LRESULT CDefView::OnFillList(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    UNREFERENCED_PARAMETER(uMsg);
    bHandled = TRUE;
    if (lParam != 0)
        ContinueFillList((ULONG)lParam);
    else
        FillList((BOOL)wParam);
    return 0;
}

LRESULT CDefView::OnShowWindow(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (m_ListView.IsWindow())
        m_ListView.UpdateWindow();
    bHandled = FALSE;
    return 0;
}

LRESULT CDefView::OnGetDlgCode(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    return m_ListView.SendMessageW(uMsg, 0, 0);
}

LRESULT CDefView::OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (!m_Destroyed)
    {
        m_Destroyed = TRUE;
        if (m_ViewImageList)
        {
            INT list = m_ViewImageListSlot == LVSIL_NORMAL ? SHIL_LARGE : SHIL_SMALL;
            SetViewImageList(m_ViewImageListSlot, SIC_GetImageList(list), FALSE);
        }
        ClearExplorerContentBackdrop(true);
        CancelFillList();
        ClearComputerTiles();
        RevokeDragDrop(m_hWnd);
        SHChangeNotifyDeregister(m_hNotify);
        m_hNotify = NULL;
        m_ClipboardChain.Unhook(m_hWnd);
        if (m_pFileMenu)
        {
            IUnknown_SetSite(m_pFileMenu, NULL);
            m_pFileMenu = NULL;
        }
        if (m_hMenu)
        {
            DestroyMenu(m_hMenu);
            m_hMenu = NULL;
        }
        SHFree(m_pidlParent);
        m_pidlParent = NULL;
    }
    bHandled = FALSE;
    return 0;
}

LRESULT CDefView::OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    /* redirect to parent */
    if (m_FolderSettings.fFlags & (FWF_DESKTOP | FWF_TRANSPARENT))
        return SendMessageW(GetParent(), WM_ERASEBKGND, wParam, lParam);

    bHandled = FALSE;
    return 0;
}

static VOID
DrawTileBitmap(HDC hDC, LPCRECT prc, HBITMAP hbm, INT nWidth, INT nHeight, INT dx, INT dy)
{
    INT x0 = prc->left, y0 = prc->top, x1 = prc->right, y1 = prc->bottom;
    x0 += dx;
    y0 += dy;

    HDC hMemDC = CreateCompatibleDC(hDC);
    HGDIOBJ hbmOld = SelectObject(hMemDC, hbm);

    for (INT y = y0; y < y1; y += nHeight)
    {
        for (INT x = x0; x < x1; x += nWidth)
        {
            BitBlt(hDC, x, y, nWidth, nHeight, hMemDC, 0, 0, SRCCOPY);
        }
    }

    SelectObject(hMemDC, hbmOld);
    DeleteDC(hMemDC);
}

LRESULT CDefView::OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    HDC hDC = (HDC)wParam;

    RECT rc;
    ::GetClientRect(m_ListView, &rc);

    if (m_viewinfo_data.hbmBack)
    {
        BITMAP bm;
        if (::GetObject(m_viewinfo_data.hbmBack, sizeof(BITMAP), &bm))
        {
            INT dx = -(::GetScrollPos(m_ListView, SB_HORZ) % bm.bmWidth);
            INT dy = -(::GetScrollPos(m_ListView, SB_VERT) % bm.bmHeight);
            DrawTileBitmap(hDC, &rc, m_viewinfo_data.hbmBack, bm.bmWidth, bm.bmHeight, dx, dy);
        }
    }
    else
    {
        SHFillRectClr(hDC, &rc, ComputerViewBackgroundColor());
        if (m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID && m_FillComplete && m_ListView.GetItemCount() == 0 &&
            !(m_FolderSettings.fFlags & FWF_DESKTOP))
            PaintHostEmptyState(hDC, rc);
    }

    bHandled = TRUE;

    return TRUE;
}

LRESULT CDefView::OnSysColorChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    /* Update desktop labels color */
    RefreshExplorerContentAppearance();

    if (!m_ListView)
        return 0;

    /* Forward WM_SYSCOLORCHANGE to common controls */
    return m_ListView.SendMessageW(uMsg, 0, 0);
}

LRESULT CDefView::OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    m_HostSpecLook = -1;
    m_HostAeroLook = -1;
    SIC_ThemeChanged();
    if (m_ListView.m_hWnd)
        m_ListView.InvalidateRect(NULL, TRUE);
    bHandled = FALSE;
    return 0;
}

LRESULT CDefView::OnGetShellBrowser(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    return reinterpret_cast<LRESULT>(m_pShellBrowser.p);
}

LRESULT CDefView::OnNCCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    this->AddRef();
    bHandled = FALSE;
    return 0;
}

VOID CDefView::OnFinalMessage(HWND)
{
    this->Release();
}

LRESULT CDefView::OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    CComPtr<IDropTarget>     pdt;
    CComPtr<IPersistFolder2> ppf2;

    TRACE("%p\n", this);

    if (SUCCEEDED(QueryInterface(IID_PPV_ARG(IDropTarget, &pdt))))
    {
        if (FAILED(RegisterDragDrop(m_hWnd, pdt)))
            ERR("Error Registering DragDrop\n");
    }

    /* register for receiving notifications */
    m_pSFParent->QueryInterface(IID_PPV_ARG(IPersistFolder2, &ppf2));
    if (ppf2)
    {
        ppf2->GetCurFolder(&m_pidlParent);
    }

    if (CreateList())
    {
        if (InitList())
        {
            if (!PostMessage(SHV_FILL_LIST, FALSE, 0))
                FillList(FALSE);
        }
    }

    RefreshExplorerContentAppearance();

    if (m_FolderSettings.fFlags & FWF_DESKTOP)
    {
        HWND hwndSB;
        m_pShellBrowser->GetWindow(&hwndSB);
        SetShellWindowEx(hwndSB, m_ListView);
    }

    // Set up change notification
    LPITEMIDLIST pidlTarget = NULL;
    LONG fEvents = 0;
    HRESULT hr = _DoNotifyCB(SFVM_GETNOTIFY, (WPARAM)&pidlTarget, (LPARAM)&fEvents);
    if (FAILED(hr) || (!pidlTarget && !fEvents)) // FIXME: MSDN says both zero means no notifications
    {
        pidlTarget = m_pidlParent;
        fEvents = SHCNE_ALLEVENTS;
    }
    SHChangeNotifyEntry ntreg = {};
    hr = _DoNotifyCB(SFVM_QUERYFSNOTIFY, 0, (LPARAM)&ntreg);
    if (FAILED(hr))
    {
        ntreg.fRecursive = FALSE;
        ntreg.pidl = pidlTarget;
    }
    m_hNotify = SHChangeNotifyRegister(m_hWnd,
                                       SHCNRF_InterruptLevel | SHCNRF_ShellLevel |
                                       SHCNRF_NewDelivery,
                                       fEvents, SHV_CHANGE_NOTIFY,
                                       1, &ntreg);

    m_hAccel = LoadAcceleratorsW(shell32_hInstance, MAKEINTRESOURCEW(IDA_SHELLVIEW));

    int bForceFullStatusBar = false;
    BOOL bIsFileSystem = SHGetAttributes(NULL, m_pidlParent, SFGAO_FILESYSTEM) & SFGAO_FILESYSTEM;
    m_SpecialFolder = bIsFileSystem ? -1 : 0x7f; // FS folder or "generic" CSIDL
    if (_ILIsDesktop(m_pidlParent))
    {
        m_SpecialFolder = CSIDL_DESKTOP;
    }
    else if (IsEqualPersistClassID(ppf2, CLSID_RecycleBin))
    {
        m_SpecialFolder = bForceFullStatusBar = CSIDL_BITBUCKET;
    }
    else if (bIsFileSystem)
    {
        CComHeapPtr<ITEMIDLIST> pidlNet(SHCloneSpecialIDList(NULL, CSIDL_NETWORK, FALSE));
        if (ILIsParent(pidlNet, m_pidlParent, FALSE) && ILGetSize(pidlNet) < ILGetSize(m_pidlParent))
            m_SpecialFolder = CSIDL_NETWORK;
    }
    m_isFullStatusBar = bIsFileSystem || bForceFullStatusBar;
    _ForceStatusBarResize(); // This handles changing StatusBar parts
    UpdateStatusbar();
    UpdateStatusbarLocation();

    return S_OK;
}

// #### Handling of the menus ####

HRESULT CDefView::FillFileMenu()
{
    HMENU hFileMenu = GetSubmenuByID(m_hMenu, FCIDM_MENU_FILE);
    if (!hFileMenu)
        return E_FAIL;

    /* Cleanup the items added previously */
    for (int i = GetMenuItemCount(hFileMenu) - 1; i >= 0; i--)
    {
        UINT id = GetMenuItemID(hFileMenu, i);
        if (id < FCIDM_BROWSERFIRST || id > FCIDM_BROWSERLAST)
            DeleteMenu(hFileMenu, i, MF_BYPOSITION);
    }

    // In case we still have this left over, clean it up
    if (m_pFileMenu)
    {
        IUnknown_SetSite(m_pFileMenu, NULL);
        m_pFileMenu.Release();
    }
    UINT selcount = m_ListView.GetSelectedCount();
    // Store context menu in m_pFileMenu and keep it to invoke the selected command later on
    HRESULT hr = GetItemObject(selcount ? SVGIO_SELECTION : SVGIO_BACKGROUND, IID_PPV_ARG(IContextMenu, &m_pFileMenu));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    HMENU hmenu = CreatePopupMenu();

    UINT cmf = GetContextMenuFlags(m_pShellBrowser, GetSelectionAttributes(SFGAO_CANRENAME));
    hr = m_pFileMenu->QueryContextMenu(hmenu, 0, DVIDM_CONTEXTMENU_FIRST, DVIDM_CONTEXTMENU_LAST, cmf);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    // TODO: filter or something
    if (!selcount)
    {
        DeleteMenu(hmenu, FCIDM_SHVIEW_VIEW, MF_BYCOMMAND);
        DeleteMenu(hmenu, FCIDM_SHVIEW_ARRANGE, MF_BYCOMMAND);
        DeleteMenu(hmenu, FCIDM_SHVIEW_REFRESH, MF_BYCOMMAND);
    }

    Shell_MergeMenus(hFileMenu, hmenu, 0, 0, 0xFFFF, MM_ADDSEPARATOR | MM_SUBMENUSHAVEIDS);
    ::DestroyMenu(hmenu);
    return S_OK;
}

HRESULT CDefView::FillEditMenu()
{
    HMENU hEditMenu = GetSubmenuByID(m_hMenu, FCIDM_MENU_EDIT);
    if (!hEditMenu)
        return E_FAIL;

    HMENU hmenuContents = ::LoadMenuW(shell32_hInstance, L"MENU_003");
    if (!hmenuContents)
        return E_FAIL;

    Shell_MergeMenus(hEditMenu, hmenuContents, 0, 0, 0xFFFF, 0);

    ::DestroyMenu(hmenuContents);

    return S_OK;
}

HRESULT CDefView::FillViewMenu()
{
    HMENU hViewMenu = GetSubmenuByID(m_hMenu, FCIDM_MENU_VIEW);
    if (!hViewMenu)
        return E_FAIL;

    if (!m_hMenuViewModes)
        m_hMenuViewModes = ::LoadMenuW(shell32_hInstance, L"MENU_001");
    if (!m_hMenuViewModes)
        return E_FAIL;

    UINT i = SHMenuIndexFromID(hViewMenu, FCIDM_MENU_VIEW_SEP_OPTIONS);
    Shell_MergeMenus(hViewMenu, m_hMenuViewModes, i, 0, 0xFFFF, MM_ADDSEPARATOR | MM_DONTREMOVESEPS | MM_SUBMENUSHAVEIDS);

    return S_OK;
}

HRESULT CDefView::FillArrangeAsMenu(HMENU hmenuArrange)
{
    bool forceMerge = false;
    UINT currentSortId = DVIDM_ARRANGESORT_FIRST + m_sortInfo.ListColumn;

    // Make sure the column we currently sort by is in the menu
    RemoveMenu(m_hMenuArrangeModes, DVIDM_ARRANGESORT_LAST, MF_BYCOMMAND);
    if (m_sortInfo.ListColumn >= DEFVIEW_ARRANGESORT_MAXENUM)
    {
        C_ASSERT(DEFVIEW_ARRANGESORT_MAXENUM < DEFVIEW_ARRANGESORT_MAX);
        C_ASSERT(DVIDM_ARRANGESORT_FIRST + DEFVIEW_ARRANGESORT_MAXENUM == DVIDM_ARRANGESORT_LAST);
        WCHAR buf[MAX_PATH];
        LVCOLUMN lvc;
        lvc.mask = LVCF_TEXT;
        lvc.pszText = buf;
        lvc.cchTextMax = _countof(buf);
        currentSortId = DVIDM_ARRANGESORT_LAST;
        forceMerge = true;
        ListView_GetColumn(m_ListView.m_hWnd, m_sortInfo.ListColumn, &lvc);
        AppendMenuItem(m_hMenuArrangeModes, MF_STRING, currentSortId, lvc.pszText, m_sortInfo.ListColumn);
        ShellFrame::SetMenuGlyph(m_hMenuArrangeModes, currentSortId, FALSE,
                                 GetSortColumnGlyph(m_pSF2Parent, MapListColumnToFolderColumn(m_sortInfo.ListColumn)));
    }

    // Prepend the sort-by items unless they are aleady there
    if (GetMenuItemID(hmenuArrange, 0) == FCIDM_SHVIEW_AUTOARRANGE || forceMerge)
    {
        Shell_MergeMenus(hmenuArrange, m_hMenuArrangeModes, 0, 0, 0xFFFF, MM_ADDSEPARATOR);
    }

    CheckMenuRadioItem(hmenuArrange,
                       DVIDM_ARRANGESORT_FIRST, DVIDM_ARRANGESORT_LAST,
                       currentSortId, MF_BYCOMMAND);

    if (m_FolderSettings.ViewMode == FVM_DETAILS || m_FolderSettings.ViewMode == FVM_LIST)
    {
        EnableMenuItem(hmenuArrange, FCIDM_SHVIEW_AUTOARRANGE, MF_BYCOMMAND | MF_GRAYED);
        EnableMenuItem(hmenuArrange, FCIDM_SHVIEW_ALIGNTOGRID, MF_BYCOMMAND | MF_GRAYED);
    }
    else
    {
        EnableMenuItem(hmenuArrange, FCIDM_SHVIEW_AUTOARRANGE, MF_BYCOMMAND);
        EnableMenuItem(hmenuArrange, FCIDM_SHVIEW_ALIGNTOGRID, MF_BYCOMMAND);

        if (GetAutoArrange() == S_OK)
            CheckMenuItem(hmenuArrange, FCIDM_SHVIEW_AUTOARRANGE, MF_CHECKED);
        else
            CheckMenuItem(hmenuArrange, FCIDM_SHVIEW_AUTOARRANGE, MF_UNCHECKED);

        if (_GetSnapToGrid() == S_OK)
            CheckMenuItem(hmenuArrange, FCIDM_SHVIEW_ALIGNTOGRID, MF_CHECKED);
        else
            CheckMenuItem(hmenuArrange, FCIDM_SHVIEW_ALIGNTOGRID, MF_UNCHECKED);
    }
    ShellFrame::SetMenuGlyph(hmenuArrange, FCIDM_SHVIEW_AUTOARRANGE, FALSE, L"arrow_autofit_width_20_regular");
    ShellFrame::SetMenuGlyph(hmenuArrange, FCIDM_SHVIEW_ALIGNTOGRID, FALSE, L"border_all_16_regular");

    return S_OK;
}

void CDefView::CheckDesktopViewMenu(HMENU hmenuView)
{
    FOLDERVIEWMODE mode = FVM_ICON;
    int size = 0;
    UINT idSize = FCIDM_SHVIEW_DESKTOPSMALL;
    BOOL bArrangeable = m_FolderSettings.ViewMode != FVM_DETAILS && m_FolderSettings.ViewMode != FVM_LIST;

    GetViewModeAndIconSize(&mode, &size);
    if (size >= (96 + 48) / 2)
        idSize = FCIDM_SHVIEW_DESKTOPLARGE;
    else if (size >= (48 + 32) / 2)
        idSize = FCIDM_SHVIEW_DESKTOPMEDIUM;
    CheckMenuRadioItem(hmenuView, FCIDM_SHVIEW_DESKTOPLARGE, FCIDM_SHVIEW_DESKTOPSMALL, idSize, MF_BYCOMMAND);
    EnableMenuItem(hmenuView, FCIDM_SHVIEW_AUTOARRANGE, MF_BYCOMMAND | (bArrangeable ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(hmenuView, FCIDM_SHVIEW_ALIGNTOGRID, MF_BYCOMMAND | (bArrangeable ? MF_ENABLED : MF_GRAYED));
    CheckMenuItem(hmenuView, FCIDM_SHVIEW_AUTOARRANGE,
                  MF_BYCOMMAND | (bArrangeable && GetAutoArrange() == S_OK ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hmenuView, FCIDM_SHVIEW_ALIGNTOGRID,
                  MF_BYCOMMAND | (bArrangeable && _GetSnapToGrid() == S_OK ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(hmenuView, FCIDM_SHVIEW_DESKTOPICONS,
                  MF_BYCOMMAND | ((m_FolderSettings.fFlags & FWF_NOICONS) ? MF_UNCHECKED : MF_CHECKED));
}

void CDefView::ToggleDesktopIcons()
{
    SHELLSTATE ss = {};

    ss.fHideIcons = !(m_FolderSettings.fFlags & FWF_NOICONS);
    SHGetSetSettings(&ss, SSF_HIDEICONS, TRUE);
    SetCurrentFolderFlags(FWF_NOICONS, ss.fHideIcons ? FWF_NOICONS : 0);
}

LRESULT CDefView::OnFillBackgroundMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    HMENU hMenu = (HMENU)wParam;
    HMENU hmenuView = GetSubmenuByID(hMenu, FCIDM_SHVIEW_VIEW);
    HMENU hmenuArrange = GetSubmenuByID(hMenu, FCIDM_SHVIEW_ARRANGE);

    if (hmenuView && GetMenuState(hmenuView, FCIDM_SHVIEW_DESKTOPLARGE, MF_BYCOMMAND) != (UINT)-1)
        CheckDesktopViewMenu(hmenuView);
    else if (hmenuView)
        CheckViewMode(hmenuView);
    if (hmenuArrange)
    {
        if (GetMenuItemCount(hmenuArrange) == 0 && m_hMenuArrangeModes)
            Shell_MergeMenus(hmenuArrange, m_hMenuArrangeModes, 0, 0, 0xFFFF, 0);
        FillArrangeAsMenu(hmenuArrange);
    }
    return 0;
}

HRESULT CDefView::CheckViewMode(HMENU hmenuView)
{
    if (m_FolderSettings.ViewMode >= FVM_FIRST && m_FolderSettings.ViewMode <= FVM_LAST)
    {
        UINT iItemFirst = FCIDM_SHVIEW_BIGICON;
        UINT iItemLast = iItemFirst + FVM_LAST - FVM_FIRST;
        UINT iItem = iItemFirst + m_FolderSettings.ViewMode - FVM_FIRST;
        CheckMenuRadioItem(hmenuView, iItemFirst, iItemLast, iItem, MF_BYCOMMAND);
    }

    return S_OK;
}

LRESULT CDefView::DoColumnContextMenu(LPARAM lParam)
{
    const UINT maxItems = 15; // Feels about right
    const UINT idMore = 0x1337;
    UINT idFirst = idMore + 1, idLast = idFirst;
    UINT lastValidListCol = 0; // Keep track of where the new column should be inserted
    UINT showMore = GetKeyState(VK_SHIFT) < 0;
    POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
    HWND hWndHdr = ListView_GetHeader(m_ListView.m_hWnd);

    if (lParam == ~0)
    {
        RECT r;
        ::GetWindowRect(hWndHdr, &r);
        pt.x = r.left + ((r.right - r.left) / 2);
        pt.y = r.top + ((r.bottom - r.top) / 2);
    }

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu)
        return 0;

    for (UINT foldCol = 0;; ++foldCol)
    {
        WCHAR buf[MAX_PATH];
        SHELLDETAILS sd;
        sd.str.uType = !STRRET_WSTR;
        if (FAILED(GetDetailsByFolderColumn(NULL, foldCol, sd)))
            break;
        if (FAILED(StrRetToStrNW(buf, _countof(buf), &sd.str, NULL)))
            break;

        SHCOLSTATEF state = 0;
        if (!m_pSF2Parent || FAILED(m_pSF2Parent->GetDefaultColumnState(foldCol, &state)))
            state = 0;
        showMore |= (state & (SHCOLSTATE_SECONDARYUI));

        UINT mf = MF_STRING;
        HRESULT listCol = MapFolderColumnToListColumn(foldCol);

        if (foldCol == 0)
            mf |= MF_CHECKED | MF_GRAYED | MF_DISABLED; // Force column 0
        else if (state & (SHCOLSTATE_SECONDARYUI | SHCOLSTATE_HIDDEN))
            continue;
        else if (SUCCEEDED(listCol))
            mf |= MF_CHECKED;

        if (AppendMenuItem(hMenu, mf, idLast, buf, lastValidListCol + 1))
        {
            idLast++;
            if (SUCCEEDED(listCol))
                lastValidListCol = listCol;
        }

        if (idLast - idFirst == maxItems)
        {
            showMore++;
            break;
        }
    }

    if (showMore)
    {
#if 0 // TODO
        InsertMenuW(hMenu, -1, MF_SEPARATOR, 0, NULL);
        InsertMenuW(hMenu, -1, MF_STRING, idMore, L"More...");
#endif
    }

    // A cludge to force the cursor to update so we are not stuck with "size left/right" if
    // the right-click was on a column divider.
    ::PostMessage(m_ListView.m_hWnd, WM_SETCURSOR, (WPARAM) m_ListView.m_hWnd, HTCLIENT);

    // Note: Uses the header as the owner so CDefView::OnInitMenuPopup does not mess us up.
    UINT idCmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_LEFTBUTTON | TPM_RIGHTBUTTON,
                                pt.x, pt.y, 0, hWndHdr, NULL);
    if (idCmd == idMore)
    {
        FIXME("Open More dialog\n");
    }
    else if (idCmd)
    {
        UINT foldCol = idCmd - idFirst;
        HRESULT listCol = MapFolderColumnToListColumn(foldCol);
        if (SUCCEEDED(listCol))
        {
            ListView_DeleteColumn(m_ListView.m_hWnd, listCol);
        }
        else
        {
            listCol = (UINT) GetMenuItemDataById(hMenu, idCmd);
            LoadColumn(foldCol, listCol, TRUE);
        }
        ColumnListChanged();
    }
    DestroyMenu(hMenu);
    return 0;
}

/**********************************************************
*   ShellView_GetSelections()
*
* - fills the m_apidl list with the selected objects
*
* RETURNS
*  number of selected items
*/
UINT CDefView::GetSelections()
{
    UINT count = m_ListView.GetSelectedCount();
    if (count > m_cidl || !count || !m_apidl) // !count to free possibly large cache, !m_apidl to make sure m_apidl is a valid pointer
    {
        SHFree(m_apidl);
        m_apidl = static_cast<PCUITEMID_CHILD*>(SHAlloc(count * sizeof(PCUITEMID_CHILD)));
        if (!m_apidl)
        {
            m_cidl = 0;
            return 0;
        }
    }
    m_cidl = count;

    TRACE("-- Items selected =%u\n", m_cidl);

    ASSERT(m_ListView);

    UINT i = 0;
    int lvIndex = -1;
    while ((lvIndex = m_ListView.GetNextItem(lvIndex, LVNI_SELECTED)) > -1)
    {
        m_apidl[i] = _PidlByItem(lvIndex);
        i++;
        if (i == m_cidl)
             break;
        TRACE("-- selected Item found\n");
    }

    return m_cidl;
}

SFGAOF CDefView::GetSelectionAttributes(SFGAOF Query)
{
    if (!GetSelections())
        return 0;
    SFGAOF Attr = Query;
    return SUCCEEDED(m_pSFParent->GetAttributesOf(m_cidl, m_apidl, &Attr)) ? (Attr & Query) : 0;
}

HRESULT CDefView::InvokeContextMenuCommand(CComPtr<IContextMenu>& pCM, LPCSTR lpVerb, POINT* pt, bool TryMapVerb)
{
    CMINVOKECOMMANDINFOEX cmi;

    ZeroMemory(&cmi, sizeof(cmi));
    cmi.cbSize = sizeof(cmi);
    cmi.hwnd = m_hWnd;
    cmi.lpVerb = lpVerb;
    cmi.nShow = SW_SHOW;

    WCHAR szverbW[sizeof("properties")];
    static const WORD verbmap[] = { FCIDM_SHVIEW_DELETE, FCIDM_SHVIEW_RENAME,
                                    FCIDM_SHVIEW_PROPERTIES, FCIDM_SHVIEW_CREATELINK,
                                    FCIDM_SHVIEW_CUT, FCIDM_SHVIEW_COPY, FCIDM_SHVIEW_INSERT };
    for (SIZE_T i = 0; TryMapVerb && i < _countof(verbmap); ++i)
    {
        if (cmi.lpVerb != MAKEINTRESOURCEA(verbmap[i]))
            continue;
        if (PCSTR pszverbA = MapFcidmCmdToVerb((UINT_PTR)cmi.lpVerb))
        {
            // Map our internal commands to canonical verbs so non-shell32 menus can understand us
            SHAnsiToUnicode(pszverbA, szverbW, _countof(szverbW));
            cmi.lpVerb = pszverbA;
            cmi.lpVerbW = szverbW;
            break;
        }
    }

    if (GetKeyState(VK_SHIFT) < 0)
        cmi.fMask |= CMIC_MASK_SHIFT_DOWN;

    if (GetKeyState(VK_CONTROL) < 0)
        cmi.fMask |= CMIC_MASK_CONTROL_DOWN;

    if (pt)
    {
        cmi.fMask |= CMIC_MASK_PTINVOKE;
        cmi.ptInvoke = *pt;
    }

    WCHAR szDirW[MAX_PATH] = L"";
    CHAR szDirA[MAX_PATH];
    if (SUCCEEDED(_DoFolderViewCB(SFVM_GETCOMMANDDIR, _countof(szDirW), (LPARAM)szDirW)) &&
        *szDirW != UNICODE_NULL)
    {
        SHUnicodeToAnsi(szDirW, szDirA, _countof(szDirA));
        cmi.fMask |= CMIC_MASK_UNICODE;
        cmi.lpDirectory = szDirA;
        cmi.lpDirectoryW = szDirW;
    }

    HRESULT hr = pCM->InvokeCommand((LPCMINVOKECOMMANDINFO)&cmi);
    // Most of our callers will do this, but if they would forget (File menu!)
    IUnknown_SetSite(pCM, NULL);
    pCM.Release();

    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    return S_OK;
}

HRESULT CDefView::OpenSelectedItems(PCSTR pszVerb)
{
    HMENU hMenu;
    UINT uCommand;
    HRESULT hResult;

    if (m_ListView.GetSelectedCount() == 0)
        return S_OK;

    hResult = OnDefaultCommand();
    if (hResult == S_OK)
        return hResult;

    hMenu = CreatePopupMenu();
    if (!hMenu)
        return E_FAIL;

    CComPtr<IContextMenu> pCM;
    hResult = GetItemObject(SVGIO_SELECTION, IID_PPV_ARG(IContextMenu, &pCM));
    MenuCleanup _(pCM, hMenu);
    if (FAILED_UNEXPECTEDLY(hResult))
        return hResult;

    UINT cmf = CMF_DEFAULTONLY | GetContextMenuFlags(m_pShellBrowser, 0);
    hResult = pCM->QueryContextMenu(hMenu, 0, DVIDM_CONTEXTMENU_FIRST, DVIDM_CONTEXTMENU_LAST, cmf);
    if (FAILED_UNEXPECTEDLY(hResult))
        return hResult;

    uCommand = GetMenuDefaultItem(hMenu, FALSE, 0);
    if (uCommand == (UINT)-1 && !pszVerb)
    {
        ERR("GetMenuDefaultItem returned -1\n");
        return E_FAIL;
    }
    if (!pszVerb)
        pszVerb = MAKEINTRESOURCEA(uCommand);

    POINT pt;
    BOOL bPointer = IsDesktop() && GetCursorPos(&pt);
    InvokeContextMenuCommand(pCM, pszVerb, bPointer ? &pt : NULL);

    return hResult;
}

LRESULT CDefView::OnContextMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    POINT pt = { pt.x = GET_X_LPARAM(lParam), pt.y = GET_Y_LPARAM(lParam) };
    UINT    uCommand;
    HRESULT hResult;

    TRACE("(%p)\n", this);

    if (m_hContextMenu != NULL)
    {
        ERR("HACK: Aborting context menu in nested call\n");
        return 0;
    }

    HWND hWndHdr = ListView_GetHeader(m_ListView.m_hWnd);
    RECT r;
    if (::GetWindowRect(hWndHdr, &r) && PtInRect(&r, pt) && ::IsWindowVisible(hWndHdr))
    {
        return DoColumnContextMenu(lParam);
    }

    m_hContextMenu = CreatePopupMenu();
    if (!m_hContextMenu)
        return E_FAIL;

    if (lParam != ~0) // unless app key (menu key) was pressed
    {
        LV_HITTESTINFO hittest = { pt };
        ScreenToClient(&hittest.pt);
        m_ListView.HitTest(&hittest);

        // Right-Clicked item is selected? If selected, no selection change.
        // If not selected, then reset the selection and select the item.
        if ((hittest.flags & LVHT_ONITEM) &&
            m_ListView.GetItemState(hittest.iItem, LVIS_SELECTED) != LVIS_SELECTED)
        {
            SelectItem(hittest.iItem, SVSI_SELECT | SVSI_DESELECTOTHERS | SVSI_ENSUREVISIBLE);
        }
    }

    UINT count = m_ListView.GetSelectedCount();
    // In case we still have this left over, clean it up
    hResult = GetItemObject(count ? SVGIO_SELECTION : SVGIO_BACKGROUND, IID_PPV_ARG(IContextMenu, &m_pCM));
    MenuCleanup _(m_pCM, m_hContextMenu);
    if (FAILED_UNEXPECTEDLY(hResult))
        return 0;

    SFGAOF attributes = GetSelectionAttributes(SFGAO_CANRENAME);
    if (count == 1 && (attributes & SFGAO_CANRENAME) && (m_FolderSettings.fFlags & FWF_DESKTOP))
    {
        int selected = m_ListView.GetNextItem(-1, LVNI_SELECTED);
        PCUITEMID_CHILD item = selected >= 0 ? _PidlByItem(selected) : NULL;
        // A filesystem child cannot equal Network. ILIsEqual may call back into the desktop folder.
        CComHeapPtr<ITEMIDLIST> selection(item && !_ILIsFolderOrFile(item) ? ILClone(item) : NULL);
        CComHeapPtr<ITEMIDLIST> network;
        if (selection && SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_NetworkFolder, KF_FLAG_DONT_VERIFY, NULL, &network)) &&
            network && ILIsEqual(selection, network))
            attributes &= ~SFGAO_CANRENAME;
    }
    UINT cmf = GetContextMenuFlags(m_pShellBrowser, attributes);
    // Use 1 as the first id we want. 0 means that user canceled the menu
    hResult = m_pCM->QueryContextMenu(m_hContextMenu, 0, CONTEXT_MENU_BASE_ID, DVIDM_CONTEXTMENU_LAST, cmf);
    if (FAILED_UNEXPECTEDLY(hResult))
        return 0;

    if (m_pCommDlgBrowser && !(GetCommDlgViewFlags() & CDB2GVF_NOSELECTVERB))
    {
        HMENU hMenuSource = LoadMenuW(_AtlBaseModule.GetResourceInstance(), MAKEINTRESOURCEW(IDM_DVSELECT));
        Shell_MergeMenus(m_hContextMenu, GetSubMenu(hMenuSource, 0), 0, DVIDM_COMMDLG_SELECT, 0xffff, MM_ADDSEPARATOR | MM_DONTREMOVESEPS);
        DestroyMenu(hMenuSource);
        SetMenuDefaultItem(m_hContextMenu, DVIDM_COMMDLG_SELECT, MF_BYCOMMAND);
        // TODO: ICommDlgBrowser2::GetDefaultMenuText == S_OK
    }

    // There is no position requested, so try to find one
    if (lParam == ~0)
    {
        HWND hFocus = ::GetFocus();
        int lvIndex = -1;

        if (hFocus == m_ListView.m_hWnd || m_ListView.IsChild(hFocus))
        {
            // Is there an item focused and selected?
            lvIndex = m_ListView.GetNextItem(-1, LVNI_SELECTED | LVNI_FOCUSED);
            // If not, find the first selected item
            if (lvIndex < 0)
                lvIndex = m_ListView.GetNextItem(-1, LVNI_SELECTED);
        }

        // We got something
        if (lvIndex > -1)
        {
            // Find the center of the icon
            RECT rc = { LVIR_ICON };
            m_ListView.SendMessage(LVM_GETITEMRECT, lvIndex, (LPARAM)&rc);
            pt.x = (rc.right + rc.left) / 2;
            pt.y = (rc.bottom + rc.top) / 2;
        }
        else
        {
            // We have to drop it somewhere
            pt.x = pt.y = 0;
        }

        m_ListView.ClientToScreen(&pt);
    }

    CComPtr<ICommDlgBrowser2> pcdb2;
    if (m_pCommDlgBrowser && SUCCEEDED(m_pCommDlgBrowser->QueryInterface(IID_PPV_ARG(ICommDlgBrowser2, &pcdb2))))
        pcdb2->Notify(static_cast<IShellView*>(this), CDB2N_CONTEXTMENU_START);

    // This runs the message loop, calling back to us with f.e. WM_INITPOPUP (hence why m_hContextMenu and m_pCM exist)
    uCommand = TrackPopupMenu(m_hContextMenu,
                              TPM_LEFTALIGN | TPM_RETURNCMD | TPM_LEFTBUTTON | TPM_RIGHTBUTTON,
                              pt.x, pt.y, 0, m_hWnd, NULL);
    if (uCommand >= DVIDM_ARRANGESORT_FIRST && uCommand <= DVIDM_ARRANGESORT_LAST)
    {
        SendMessage(WM_COMMAND, uCommand, 0);
    }
    else if (uCommand != 0 && !(uCommand == DVIDM_COMMDLG_SELECT && OnDefaultCommand() == S_OK))
    {
        InvokeContextMenuCommand(m_pCM, MAKEINTRESOURCEA(uCommand - CONTEXT_MENU_BASE_ID), &pt);
    }

    if (pcdb2)
        pcdb2->Notify(static_cast<IShellView*>(this), CDB2N_CONTEXTMENU_DONE);
    return 0;
}

LRESULT CDefView::OnExplorerCommand(UINT uCommand, BOOL bUseSelection)
{
    HRESULT hResult;
    HMENU hMenu = NULL;

    CComPtr<IContextMenu> pCM;
    hResult = GetItemObject(bUseSelection ? SVGIO_SELECTION : SVGIO_BACKGROUND, IID_PPV_ARG(IContextMenu, &pCM));
    if (FAILED_UNEXPECTEDLY(hResult))
        return 0;

    MenuCleanup _(pCM, hMenu);

    if ((uCommand != FCIDM_SHVIEW_DELETE) && (uCommand != FCIDM_SHVIEW_RENAME))
    {
        hMenu = CreatePopupMenu();
        if (!hMenu)
            return 0;

        hResult = pCM->QueryContextMenu(hMenu, 0, DVIDM_CONTEXTMENU_FIRST, DVIDM_CONTEXTMENU_LAST, CMF_NORMAL);
        if (FAILED_UNEXPECTEDLY(hResult))
            return 0;
    }

    if (bUseSelection)
    {
        // FIXME: we should cache this
        SFGAOF rfg = SFGAO_BROWSABLE | SFGAO_CANCOPY | SFGAO_CANLINK | SFGAO_CANMOVE | SFGAO_CANDELETE | SFGAO_CANRENAME | SFGAO_HASPROPSHEET | SFGAO_FILESYSTEM | SFGAO_FOLDER;
        hResult = m_pSFParent->GetAttributesOf(m_cidl, m_apidl, &rfg);
        if (FAILED_UNEXPECTEDLY(hResult))
            return 0;

        if (!(rfg & SFGAO_CANMOVE) && uCommand == FCIDM_SHVIEW_CUT)
            return 0;
        if (!(rfg & SFGAO_CANCOPY) && uCommand == FCIDM_SHVIEW_COPY)
            return 0;
        if (!(rfg & SFGAO_CANDELETE) && uCommand == FCIDM_SHVIEW_DELETE)
            return 0;
        if (!(rfg & SFGAO_CANRENAME) && uCommand == FCIDM_SHVIEW_RENAME)
            return 0;
        if (!(rfg & SFGAO_HASPROPSHEET) && uCommand == FCIDM_SHVIEW_PROPERTIES)
            return 0;
    }

    // FIXME: We should probably use the objects position?
    InvokeContextMenuCommand(pCM, MAKEINTRESOURCEA(uCommand), NULL, true);
    return 0;
}

// ##### message handling #####

LRESULT CDefView::OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    RECT Client, Current;
    HWND List;
    BOOL Moved;
    UINT Pass;

    TRACE("%p width=%u height=%u\n", this, LOWORD(lParam), HIWORD(lParam));

    // WM_SIZE can come before WM_CREATE
    if (!m_ListView)
        return 0;

    if (!GetClientRect(&Client))
        return 0;

    /* The view can be resized again while its list is moved */
    for (Pass = 0; Pass < MAX_RESIZE_PASSES; Pass++)
    {
        List = m_ListView;
        Moved = ::MoveWindow(List, 0, 0, Client.right, Client.bottom, TRUE);
        if (!m_ListView || !GetClientRect(&Current))
            return 0;
        if (m_ListView == List && (!Moved || EqualRect(&Client, &Current)))
            break;
        Client = Current;
    }
    if (IsCabinetContentView())
        ResizeContentRows();
    ArrangeComputerView();
    UpdateHostGrid();
    ApplyHostColumnWidths();
    PlaceItemsInWorkAreas();

    _DoFolderViewCB(SFVM_SIZE, 0, 0);

    _ForceStatusBarResize();
    UpdateStatusbar();

    return 0;
}

// internal
void CDefView::_MergeMenus()
{
    if (!m_pShellBrowser)
        return;

    if (!m_hMenu)
    {
        OLEMENUGROUPWIDTHS omw = { { 0, 0, 0, 0, 0, 0 } };

        m_hMenu = CreateMenu();
        if (!m_hMenu)
            return;
        m_pShellBrowser->InsertMenusSB(m_hMenu, &omw);
    }

    FillEditMenu();
    FillViewMenu();

    QCMINFO qcm = { m_hMenu, 0, DVIDM_CLIENT_FIRST, DVIDM_CLIENT_LAST, NULL };
    m_idClientLast = DVIDM_CLIENT_FIRST;
    if (SUCCEEDED(_DoFolderViewCB(SFVM_MERGEMENU, 0, (LPARAM)&qcm)))
        m_idClientLast = min(qcm.idCmdFirst, (UINT)DVIDM_CLIENT_LAST + 1);

    m_pShellBrowser->SetMenuSB(m_hMenu, NULL, m_hWnd);
    m_bmenuBarInitialized = TRUE;
}

void CDefView::_UnmergeMenus()
{
    if (!m_hMenu)
        return;

    _DoFolderViewCB(SFVM_UNMERGEFROMMENU, 0, (LPARAM)m_hMenu);
    m_idClientLast = DVIDM_CLIENT_FIRST;

    if (m_pShellBrowser)
    {
        m_pShellBrowser->SetMenuSB(NULL, NULL, NULL);
        m_pShellBrowser->RemoveMenusSB(m_hMenu);
    }

    DestroyMenu(m_hMenu);
    m_hMenu = NULL;
    m_bmenuBarInitialized = FALSE;
}

void CDefView::OnDeactivate()
{
    TRACE("%p\n", this);

    if (m_uState != SVUIA_DEACTIVATE)
    {
        _UnmergeMenus();
        m_uState = SVUIA_DEACTIVATE;
    }
}

void CDefView::DoActivate(UINT uState)
{
    TRACE("%p uState=%x\n", this, uState);

    // don't do anything if the state isn't really changing
    if (m_uState == uState)
    {
        return;
    }

    if (uState == SVUIA_DEACTIVATE)
    {
        OnDeactivate();
    }
    else
    {
        if (!m_bmenuBarInitialized)
            _MergeMenus();

        if (SVUIA_ACTIVATE_FOCUS == uState)
        {
            m_ListView.SetFocus();
        }
    }

    m_uState = uState;
    TRACE("--\n");
}

void CDefView::_DoCopyToMoveToFolder(BOOL bCopy)
{
    if (GetSelections())
        CCopyMoveToMenu::DoCopyMoveToFolder(bCopy, m_hWnd, static_cast<IDropTarget*>(this),
                                            m_pSFParent, m_cidl, m_apidl);
}

LRESULT CDefView::OnActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    DoActivate(SVUIA_ACTIVATE_FOCUS);
    return 0;
}

LRESULT CDefView::OnSetFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    TRACE("%p\n", this);

    /* Tell the browser one of our windows has received the focus. This
    should always be done before merging menus (OnActivate merges the
    menus) if one of our windows has the focus.*/

    m_pShellBrowser->OnViewWindowActive(this);
    DoActivate(SVUIA_ACTIVATE_FOCUS);

    /* Set the focus to the listview */
    m_ListView.SetFocus();

    /* Notify the ICommDlgBrowser interface */
    OnStateChange(CDBOSC_SETFOCUS);

    return 0;
}

LRESULT CDefView::OnKillFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    TRACE("(%p) stub\n", this);

    DoActivate(SVUIA_ACTIVATE_NOFOCUS);
    /* Notify the ICommDlgBrowser */
    OnStateChange(CDBOSC_KILLFOCUS);

    return 0;
}

// the CmdID's are the ones from the context menu
LRESULT CDefView::OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    DWORD dwCmdID;
    DWORD dwCmd;
    HWND  hwndCmd;
    int   nCount;

    dwCmdID = GET_WM_COMMAND_ID(wParam, lParam);
    dwCmd = GET_WM_COMMAND_CMD(wParam, lParam);
    hwndCmd = GET_WM_COMMAND_HWND(wParam, lParam);

    TRACE("(%p)->(0x%08x 0x%08x %p) stub\n", this, dwCmdID, dwCmd, hwndCmd);

    if (dwCmdID >= DVIDM_CLIENT_FIRST && dwCmdID < m_idClientLast)
    {
        _DoFolderViewCB(SFVM_INVOKECOMMAND, dwCmdID - DVIDM_CLIENT_FIRST, 0);
        return 0;
    }

    if (dwCmdID >= DVIDM_ARRANGESORT_FIRST && dwCmdID <= DVIDM_ARRANGESORT_LAST)
    {
        UINT listCol = (UINT)GetMenuItemDataById(m_hMenuArrangeModes, dwCmdID);
        _Sort(listCol);
        return 0;
    }

    switch (dwCmdID)
    {
        case FCIDM_SHVIEW_BIGICON:    C_ASSERT(FCIDM_SHVIEW_BIGICON == 0x7029);
        case FCIDM_SHVIEW_SMALLICON:  C_ASSERT(FCIDM_SHVIEW_SMALLICON == 0x702A);
        case FCIDM_SHVIEW_LISTVIEW:   C_ASSERT(FCIDM_SHVIEW_LISTVIEW == 0x702B);
        case FCIDM_SHVIEW_REPORTVIEW: C_ASSERT(FCIDM_SHVIEW_REPORTVIEW == 0x702C);
        case 0x702D:
        case FCIDM_SHVIEW_TILEVIEW:   C_ASSERT(FCIDM_SHVIEW_TILEVIEW == 0x702E);
        case 0x702F:
            SetCurrentViewMode(dwCmdID - FCIDM_SHVIEW_BIGICON + 1);
            break;
        case FCIDM_SHVIEW_DESKTOPLARGE:
            /* TODO: persist the desktop icon size in the view state */
            SetViewModeAndIconSize(FVM_ICON, 96);
            break;
        case FCIDM_SHVIEW_DESKTOPMEDIUM:
            SetViewModeAndIconSize(FVM_ICON, 48);
            break;
        case FCIDM_SHVIEW_DESKTOPSMALL:
            SetViewModeAndIconSize(FVM_ICON, 32);
            break;
        case FCIDM_SHVIEW_DESKTOPICONS:
            ToggleDesktopIcons();
            break;
        case FCIDM_SHVIEW_SNAPTOGRID:
            m_ListView.Arrange(LVA_SNAPTOGRID);
            break;
        case FCIDM_SHVIEW_ALIGNTOGRID:
            if (_GetSnapToGrid() == S_OK)
                m_ListView.SetExtendedListViewStyle(0, LVS_EX_SNAPTOGRID);
            else
                ArrangeGrid();
            break;
        case FCIDM_SHVIEW_AUTOARRANGE:
            if (GetAutoArrange() == S_OK)
                m_ListView.ModifyStyle(LVS_AUTOARRANGE, 0);
            else
                AutoArrange();
            break;
        case FCIDM_SHVIEW_SELECTALL:
            if (_DoFolderViewCB(SFVM_CANSELECTALL, 0, 0) != S_FALSE)
                m_ListView.SetItemState(-1, LVIS_SELECTED, LVIS_SELECTED);
            break;
        case FCIDM_SHVIEW_INVERTSELECTION:
            nCount = m_ListView.GetItemCount();
            for (int i=0; i < nCount; i++)
                m_ListView.SetItemState(i, m_ListView.GetItemState(i, LVIS_SELECTED) ^ LVIS_SELECTED, LVIS_SELECTED);
            break;
        case FCIDM_SHVIEW_DESELECTALL:
            m_ListView.SetItemState(-1, 0, LVIS_SELECTED);
            break;
        case FCIDM_SHVIEW_REFRESH:
            Refresh();
            break;
        case FCIDM_SHVIEW_DELETE:
        case FCIDM_SHVIEW_CUT:
        case FCIDM_SHVIEW_COPY:
        case FCIDM_SHVIEW_RENAME:
        case FCIDM_SHVIEW_PROPERTIES:
            if (SHRestricted(REST_NOVIEWCONTEXTMENU))
                return 0;
            return OnExplorerCommand(dwCmdID, TRUE);
        case FCIDM_SHVIEW_COPYTO: C_ASSERT(FCIDM_SHVIEW_COPYTO == 0x701e);
        case FCIDM_SHVIEW_MOVETO: C_ASSERT(FCIDM_SHVIEW_MOVETO == 0x701f);
            _DoCopyToMoveToFolder(dwCmdID == FCIDM_SHVIEW_COPYTO);
            return 0;
        case FCIDM_SHVIEW_INSERT:
        case FCIDM_SHVIEW_UNDO:
        case FCIDM_SHVIEW_INSERTLINK:
        case FCIDM_SHVIEW_NEWFOLDER:
            return OnExplorerCommand(dwCmdID, FALSE);
        default:
            // WM_COMMAND messages from file menu are routed to CDefView to let m_pFileMenu handle them
            if (m_pFileMenu && dwCmd == 0)
            {
                HMENU Dummy = NULL;
                MenuCleanup _(m_pFileMenu, Dummy);
                InvokeContextMenuCommand(m_pFileMenu, MAKEINTRESOURCEA(dwCmdID), NULL);
            }
    }

    return 0;
}

static BOOL
SelectExtOnRename(void)
{
    HKEY hKey;
    LONG error;
    DWORD dwValue = FALSE, cbValue;

    error = RegOpenKeyExW(HKEY_CURRENT_USER, REGSTR_PATH_EXPLORER, 0, KEY_READ, &hKey);
    if (error)
        return dwValue;

    cbValue = sizeof(dwValue);
    RegQueryValueExW(hKey, L"SelectExtOnRename", NULL, NULL, (LPBYTE)&dwValue, &cbValue);

    RegCloseKey(hKey);
    return !!dwValue;
}

LRESULT CDefView::OnNotify(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    UINT             CtlID;
    LPNMHDR          lpnmh;
    LPNMLISTVIEW     lpnmlv;
    NMLVDISPINFOW    *lpdi;
    PCUITEMID_CHILD  pidl;
    BOOL             unused;

    CtlID = wParam;
    lpnmh = (LPNMHDR)lParam;
    lpnmlv = (LPNMLISTVIEW)lpnmh;
    lpdi = (NMLVDISPINFOW *)lpnmh;

    TRACE("%p CtlID=%u lpnmh->code=%x\n", this, CtlID, lpnmh->code);

    switch (lpnmh->code)
    {
        case NM_SETFOCUS:
            TRACE("-- NM_SETFOCUS %p\n", this);
            OnSetFocus(0, 0, 0, unused);
            break;
        case NM_KILLFOCUS:
            TRACE("-- NM_KILLFOCUS %p\n", this);
            OnDeactivate();
            /* Notify the ICommDlgBrowser interface */
            OnStateChange(CDBOSC_KILLFOCUS);
            break;
        case NM_CUSTOMDRAW:
            TRACE("-- NM_CUSTOMDRAW %p\n", this);
            if (lpnmh->hwndFrom == m_ListView && IsComputerTileView())
            {
                NMLVCUSTOMDRAW *pDraw = (NMLVCUSTOMDRAW *)lpnmh;
                if (pDraw->nmcd.dwDrawStage == CDDS_PREPAINT)
                {
                    if (m_ComputerNeedsFinalArrange)
                    {
                        m_ComputerNeedsFinalArrange = false;
                        PostMessage(SHV_ARRANGE_COMPUTER, 0, 0);
                    }

                    if (HostAeroLook())
                    {
                        for (UINT i = 0; i < _countof(m_AeroHeaders); i++)
                        {
                            RECT header = m_AeroHeaders[i];

                            OffsetRect(&header, -::GetScrollPos(m_ListView, SB_HORZ), -::GetScrollPos(m_ListView, SB_VERT));
                            DrawAeroComputerHeader(pDraw->nmcd.hdc, header, IDS_COMPUTER_HARD_DISKS + i, m_AeroCounts[i]);
                        }
                        return CDRF_NOTIFYITEMDRAW;
                    }

                    RECT foldersHeader = m_ComputerFoldersHeader;
                    RECT drivesHeader = m_ComputerDrivesHeader;
                    RECT locationsHeader = m_ComputerLocationsHeader;
                    const INT scrollX = ::GetScrollPos(m_ListView, SB_HORZ);
                    const INT scrollY = ::GetScrollPos(m_ListView, SB_VERT);
                    OffsetRect(&foldersHeader, -scrollX, -scrollY);
                    OffsetRect(&drivesHeader, -scrollX, -scrollY);
                    OffsetRect(&locationsHeader, -scrollX, -scrollY);
                    DrawComputerHeader(pDraw->nmcd.hdc, foldersHeader, IDS_COMPUTER_FOLDERS);
                    DrawComputerHeader(pDraw->nmcd.hdc, drivesHeader, IDS_COMPUTER_DEVICES_AND_DRIVES);
                    DrawComputerHeader(pDraw->nmcd.hdc, locationsHeader, IDS_COMPUTER_SYSTEM_LOCATIONS);
                    return CDRF_NOTIFYITEMDRAW;
                }
                if (pDraw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    DrawComputerItem(pDraw);
                    return CDRF_SKIPDEFAULT;
                }
            }
            else if (lpnmh->hwndFrom == m_ListView && m_HostGrid && m_FolderSettings.ViewMode == FVM_ICON)
            {
                NMLVCUSTOMDRAW *pDraw = (NMLVCUSTOMDRAW *)lpnmh;
                if (pDraw->nmcd.dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (pDraw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    DrawHostGridItem(pDraw);
                    return CDRF_SKIPDEFAULT;
                }
            }
            else if (lpnmh->hwndFrom == m_ListView && m_AeroList)
            {
                NMLVCUSTOMDRAW *pDraw = (NMLVCUSTOMDRAW *)lpnmh;

                if (pDraw->nmcd.dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (pDraw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    DrawAeroListItem(pDraw);
                    return CDRF_NOTIFYPOSTPAINT;
                }
                if (pDraw->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT && ::GetFocus() == m_ListView)
                    DrawAeroListIcon(pDraw);
            }
            else if (lpnmh->hwndFrom == m_ListView && HostListLook() &&
                     m_FolderSettings.ViewMode == FVM_DETAILS && !(m_FolderSettings.fFlags & FWF_DESKTOP))
            {
                NMLVCUSTOMDRAW *pDraw = (NMLVCUSTOMDRAW *)lpnmh;
                if (pDraw->nmcd.dwDrawStage == CDDS_PREPAINT)
                {
                    HFONT Base = (HFONT)m_ListView.SendMessageW(WM_GETFONT, 0, 0);
                    LOGFONTW Face;

                    m_HostSubitemText = HostSecondaryText();
                    if ((Base != m_HostNameBase || !m_HostNameFont) && Base &&
                        ::GetObjectW(Base, sizeof(Face), &Face) == sizeof(Face))
                    {
                        const UINT Dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;

                        if (m_HostNameFont)
                            ::DeleteObject(m_HostNameFont);
                        Face.lfHeight = -MulDiv(14, Dpi, 96);
                        m_HostNameFont = CreateFontIndirectW(&Face);
                        m_HostNameBase = Base;
                    }
                    return CDRF_NOTIFYITEMDRAW;
                }
                if (pDraw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    m_HostSelectedText = CLR_INVALID;
                    if (pDraw->nmcd.uItemState & CDIS_SELECTED)
                        DrawHostRowSelection(pDraw);
                    return CDRF_NOTIFYSUBITEMDRAW;
                }
                if (pDraw->nmcd.dwDrawStage == (CDDS_SUBITEM | CDDS_ITEMPREPAINT))
                {
                    HFONT Font = pDraw->iSubItem || !m_HostNameFont || !HostSpecLook()
                                     ? (HFONT)m_ListView.SendMessageW(WM_GETFONT, 0, 0)
                                     : m_HostNameFont;

                    if (m_HostSelectedText != CLR_INVALID)
                        pDraw->clrText = m_HostSelectedText;
                    else
                        pDraw->clrText = pDraw->iSubItem ? m_HostSubitemText : ExplorerContentTextColor();
                    if (Font)
                    {
                        SelectObject(pDraw->nmcd.hdc, Font);
                        return CDRF_NEWFONT;
                    }
                }
            }
            else if (lpnmh->hwndFrom == m_ListView && (m_ExplorerMaterialActive || m_BeforeContentLayout.cbSize))
            {
                NMLVCUSTOMDRAW *pDraw = (NMLVCUSTOMDRAW *)lpnmh;
                if (pDraw->nmcd.dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (m_ExplorerMaterialActive && pDraw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT &&
                    (pDraw->nmcd.uItemState & CDIS_SELECTED) && ::GetFocus() != m_ListView)
                {
                    const COLORREF Key = m_ExplorerMaterialBack;
                    const BYTE Ink = GetRValue(ExplorerContentTextColor()) >= 128 ? 255 : 0;
                    pDraw->nmcd.uItemState &= ~CDIS_SELECTED;
                    pDraw->clrTextBk = RGB(GetRValue(Key) + (Ink - GetRValue(Key)) * 0x14 / 255,
                                           GetGValue(Key) + (Ink - GetGValue(Key)) * 0x14 / 255,
                                           GetBValue(Key) + (Ink - GetBValue(Key)) * 0x14 / 255);
                    pDraw->clrText = ExplorerContentTextColor();
                }
                if (m_BeforeContentLayout.cbSize)
                {
                    if (pDraw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                        return CDRF_NOTIFYPOSTPAINT;
                    if (pDraw->nmcd.dwDrawStage == CDDS_ITEMPOSTPAINT)
                        DrawContentDetails(*pDraw);
                }
            }
            return CDRF_DODEFAULT;
        case NM_RELEASEDCAPTURE:
            TRACE("-- NM_RELEASEDCAPTURE %p\n", this);
            break;
        case NM_CLICK:
            TRACE("-- NM_CLICK %p\n", this);
            if (lpnmh->hwndFrom == m_ListView && IsComputerTileView())
            {
                NMITEMACTIVATE *activate = (NMITEMACTIVATE *)lpnmh;
                INT item = ComputerItemFromPoint(activate->ptAction);
                if (item >= 0 && item != activate->iItem)
                    SelectItem(item, SVSI_DESELECTOTHERS | SVSI_SELECT | SVSI_FOCUSED);
            }
            break;
        case NM_RCLICK:
            TRACE("-- NM_RCLICK %p\n", this);
            if (lpnmh->hwndFrom == m_ListView && IsComputerTileView())
            {
                NMITEMACTIVATE *activate = (NMITEMACTIVATE *)lpnmh;
                INT item = ComputerItemFromPoint(activate->ptAction);
                if (item >= 0 && item != activate->iItem)
                    SelectItem(item, SVSI_DESELECTOTHERS | SVSI_SELECT | SVSI_FOCUSED);
            }
            break;
        case NM_DBLCLK:
            TRACE("-- NM_DBLCLK %p\n", this);
            if (lpnmh->hwndFrom == m_ListView && IsComputerTileView())
            {
                NMITEMACTIVATE *activate = (NMITEMACTIVATE *)lpnmh;
                INT item = ComputerItemFromPoint(activate->ptAction);
                if (item >= 0 && activate->iItem < 0)
                {
                    SelectItem(item, SVSI_DESELECTOTHERS | SVSI_SELECT | SVSI_FOCUSED);
                    OpenSelectedItems(NULL);
                }
            }
            break;
        case NM_RETURN:
            TRACE("-- NM_RETURN %p\n", this);
            break;
        case HDN_DIVIDERDBLCLICKW:
            m_HostColumnWidths = FALSE;
            break;
        case HDN_ENDTRACKW:
            TRACE("-- HDN_ENDTRACKW %p\n", this);
            m_HostColumnWidths = FALSE;
            //nColumn1 = m_ListView.GetColumnWidth(0);
            //nColumn2 = m_ListView.GetColumnWidth(1);
            break;
        case LVN_GETEMPTYMARKUP:
        {
            NMLVEMPTYMARKUP *Markup = reinterpret_cast<NMLVEMPTYMARKUP *>(lpnmh);

            if ((m_FolderSettings.fFlags & FWF_DESKTOP) || !m_FillComplete ||
                m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID ||
                !LoadStringW(shell32_hInstance, IDS_FOLDER_EMPTY, Markup->szMarkup, _countof(Markup->szMarkup)))
                return FALSE;
            Markup->dwFlags = EMF_CENTERED;
            return TRUE;
        }
        case LVN_DELETEITEM:
            TRACE("-- LVN_DELETEITEM %p\n", this);
            if (m_HostGridHot == lpnmlv->lParam)
                m_HostGridHot = 0;
            /*delete the pidl because we made a copy of it*/
            SHFree(reinterpret_cast<LPVOID>(lpnmlv->lParam));
            break;
        case LVN_DELETEALLITEMS:
            TRACE("-- LVN_DELETEALLITEMS %p\n", this);
            m_HostGridHot = 0;
            return FALSE;
        case LVN_INSERTITEM:
            TRACE("-- LVN_INSERTITEM (STUB)%p\n", this);
            break;
        case LVN_ITEMACTIVATE:
            TRACE("-- LVN_ITEMACTIVATE %p\n", this);
            OpenSelectedItems(((NMITEMACTIVATE *)lpnmh)->uKeyFlags & LVKF_ALT ? "properties" : NULL);
            break;
        case LVN_COLUMNCLICK:
        {
            UINT foldercol = MapListColumnToFolderColumn(lpnmlv->iSubItem);
            HRESULT hr = S_FALSE;
            if (m_pSDParent)
                hr = m_pSDParent->ColumnClick(foldercol);
            if (hr != S_OK)
                hr = _DoFolderViewCB(SFVM_COLUMNCLICK, foldercol, 0);
            if (hr != S_OK)
                _Sort(lpnmlv->iSubItem);
            break;
        }
        case LVN_GETDISPINFOA:
        case LVN_GETDISPINFOW:
            TRACE("-- LVN_GETDISPINFO %p\n", this);
            pidl = _PidlByItem(lpdi->item);

            if (lpdi->item.mask & LVIF_COLUMNS)
            {
                UINT capacity = lpdi->item.puColumns ? lpdi->item.cColumns : 0;
                lpdi->item.cColumns = 0;
                if (m_HasExplorerTileColumns && m_FolderSettings.ViewMode == FVM_TILE)
                {
                    const INT columns[] = {m_ExplorerTileTypeColumn, m_ContentColumns[ContentSize].index};
                    for (INT column : columns)
                    {
                        if (column > 0 && lpdi->item.cColumns < capacity)
                            lpdi->item.puColumns[lpdi->item.cColumns++] = column;
                    }
                }
            }
            if (lpdi->item.mask & LVIF_TEXT)    /* text requested */
            {
                if (m_HasExplorerTileColumns && m_FolderSettings.ViewMode == FVM_TILE &&
                    lpdi->item.iSubItem == m_ContentColumns[ContentSize].index && lpnmh->code == LVN_GETDISPINFOW &&
                    pidl && lpdi->item.pszText && lpdi->item.cchTextMax > 0)
                {
                    const SHCOLUMNID property = {PKEY_Size.fmtid, PKEY_Size.pid};
                    CComVariant size;
                    if (SUCCEEDED(m_pSF2Parent->GetDetailsEx(pidl, &property, &size)) && size.vt == VT_UI8 &&
                        StrFormatByteSizeW(size.ullVal, lpdi->item.pszText, lpdi->item.cchTextMax))
                        break;
                }

                SHELLDETAILS sd;
                if (FAILED_UNEXPECTEDLY(GetDetailsByListColumn(pidl, lpdi->item.iSubItem, sd)))
                    break;

                if (lpnmh->code == LVN_GETDISPINFOA)
                {
                    /* shouldn't happen */
                    NMLVDISPINFOA *lpdiA = (NMLVDISPINFOA *)lpnmh;
                    StrRetToStrNA( lpdiA->item.pszText, lpdiA->item.cchTextMax, &sd.str, NULL);
                    TRACE("-- text=%s\n", lpdiA->item.pszText);
                }
                else /* LVN_GETDISPINFOW */
                {
                    StrRetToStrNW( lpdi->item.pszText, lpdi->item.cchTextMax, &sd.str, NULL);
                    TRACE("-- text=%s\n", debugstr_w(lpdi->item.pszText));
                }
            }
            if (lpdi->item.mask & LVIF_IMAGE)
            {
                lpdi->item.iImage = SHMapPIDLToSystemImageListIndex(m_pSFParent, pidl, 0);
            }
            if (lpdi->item.mask & LVIF_STATE)
            {
                if ((lpdi->item.stateMask & LVIS_CUT) && GetItemAttributes(pidl, SFGAO_HIDDEN | SFGAO_GHOSTED))
                    lpdi->item.state |= LVIS_CUT;
            }
            lpdi->item.mask |= LVIF_DI_SETITEM;
            break;
        case LVN_ITEMCHANGED:
            TRACE("-- LVN_ITEMCHANGED %p\n", this);
            if ((lpnmlv->uOldState ^ lpnmlv->uNewState) & (LVIS_SELECTED | LVIS_FOCUSED))
            {
                OnStateChange(CDBOSC_SELCHANGE); // browser will get the IDataObject
                // FIXME: Use LVIS_DROPHILITED instead in drag_notify_subitem
                if (!m_ScheduledStatusbarUpdate && (m_iDragOverItem == -1 || m_pCurDropTarget == NULL))
                {
                    m_ScheduledStatusbarUpdate = true;
                    PostMessage(SHV_UPDATESTATUSBAR, 0, 0);
                }
                _DoFolderViewCB(SFVM_SELECTIONCHANGED, NULL/* FIXME */, NULL/* FIXME */);
                if ((lpnmlv->uOldState ^ lpnmlv->uNewState) & LVIS_SELECTED)
                    FireFolderViewEvent(DISPID_SELECTIONCHANGED);
            }
            break;
        case LVN_BEGINDRAG:
        case LVN_BEGINRDRAG:
            TRACE("-- LVN_BEGINDRAG\n");
            if (GetSelections())
            {
                CComPtr<IDataObject> pda;
                DWORD dwAttributes = SFGAO_CANCOPY | SFGAO_CANLINK;
                DWORD dwEffect = DROPEFFECT_MOVE;

                if (SUCCEEDED(m_pSFParent->GetUIObjectOf(m_hWnd, m_cidl, m_apidl, IID_NULL_PPV_ARG(IDataObject, &pda))))
                {
                    LPNMLISTVIEW params = (LPNMLISTVIEW)lParam;

                    if (SUCCEEDED(m_pSFParent->GetAttributesOf(m_cidl, m_apidl, &dwAttributes)))
                        dwEffect |= dwAttributes & (SFGAO_CANCOPY | SFGAO_CANLINK);

                    CComPtr<IAsyncOperation> piaso;
                    if (SUCCEEDED(pda->QueryInterface(IID_PPV_ARG(IAsyncOperation, &piaso))))
                        piaso->SetAsyncMode(TRUE);

                    DWORD dwEffect2;

                    m_pSourceDataObject = pda;
                    m_ptFirstMousePos = params->ptAction;
                    ::ClientToListView(m_ListView, &m_ptFirstMousePos);

                    HIMAGELIST big_icons, small_icons;
                    Shell_GetImageLists(&big_icons, &small_icons);
                    PCUITEMID_CHILD pidl = _PidlByItem(params->iItem);
                    int iIcon = SHMapPIDLToSystemImageListIndex(m_pSFParent, pidl, 0);
                    SHDRAGIMAGE shdi = {};
                    RECT rcIcon;

                    shdi.hbmpDragImage = CreateDragIconBitmap(big_icons, iIcon, &shdi.sizeDragImage);
                    shdi.crColorKey = CLR_NONE;
                    if (shdi.hbmpDragImage)
                    {
                        CComPtr<IDragSourceHelper> pDragSourceHelper;

                        if (ListView_GetItemRect(m_ListView, params->iItem, &rcIcon, LVIR_ICON))
                        {
                            shdi.ptOffset.x = params->ptAction.x - (rcIcon.left + rcIcon.right - shdi.sizeDragImage.cx) / 2;
                            shdi.ptOffset.y = params->ptAction.y - (rcIcon.top + rcIcon.bottom - shdi.sizeDragImage.cy) / 2;
                        }
                        if (FAILED(ShellObjectCreator<CDropTargetHelper>(IID_PPV_ARG(IDragSourceHelper, &pDragSourceHelper))) ||
                            FAILED(pDragSourceHelper->InitializeFromBitmap(&shdi, pda)))
                        {
                            DeleteObject(shdi.hbmpDragImage);
                        }
                    }
                    DoDragDrop(pda, this, dwEffect, &dwEffect2);
                    m_pSourceDataObject.Release();
                }
            }
            break;
        case LVN_BEGINLABELEDITW:
        {
            TRACE("-- LVN_BEGINLABELEDITW %p\n", this);
            HWND hEdit = ListView_GetEditControl(m_ListView);
            pidl = _PidlByItem(lpdi->item);
            DWORD fAttr = pidl ? GetItemAttributes(pidl, SFGAO_CANRENAME | SFGAO_FOLDER | SFGAO_FILESYSTEM) : 0;
            if (!hEdit || !(fAttr & SFGAO_CANRENAME))
            {
                MessageBeep(0xffffffff);
                return TRUE;
            }

            WCHAR szName[MAX_PATH], *pszText = lpdi->item.pszText;
            if (SUCCEEDED(DisplayNameOfW(m_pSFParent, pidl, SHGDN_FOREDITING | SHGDN_INFOLDER,
                                         szName, _countof(szName))))
            {
                pszText = szName;
                ::SetWindowText(hEdit, pszText);
            }

            // smartass-renaming: See CORE-15242
            if (!(fAttr & SFGAO_FOLDER) && (fAttr & SFGAO_FILESYSTEM) &&
                (lpdi->item.mask & LVIF_TEXT) && !SelectExtOnRename())
            {
                CComHeapPtr<ITEMIDLIST_RELATIVE> pidlFull(ILCombine(m_pidlParent, pidl));
                WCHAR szFullPath[MAX_PATH];
                if (SHGetPathFromIDListW(pidlFull, szFullPath) && !SHELL_FS_HideExtension(szFullPath))
                {
                    LPWSTR pchDotExt = PathFindExtensionW(pszText);
                    ::PostMessageW(hEdit, EM_SETSEL, 0, pchDotExt - pszText);
                    ::PostMessageW(hEdit, EM_SCROLLCARET, 0, 0);
                }
            }

            INT cchLimit = 0;
            _DoFolderViewCB(SFVM_GETNAMELENGTH, (WPARAM)pidl, (LPARAM)&cchLimit);
            if (cchLimit)
                ::SendMessageW(hEdit, EM_SETLIMITTEXT, cchLimit, 0);
            SHLimitInputEdit(hEdit, m_pSFParent);
            m_isEditing = TRUE;
            return FALSE;
        }
        case LVN_ENDLABELEDITW:
        {
            TRACE("-- LVN_ENDLABELEDITW %p\n", this);
            m_isEditing = FALSE;
            if (!lpdi->item.pszText)
                return TRUE;

            pidl = _PidlByItem(lpdi->item);
            // We have to copy the old PIDL because SetNameOf might generate a SHCNE_UPDATEITEM
            // and that notification can cause us to call LV_UpdateItem and free the old PIDL too soon.
            CComHeapPtr<ITEMIDLIST_ABSOLUTE> pidlOld(ILClone(pidl));
            if (!pidlOld)
            {
                SHELL_ErrorBox(lpdi->hdr.hwndFrom, E_OUTOFMEMORY);
                return FALSE;
            }
            PITEMID_CHILD pidlNew = NULL;
            HRESULT hr = m_pSFParent->SetNameOf(0, pidlOld, lpdi->item.pszText, SHGDN_INFOLDER, &pidlNew);
            if (SUCCEEDED(hr) && pidlNew)
            {
                int iNew = LV_FindItemByPidl(pidlNew);
                if (iNew != lpdi->item.iItem && iNew >= 0)
                    ILFree(pidlNew);// A SHCNE has updated the item already
                else if (!LV_UpdateItem(lpdi->item.iItem, pidlNew))
                    ILFree(pidlNew);
                OnStateChange(CDBOSC_RENAME);
            }
            else
            {
                ::PostMessageW(m_ListView, LVM_EDITLABEL, lpdi->item.iItem, 0); // Renaming failed, let the user try again
            }
            return FALSE;
        }
        default:
            TRACE("-- %p WM_COMMAND %x unhandled\n", this, lpnmh->code);
            break;
    }

    return 0;
}

// This is just a quick hack to make the desktop work correctly.
// ITranslateShellChangeNotify's IsChildID is undocumented, but most likely the
// way that a folder should know if it should update upon a change notification.
// It is exported by merged folders at a minimum.
static BOOL ILIsParentOrSpecialParent(PCIDLIST_ABSOLUTE pidl1, PCIDLIST_ABSOLUTE pidl2)
{
    if (!pidl1 || !pidl2)
        return FALSE;
    if (ILIsParent(pidl1, pidl2, TRUE))
        return TRUE;

    CComHeapPtr<ITEMIDLIST_ABSOLUTE> pidl2Clone(ILClone(pidl2));
    ILRemoveLastID(pidl2Clone);
    return ILIsEqual(pidl1, pidl2Clone);
}

LRESULT CDefView::OnChangeNotify(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    // The change notify can come before WM_CREATE
    if (!m_ListView)
        return FALSE;

    HANDLE hChange = (HANDLE)wParam;
    DWORD dwProcID = (DWORD)lParam;
    PIDLIST_ABSOLUTE *Pidls;
    LONG lEvent;
    HANDLE hLock = SHChangeNotification_Lock(hChange, dwProcID, &Pidls, &lEvent);
    if (hLock == NULL)
    {
        ERR("hLock == NULL\n");
        return FALSE;
    }
    lEvent &= ~SHCNE_INTERRUPT;
    TRACE("(%p)(%p,%p,%p) %#x\n", this, Pidls[0], Pidls[1], lParam, lEvent);

    if (m_ComputerTiles.GetSize())
    {
        ClearComputerTiles();
        m_ListView.InvalidateRect(NULL, FALSE);
    }

    if (_DoFolderViewCB(SFVM_FSNOTIFY, (WPARAM)Pidls, lEvent) == S_FALSE ||
        ((lEvent == SHCNE_DRIVEADD || lEvent == SHCNE_DRIVEREMOVED) && !ILIsParent(m_pidlParent, Pidls[0], TRUE)))
    {
        SHChangeNotification_Unlock(hLock);
        return FALSE;
    }

    // Translate child IDLs.
    // SHSimpleIDListFromPathW creates fake PIDLs (lacking some attributes)
    HRESULT hr;
    PITEMID_CHILD child0 = NULL, child1 = NULL;
    CComHeapPtr<ITEMIDLIST_RELATIVE> pidl0Temp, pidl1Temp;
    if (lEvent != SHCNE_UPDATEIMAGE && lEvent < SHCNE_EXTENDED_EVENT)
    {
        if (_ILIsSpecialFolder(Pidls[0]) || ILIsParentOrSpecialParent(m_pidlParent, Pidls[0]))
        {
            child0 = ILFindLastID(Pidls[0]);
            hr = SHGetRealIDL(m_pSFParent, child0, &pidl0Temp);
            if (SUCCEEDED(hr))
                child0 = pidl0Temp;
        }
        if (_ILIsSpecialFolder(Pidls[1]) || ILIsParentOrSpecialParent(m_pidlParent, Pidls[1]))
        {
            child1 = ILFindLastID(Pidls[1]);
            hr = SHGetRealIDL(m_pSFParent, child1, &pidl1Temp);
            if (SUCCEEDED(hr))
                child1 = pidl1Temp;
        }
    }

    switch (lEvent)
    {
        case SHCNE_MKDIR:
        case SHCNE_CREATE:
        case SHCNE_DRIVEADD:
            if (!child0)
                break;
            if (LV_FindItemByPidl(child0) < 0)
            {
                AddChangedItem(child0);
            }
            else
            {
                LV_UpdateItem(child0);
            }
            break;
        case SHCNE_RMDIR:
        case SHCNE_DELETE:
        case SHCNE_DRIVEREMOVED:
            if (child0)
                LV_DeleteItem(child0);
            break;
        case SHCNE_RENAMEFOLDER:
        case SHCNE_RENAMEITEM:
            if (child0 && child1)
                LV_RenameItem(child0, child1);
            else if (child0)
                LV_DeleteItem(child0);
            else if (child1)
            {
                int nItem = LV_FindItemByPidl(child1);
                if (nItem < 0)
                    AddChangedItem(child1);
                else
                    LV_UpdateItem(nItem, child1);
            }
            break;
        case SHCNE_UPDATEITEM:
            if (child0)
                LV_UpdateItem(child0);
            break;
        case SHCNE_UPDATEIMAGE:
        case SHCNE_MEDIAINSERTED:
        case SHCNE_MEDIAREMOVED:
        case SHCNE_ASSOCCHANGED:
            LV_RefreshItems();
            break;
        case SHCNE_UPDATEDIR:
        case SHCNE_ATTRIBUTES:
            if (lEvent == SHCNE_UPDATEDIR && Pidls[0] && ILIsEqual(Pidls[0], m_pidlParent))
                Refresh();
            else if (child0)
                LV_UpdateItem(child0);
            else
                Refresh();
            UpdateStatusbar();
            break;
        case SHCNE_FREESPACE:
            UpdateStatusbar();
            break;
    }

    ArrangeComputerView();

    SHChangeNotification_Unlock(hLock);
    return TRUE;
}

LRESULT CDefView::OnMenuMessage(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (!m_pCM)
    {
        /* no menu */
        ERR("no context menu\n");
        return FALSE;
    }
    LRESULT result = 0;
    HRESULT hres = SHForwardContextMenuMsg(m_pCM, uMsg, wParam, lParam, &result, TRUE);
    return SUCCEEDED(hres);
}

LRESULT CDefView::OnSettingChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    if (!m_ListView)
        return S_OK;

    m_HostSpecLook = -1;
    m_HostAeroLook = -1;
    ClearComputerTiles();

    if (wParam == SPI_SETWORKAREA)
        PlaceItemsInWorkAreas();

    /* Wallpaper setting affects drop shadows effect */
    if (wParam == SPI_SETDESKWALLPAPER ||
        wParam == SPI_SETHIGHCONTRAST || wParam == 0)
        RefreshExplorerContentAppearance();

    if (wParam == SPI_SETICONTITLELOGFONT || wParam == SPI_SETNONCLIENTMETRICS)
    {
        LOGFONTW IconFont;
        HFONT Font, Previous = m_ListFont;

        if (SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(IconFont), &IconFont, 0) &&
            (Font = CreateFontIndirectW(&IconFont)) != NULL)
        {
            m_ListFont = Font;
            m_ListView.SetFont(Font);
            if (Previous)
                ::DeleteObject(Previous);
        }
    }

    UINT ListExMask = LVS_EX_TRACKSELECT | LVS_EX_ONECLICKACTIVATE;
    UINT ListExBits = GetItemActivateFlags();
    if (wParam == SPI_GETICONTITLELOGFONT ||
        (lParam && !lstrcmpiW((PWSTR)lParam, REGSTR_PATH_EXPLORER L"\\IconUnderline")))
    {
        ListExMask |= LVS_EX_UNDERLINEHOT | LVS_EX_UNDERLINECOLD;
        ListExBits |= SHELL_GetIconUnderlineFlags();
    }
    if (((UINT)m_ListView.SendMessage(LVM_GETEXTENDEDLISTVIEWSTYLE, 0, 0) & ListExMask) != ListExBits)
        m_ListView.SetExtendedListViewStyle(ListExBits, ListExMask);
    m_ListView.SendMessage(uMsg, wParam, lParam);
    return S_OK;
}

LRESULT CDefView::OnDisplayChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    PlaceItemsInWorkAreas();
    return 0;
}

LRESULT CDefView::OnInitMenuPopup(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    HMENU hmenu = (HMENU) wParam;
    int nPos = LOWORD(lParam);
    UINT menuItemId;

    if (m_isEditing)
        ListView_CancelEditLabel(m_ListView);
    if (m_pCM)
        OnMenuMessage(uMsg, wParam, lParam, bHandled);
    if (m_idClientLast != DVIDM_CLIENT_FIRST)
        _DoFolderViewCB(SFVM_INITMENUPOPUP, MAKEWPARAM(DVIDM_CLIENT_FIRST, nPos), (LPARAM)hmenu);

    HMENU hViewMenu = GetSubmenuByID(m_hMenu, FCIDM_MENU_VIEW);

    if (GetSelections() == 0)
    {
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_CUT, MF_GRAYED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_COPY, MF_GRAYED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_RENAME, MF_GRAYED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_COPYTO, MF_GRAYED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_MOVETO, MF_GRAYED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_DELETE, MF_GRAYED);
    }
    else
    {
        // FIXME: Check copyable
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_CUT, MF_ENABLED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_COPY, MF_ENABLED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_RENAME, MF_ENABLED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_COPYTO, MF_ENABLED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_MOVETO, MF_ENABLED);
        ::EnableMenuItem(hmenu, FCIDM_SHVIEW_DELETE, MF_ENABLED);
    }

    /* Lets try to find out what the hell wParam is */
    if (hmenu == GetSubMenu(m_hMenu, nPos))
        menuItemId = ReallyGetMenuItemID(m_hMenu, nPos);
    else if (hViewMenu && hmenu == GetSubMenu(hViewMenu, nPos))
        menuItemId = ReallyGetMenuItemID(hViewMenu, nPos);
    else if (m_hContextMenu && hmenu == GetSubMenu(m_hContextMenu, nPos))
        menuItemId = ReallyGetMenuItemID(m_hContextMenu, nPos);
    else
        return FALSE;

    switch (menuItemId)
    {
    case FCIDM_MENU_FILE:
        FillFileMenu();
        break;
    case FCIDM_MENU_VIEW:
    case FCIDM_SHVIEW_VIEW:
        CheckViewMode(hmenu);
        break;
    case FCIDM_SHVIEW_ARRANGE:
        FillArrangeAsMenu(hmenu);
        break;
    }

    return FALSE;
}

LRESULT CDefView::OnChangeCBChain(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    bHandled = TRUE;
    return m_ClipboardChain.HandleChangeCBChain(wParam, lParam);
}

LRESULT CDefView::OnDrawClipboard(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
{
    bHandled = TRUE;
    const LRESULT res = m_ClipboardChain.HandleDrawClipboard(wParam, lParam);
    if (m_HasCutItems)
    {
        m_ClipboardChain.Unhook(m_hWnd);
        m_HasCutItems = false;
        m_ListView.SetItemState(-1, 0, LVIS_CUT); // Somebody copied or pasted, nothing can be "cut" anymore
        m_ListView.SendMessageW(LVM_SETCALLBACKMASK, m_ListView.SendMessageW(LVM_GETCALLBACKMASK, 0, 0) | LVIS_CUT, 0);
    }
    return res;
}

void CDefView::RefreshGhostedState()
{
    for (UINT i = 0, c = m_ListView.GetItemCount(); i < c; ++i)
        m_ListView.SetItemState(i, GetItemAttributes(i, SFGAO_HIDDEN | SFGAO_GHOSTED) ? LVIS_CUT : 0, LVIS_CUT);
}

// The INTERFACE of the IShellView object

HRESULT WINAPI CDefView::GetWindow(HWND *phWnd)
{
    TRACE("(%p)\n", this);

    *phWnd = m_hWnd;

    return S_OK;
}

HRESULT WINAPI CDefView::ContextSensitiveHelp(BOOL fEnterMode)
{
    FIXME("(%p) stub\n", this);

    return E_NOTIMPL;
}

// FIXME: use the accel functions
HRESULT WINAPI CDefView::TranslateAccelerator(LPMSG lpmsg)
{
    if (m_isEditing)
        return S_FALSE;

    if (lpmsg->message >= WM_KEYFIRST && lpmsg->message <= WM_KEYLAST)
    {
        if (::TranslateAcceleratorW(m_hWnd, m_hAccel, lpmsg) != 0)
            return S_OK;

        TRACE("-- key=0x%04lx\n", lpmsg->wParam);
    }

    return m_pShellBrowser ? m_pShellBrowser->TranslateAcceleratorSB(lpmsg, 0) : S_FALSE;
}

HRESULT WINAPI CDefView::EnableModeless(BOOL fEnable)
{
    FIXME("(%p)\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CDefView::UIActivate(UINT uState)
{
    TRACE("(%p)->(state=%x)\n", this, uState);

    // don't do anything if the state isn't changing
    if (m_uState == uState)
        return S_OK;

    // OnActivate handles the menu merging and internal state
    DoActivate(uState);

    // only do this if we are active
    if (uState != SVUIA_DEACTIVATE)
    {
        _ForceStatusBarResize();

        // Set the text for the status bar
        UpdateStatusbar();
    }

    return S_OK;
}

HRESULT WINAPI CDefView::Refresh()
{
    TRACE("(%p)\n", this);

    if (!m_pEnumIDList)
        CaptureItemPositions();

    _DoFolderViewCB(SFVM_LISTREFRESHED, TRUE, 0);

    if (m_bmenuBarInitialized)
    {
        _UnmergeMenus();
        _MergeMenus();
    }

    m_ListView.DeleteAllItems();
    FillList();

    if (m_bmenuBarInitialized)
    {
        _UnmergeMenus();
        _MergeMenus();
    }

    return S_OK;
}

HRESULT WINAPI CDefView::CreateViewWindow(IShellView *lpPrevView, LPCFOLDERSETTINGS lpfs, IShellBrowser *psb, RECT *prcView, HWND *phWnd)
{
    return CreateViewWindow3(psb, lpPrevView, SV3CVW3_DEFAULT,
        (FOLDERFLAGS)lpfs->fFlags, (FOLDERFLAGS)lpfs->fFlags, (FOLDERVIEWMODE)lpfs->ViewMode, NULL, prcView, phWnd);
}

HRESULT WINAPI CDefView::DestroyViewWindow()
{
    TRACE("(%p)\n", this);

    /* Make absolutely sure all our UI is cleaned up */
    UIActivate(SVUIA_DEACTIVATE);

    if (m_hAccel)
    {
        // MSDN: Accelerator tables loaded from resources are freed automatically when application terminates
        m_hAccel = NULL;
    }

    if (m_hMenuArrangeModes)
    {
        DestroyMenu(m_hMenuArrangeModes);
        m_hMenuArrangeModes = NULL;
    }

    if (m_hMenuViewModes)
    {
        DestroyMenu(m_hMenuViewModes);
        m_hMenuViewModes = NULL;
    }

    _UnmergeMenus();

    if (m_hWnd)
        _DoFolderViewCB(SFVM_WINDOWCLOSING, (WPARAM)m_hWnd, 0);

    if (m_ListView)
        m_ListView.DestroyWindow();

    if (m_hWnd)
        DestroyWindow();

    if (m_pShellFolderViewDual)
    {
        CComPtr<IShellService> pShellService;
        if (SUCCEEDED(m_pShellFolderViewDual->QueryInterface(IID_PPV_ARG(IShellService, &pShellService))))
            pShellService->SetOwner(NULL);
        m_pShellFolderViewDual.Release();
    }

    m_pShellBrowser.Release();
    m_pCommDlgBrowser.Release();

    return S_OK;
}

HRESULT WINAPI CDefView::GetCurrentInfo(LPFOLDERSETTINGS lpfs)
{
    TRACE("(%p)->(%p) vmode=%x flags=%x\n", this, lpfs,
          m_FolderSettings.ViewMode, m_FolderSettings.fFlags);

    if (!lpfs)
        return E_INVALIDARG;

    *lpfs = m_FolderSettings;
    return S_OK;
}

HRESULT WINAPI CDefView::AddPropertySheetPages(DWORD dwReserved, LPFNADDPROPSHEETPAGE lpfn, LPARAM lparam)
{
    TRACE("(%p)->(0x%lX, %p, %p)\n", this, dwReserved, lpfn, lparam);

    SFVM_PROPPAGE_DATA Data = { dwReserved, lpfn, lparam };
    _DoFolderViewCB(SFVM_ADDPROPERTYPAGES, 0, (LPARAM)&Data);
    return S_OK;
}

static HRESULT Read(IStream *pS, LPVOID buffer, ULONG cb)
{
    ULONG read;
    HRESULT hr = pS->Read(buffer, cb, &read);
    return FAILED(hr) ? hr : (cb == read ? S_OK : HResultFromWin32(ERROR_MORE_DATA));
}

static BOOL GetItemPositionsName(LPWSTR pszName, UINT cchName)
{
    static const WCHAR szPrefix[] = L"ItemPos";
    const UINT cchPrefix = _countof(szPrefix) - 1;
    if (FAILED(StringCchCopyW(pszName, cchName, szPrefix)))
        return FALSE;
    return SHGetPerScreenResName(pszName + cchPrefix, cchName - cchPrefix, 0) > 0;
}

static DWORD ReadDWORD(IPropertyBag *pPB, LPCWSTR name, DWORD def)
{
    DWORD value;
    HRESULT hr = SHPropertyBag_ReadDWORD(pPB, name, &value);
    return SUCCEEDED(hr) ? value : def;
}

HRESULT CDefView::GetDefaultViewStream(DWORD Stgm, IStream **ppStream)
{
    CLSID clsid;
    HRESULT hr = IUnknown_GetClassID(m_pSFParent, &clsid);
    if (SUCCEEDED(hr))
    {
        WCHAR path[MAX_PATH], name[39];
        wsprintfW(path, L"%s\\%s", REGSTR_PATH_EXPLORER, L"Streams\\Default");
        StringFromGUID2(clsid, name, 39);
        *ppStream = SHOpenRegStream2W(HKEY_CURRENT_USER, path, name, Stgm);
        hr = *ppStream ? S_OK : E_FAIL;
    }
    return hr;
}

static HRESULT LoadColumnsStream(PERSISTCOLUMNS &cols, IStream *pS)
{
    HRESULT hr = Read(pS, &cols, FIELD_OFFSET(PERSISTCOLUMNS, Columns));
    if (FAILED(hr))
        return hr;
    if (cols.Signature != PERSISTCOLUMNS::SIG || cols.Count > cols.MAXCOUNT)
        return HResultFromWin32(ERROR_INVALID_DATA);
    return Read(pS, &cols.Columns, sizeof(*cols.Columns) * cols.Count);
}

HRESULT CDefView::LoadViewState()
{
    PERSISTCLASSICVIEWSTATE cvs;
    PERSISTCOLUMNS cols;
    CComPtr<IStream> pS;
    CComPtr<IPropertyBag> pPB;
    bool fallback = false;
    HRESULT hrColumns = E_FAIL;
    HRESULT hr = IUnknown_QueryServicePropertyBag(m_pShellBrowser, SHGVSPB_FOLDER, IID_PPV_ARG(IPropertyBag, &pPB));
    if (SUCCEEDED(hr))
    {
        DWORD data;
        if (FAILED(hr = SHPropertyBag_ReadDWORD(pPB, L"Mode", &data)))
            goto loadfallback;
        cvs.FolderSettings.ViewMode = data;
        cvs.FolderSettings.fFlags = ReadDWORD(pPB, L"FFlags", FWF_NOGROUPING);
        data = ReadDWORD(pPB, L"Sort", ~0ul);
        cvs.SortColId = data != ~0ul ? (WORD)data : LISTVIEW_SORT_INFO::UNSPECIFIEDCOLUMN;
        cvs.SortDir = (INT8)ReadDWORD(pPB, L"SortDir", 1);
        if (SUCCEEDED(hrColumns = SHPropertyBag_ReadStream(pPB, L"ColInfo", &pS)))
            hrColumns = LoadColumnsStream(cols, pS);
    }
    else
    {
        if (FAILED(hr = (m_pShellBrowser ? m_pShellBrowser->GetViewStateStream(STGM_READ, &pS) : E_UNEXPECTED)))
        {
        loadfallback:
            hr = GetDefaultViewStream(STGM_READ, &pS);
            fallback = true;
        }
        if (FAILED(hr) || FAILED(hr = Read(pS, &cvs, sizeof(cvs))))
            return hr;
        if (cvs.Signature != cvs.SIG)
            return HResultFromWin32(ERROR_INVALID_DATA);
        hrColumns = LoadColumnsStream(cols, pS);
    }
    m_FolderSettings.ViewMode = cvs.FolderSettings.ViewMode;
    m_FolderSettings.fFlags &= ~cvs.VALIDFWF;
    m_FolderSettings.fFlags |= cvs.FolderSettings.fFlags & cvs.VALIDFWF;
    if (pPB && !(m_FolderSettings.fFlags & FWF_AUTOARRANGE))
    {
        WCHAR name[MAX_PATH];
        CComPtr<IStream> pItemPos;
        if (GetItemPositionsName(name, _countof(name)) &&
            SUCCEEDED(SHPropertyBag_ReadStream(pPB, name, &pItemPos)))
        {
            LoadItemPositions(pItemPos);
        }
    }
    if (SUCCEEDED(hrColumns))
    {
        BOOL failed = FALSE;
        if ((m_LoadColumnsList = DPA_Create(cols.Count)) != NULL)
        {
            for (UINT i = 0; i < cols.Count; ++i)
            {
                failed |= !DPA_SetPtr(m_LoadColumnsList, i, UlongToPtr(cols.Columns[i]));
            }
        }
        if (failed || !cols.Count)
        {
            DPA_Destroy(m_LoadColumnsList);
            m_LoadColumnsList = NULL;
        }
    }
    m_sortInfo.bLoadedFromViewState = !fallback && m_LoadColumnsList && (int)cvs.SortColId != LISTVIEW_SORT_INFO::UNSPECIFIEDCOLUMN;
    m_sortInfo.bColumnIsFolderColumn = TRUE;
    m_sortInfo.Direction = cvs.SortDir > 0 ? 1 : -1;
    m_sortInfo.ListColumn = cvs.SortColId;
    return hr;
}

HRESULT CDefView::SaveViewState(IStream *pStream)
{
    if (!m_ListView.m_hWnd)
        return E_UNEXPECTED;
    int sortcol = MapListColumnToFolderColumn(m_sortInfo.ListColumn);
    PERSISTCLASSICVIEWSTATE cvs;
    cvs.SortColId = sortcol >= 0 ? (WORD)sortcol : 0;
    cvs.SortDir = m_sortInfo.Direction;
    PERSISTCOLUMNS cols;
    cols.Signature = PERSISTCOLUMNS::SIG;
    cols.Count = 0;
    LVCOLUMN lvc;
    lvc.mask = LVCF_WIDTH;
    for (UINT i = 0, j = 0; i < PERSISTCOLUMNS::MAXCOUNT && ListView_GetColumn(m_ListView, j, &lvc); ++j)
    {
        HRESULT hr = MapListColumnToFolderColumn(j);
        if (SUCCEEDED(hr))
        {
            cols.Columns[i] = MAKELONG(hr, lvc.cx);
            cols.Count = ++i;
        }
    }
    UINT cbColumns = FIELD_OFFSET(PERSISTCOLUMNS, Columns) + (sizeof(*cols.Columns) * cols.Count);
    UpdateFolderViewFlags();

    IPropertyBag *pPB;
    HRESULT hr = S_OK;
    if (pStream)
    {
        pStream->AddRef();
        goto stream;
    }
    hr = IUnknown_QueryServicePropertyBag(m_pShellBrowser, SHGVSPB_FOLDER, IID_PPV_ARG(IPropertyBag, &pPB));
    if (SUCCEEDED(hr))
    {
        UINT uViewMode;
        GetCurrentViewMode(&uViewMode);
        hr = SHPropertyBag_WriteDWORD(pPB, L"Mode", uViewMode);
        SHPropertyBag_WriteDWORD(pPB, L"FFlags", m_FolderSettings.fFlags);
        SHPropertyBag_WriteDWORD(pPB, L"Sort", cvs.SortColId);
        SHPropertyBag_WriteDWORD(pPB, L"SortDir", cvs.SortDir);
        pStream = cols.Count ? SHCreateMemStream((LPBYTE)&cols, cbColumns) : NULL;
        if (!pStream || FAILED(SHPropertyBag_WriteStream(pPB, L"ColInfo", pStream)))
            SHPropertyBag_Delete(pPB, L"ColInfo");
        WCHAR name[MAX_PATH];
        if (GetItemPositionsName(name, _countof(name)))
        {
            CComPtr<IStream> pItemPos;
            HRESULT hrItemPos = E_FAIL;
            if (GetAutoArrange() == S_FALSE && !IsComputerTileView())
            {
                pItemPos.Attach(SHCreateMemStream(NULL, 0));
                hrItemPos = pItemPos ? SaveItemPositions(pItemPos) : E_OUTOFMEMORY;
            }
            if (FAILED(hrItemPos) || FAILED(SHPropertyBag_WriteStream(pPB, name, pItemPos)))
                SHPropertyBag_Delete(pPB, name);
        }
        pPB->Release();
    }
    else if (SUCCEEDED(hr = (m_pShellBrowser ? m_pShellBrowser->GetViewStateStream(STGM_WRITE, &pStream) : E_UNEXPECTED)))
    {
    stream:
        ULONG written;
        cvs.Signature = cvs.SIG;
        cvs.FolderSettings = m_FolderSettings;
        hr = pStream->Write(&cvs, sizeof(cvs), &written);
        if (SUCCEEDED(hr))
            hr = pStream->Write(&cols, cbColumns, &written);
    }
    // TODO: else if (SUCCEEDED(_DoFolderViewCB(SFVM_GETCOLUMNSTREAM)))
    if (pStream)
        pStream->Release();
    return hr;
}

HRESULT STDMETHODCALLTYPE CDefView::GetClassID(CLSID *pClassID)
{
    if (!pClassID)
        return E_POINTER;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::Initialize(PCIDLIST_ABSOLUTE pidl)
{
    if (!pidl || !m_pidlParent || !ILIsEqual(pidl, m_pidlParent))
        return E_FAIL;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::LoadHistory(IStream *pStream, IBindCtx *pbc)
{
    PERSISTCLASSICVIEWSTATE cvs;
    ULONG cbRead = 0;

    if (!pStream)
        return E_INVALIDARG;
    HRESULT hr = pStream->Read(&cvs, sizeof(cvs), &cbRead);
    if (FAILED(hr))
        return hr;
    if (cbRead != sizeof(cvs) || cvs.Signature != cvs.SIG)
        return HResultFromWin32(ERROR_INVALID_DATA);

    SetCurrentViewMode(cvs.FolderSettings.ViewMode);
    SetCurrentFolderFlags(cvs.VALIDFWF, cvs.FolderSettings.fFlags);
    if (m_ListView)
    {
        hr = MapFolderColumnToListColumn(cvs.SortColId);
        if (SUCCEEDED(hr))
        {
            m_sortInfo.ListColumn = hr;
            m_sortInfo.Direction = cvs.SortDir;
            _Sort(-1);
        }
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SaveHistory(IStream *pStream)
{
    if (!pStream)
        return E_INVALIDARG;
    return SaveViewState(pStream);
}

HRESULT STDMETHODCALLTYPE CDefView::SetPositionCookie(DWORD dwPositioncookie)
{
    m_dwPositionCookie = dwPositioncookie;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetPositionCookie(DWORD *pdwPositioncookie)
{
    if (!pdwPositioncookie)
        return E_POINTER;
    *pdwPositioncookie = m_dwPositionCookie;
    return S_OK;
}

HRESULT WINAPI CDefView::SaveViewState()
{
    if (!(m_FolderSettings.fFlags & FWF_NOBROWSERVIEWSTATE))
        return SaveViewState(NULL);
    return S_FALSE;
}

#define UPDATEFOLDERVIEWFLAGS(bits, bit, set) ( (bits) = ((bits) & ~(bit)) | ((set) ? (bit) : 0) )
void CDefView::UpdateFolderViewFlags()
{
    UPDATEFOLDERVIEWFLAGS(m_FolderSettings.fFlags, FWF_AUTOARRANGE, GetAutoArrange() == S_OK);
    UPDATEFOLDERVIEWFLAGS(m_FolderSettings.fFlags, FWF_SNAPTOGRID, _GetSnapToGrid() == S_OK);
    UPDATEFOLDERVIEWFLAGS(m_FolderSettings.fFlags, FWF_NOGROUPING, !ListView_IsGroupViewEnabled(m_ListView.m_hWnd));
}

UINT CDefView::GetItemActivateFlags()
{
    SHELLSTATE ss;
    SHGetSetSettings(&ss, SSF_DOUBLECLICKINWEBVIEW | SSF_WIN95CLASSIC, FALSE);
    return ((m_FolderSettings.fFlags & FWF_SINGLECLICKACTIVATE) || (!ss.fDoubleClickInWebView && !ss.fWin95Classic))
            ? (LVS_EX_TRACKSELECT | LVS_EX_ONECLICKACTIVATE) : 0;
}

HRESULT WINAPI CDefView::SelectItem(PCUITEMID_CHILD pidl, UINT uFlags)
{
    int i;

    TRACE("(%p)->(pidl=%p, 0x%08x) stub\n", this, pidl, uFlags);

    if (!m_ListView)
    {
        ERR("!m_ListView\n");
        return E_FAIL;
    }

    i = LV_FindItemByPidl(pidl);
    if (i == -1)
        return S_OK;

    LVITEMW lvItem = {0};
    lvItem.mask = LVIF_STATE;
    lvItem.stateMask = LVIS_SELECTED | LVIS_FOCUSED;

    while (m_ListView.GetItem(&lvItem))
    {
        if (lvItem.iItem == i)
        {
            if (uFlags & SVSI_SELECT)
                lvItem.state |= LVIS_SELECTED;
            else
                lvItem.state &= ~LVIS_SELECTED;

            if (uFlags & SVSI_FOCUSED)
                lvItem.state |= LVIS_FOCUSED;
            else
                lvItem.state &= ~LVIS_FOCUSED;
        }
        else
        {
            if (uFlags & SVSI_DESELECTOTHERS)
            {
                lvItem.state &= ~LVIS_SELECTED;
            }
            lvItem.state &= ~LVIS_FOCUSED;
        }

        m_ListView.SetItem(&lvItem);
        lvItem.iItem++;
    }

    if (uFlags & SVSI_ENSUREVISIBLE)
        m_ListView.EnsureVisible(i, FALSE);

    if((uFlags & SVSI_EDIT) == SVSI_EDIT)
    {
        m_ListView.SetFocus();
        m_ListView.EditLabel(i);
    }

    return S_OK;
}

HRESULT WINAPI CDefView::GetItemObject(UINT uItem, REFIID riid, LPVOID *ppvOut)
{
    HRESULT hr = E_NOINTERFACE;

    TRACE("(%p)->(uItem=0x%08x,\n\tIID=%s, ppv=%p)\n", this, uItem, debugstr_guid(&riid), ppvOut);

    if (!ppvOut)
        return E_INVALIDARG;

    *ppvOut = NULL;

    switch (uItem)
    {
        case SVGIO_BACKGROUND:
            if (IsEqualIID(riid, IID_IContextMenu))
            {
                hr = CDefViewBckgrndMenu_CreateInstance(m_pSF2Parent, riid, ppvOut);
                if (FAILED_UNEXPECTEDLY(hr))
                    return hr;

                IUnknown_SetSite(*((IUnknown**)ppvOut), (IShellView *)this);
            }
            else if (IsEqualIID(riid, IID_IDispatch))
            {
                if (m_pShellFolderViewDual == NULL)
                {
                    hr = CDefViewDual_Constructor(IID_PPV_ARG(IShellFolderViewDual, &m_pShellFolderViewDual));
                    if (FAILED_UNEXPECTEDLY(hr))
                        return hr;

                    CComPtr<IShellService> pShellService;
                    if (SUCCEEDED(m_pShellFolderViewDual->QueryInterface(IID_PPV_ARG(IShellService, &pShellService))))
                        pShellService->SetOwner(static_cast<IShellView *>(this));
                }
                hr = m_pShellFolderViewDual->QueryInterface(riid, ppvOut);
            }
            else if (IsEqualIID(riid, IID_IPersistHistory))
            {
                hr = QueryInterface(riid, ppvOut);
            }
            break;
        case SVGIO_SELECTION:
            GetSelections();
            hr = m_pSFParent->GetUIObjectOf(m_hWnd, m_cidl, m_apidl, riid, 0, ppvOut);
            if (FAILED_UNEXPECTEDLY(hr))
                return hr;

            if (IsEqualIID(riid, IID_IContextMenu))
                IUnknown_SetSite(*((IUnknown**)ppvOut), (IShellView *)this);

            break;
    }

    TRACE("-- (%p)->(interface=%p)\n", this, *ppvOut);

    return hr;
}

FOLDERVIEWMODE CDefView::GetDefaultViewMode()
{
    FOLDERVIEWMODE mode = (m_FolderSettings.fFlags & FWF_DESKTOP) ? FVM_ICON : FVM_DETAILS;
    FOLDERVIEWMODE temp = mode;
    if (SUCCEEDED(_DoFolderViewCB(SFVM_DEFVIEWMODE, 0, (LPARAM)&temp)) && IsSupportedFolderViewMode(temp))
        mode = temp;
    return mode;
}

HRESULT STDMETHODCALLTYPE CDefView::GetCurrentViewMode(UINT *pViewMode)
{
    TRACE("(%p)->(%p), stub\n", this, pViewMode);

    if (!pViewMode)
        return E_INVALIDARG;

    *pViewMode = m_FolderSettings.ViewMode;
    return S_OK;
}

/* The view drives its list view directly, so the control's subclasses do not see view changes, as on Windows */
static LRESULT CallListViewProc(HWND hwndList, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    return CallWindowProcW((WNDPROC)GetClassLongPtrW(hwndList, GCLP_WNDPROC), hwndList, uMsg, wParam, lParam);
}

void CDefView::SetViewImageList(INT slot, HIMAGELIST icons, BOOL acquired)
{
    if (icons != ListView_GetImageList(m_ListView, slot))
        CallListViewProc(m_ListView, LVM_SETIMAGELIST, slot, (LPARAM)icons);
    if (m_ViewImageList)
        SIC_ReleaseViewImageList(m_ViewImageList);
    m_ViewImageList = acquired ? icons : NULL;
    m_ViewImageListSlot = slot;
    m_HostRowImages = FALSE;
}

HRESULT STDMETHODCALLTYPE CDefView::SetCurrentViewMode(UINT ViewMode)
{
    return SetViewMode(ViewMode, 0, false);
}

HRESULT CDefView::SetViewMode(UINT ViewMode, INT size, bool resizeIcons)
{
    DWORD dwView;
    TRACE("(%p)->(%u), stub\n", this, ViewMode);

    /* It's not redundant to check FVM_AUTO because it's a (UINT)-1 */
    if ((INT)ViewMode == FVM_AUTO)
        ViewMode = GetDefaultViewMode();
    if ((INT)ViewMode < FVM_FIRST || (INT)ViewMode > FVM_LAST)
        return S_OK;

    switch (ViewMode)
    {
        case FVM_ICON:      dwView = LV_VIEW_ICON;      break;
        case FVM_SMALLICON: dwView = LV_VIEW_SMALLICON; break;
        case FVM_LIST:      dwView = LV_VIEW_LIST;      break;
        case FVM_DETAILS:   dwView = LV_VIEW_DETAILS;   break;
        case FVM_TILE:
        case FVM_CONTENT:   dwView = LV_VIEW_TILE;      break;
        default:
            FIXME("ViewMode %d not implemented\n", ViewMode);
            dwView = LV_VIEW_LIST;
            break;
    }

    bool wasComputerTileView = IsComputerTileView();

    /* This will not necessarily be the actual mode set above.
       This mimics the behavior of Windows XP. */
    m_FolderSettings.ViewMode = ViewMode;
    m_ListView.SendMessage(WM_SETREDRAW, FALSE, 0);
    UpdateExplorerTileLineCount();
    const bool useSmallIcons = ViewMode == FVM_SMALLICON;
    const bool useSizedIcons = ViewMode == FVM_ICON || useSmallIcons;
    const INT slot = useSmallIcons ? LVSIL_SMALL : LVSIL_NORMAL;

    if (m_ViewImageList && (!useSizedIcons || slot != m_ViewImageListSlot))
    {
        INT list = m_ViewImageListSlot == LVSIL_NORMAL ? SHIL_LARGE : SHIL_SMALL;
        SetViewImageList(m_ViewImageListSlot, SIC_GetImageList(list), FALSE);
    }
    if (useSizedIcons && resizeIcons && !IsComputerTileView())
    {
        INT list = useSmallIcons ? SHIL_SMALL : SHIL_LARGE;
        HIMAGELIST icons = SIC_GetImageList(list);
        HIMAGELIST preset = NULL;
        if (!useSmallIcons && size == 48)
            preset = SIC_GetImageList(SHIL_EXTRALARGE);
        else if (!useSmallIcons && size == 256)
            preset = SIC_GetImageList(SHIL_JUMBO);

        INT width, height;
        BOOL acquired = FALSE;
        if (preset && ImageList_GetIconSize(preset, &width, &height) && width == size && height == size)
        {
            icons = preset;
        }
        else if (size >= 16 && size <= 256 &&
                 (!icons || !ImageList_GetIconSize(icons, &width, &height) || width != size || height != size))
        {
            HIMAGELIST sized = SIC_AcquireViewImageList(size);
            if (sized)
            {
                icons = sized;
                acquired = TRUE;
            }
        }
        if (icons)
            SetViewImageList(slot, icons, acquired);
    }

    if (CallListViewProc(m_ListView, LVM_SETVIEW, dwView, 0) == -1 && dwView == LV_VIEW_TILE)
        CallListViewProc(m_ListView, LVM_SETVIEW, LV_VIEW_LIST, 0);
    UpdateHostRows();
    ApplyHostColumnWidths();
    if (IsCabinetContentView())
        ResizeContentRows();
    else if (m_BeforeContentLayout.cbSize)
    {
        m_ListView.SendMessage(LVM_SETTILEVIEWINFO, 0, reinterpret_cast<LPARAM>(&m_BeforeContentLayout));
        m_BeforeContentLayout.cbSize = 0;
    }
    if (IsComputerTileView())
    {
        HIMAGELIST icons = SIC_GetImageList(SHIL_LARGE);
        if (icons && icons != ListView_GetImageList(m_ListView, LVSIL_NORMAL))
            CallListViewProc(m_ListView, LVM_SETIMAGELIST, LVSIL_NORMAL, (LPARAM)icons);
        m_ComputerNeedsFinalArrange = true;
        m_ListView.ModifyStyle(LVS_AUTOARRANGE, 0);
        ArrangeComputerView();
    }
    else
    {
        if (wasComputerTileView && (m_FolderSettings.fFlags & FWF_AUTOARRANGE))
            m_ListView.ModifyStyle(0, LVS_AUTOARRANGE);
        CallListViewProc(m_ListView, LVM_SETICONSPACING, 0, -1);
        UpdateHostGrid();
        if (GetAutoArrange() == S_OK)
            CallListViewProc(m_ListView, LVM_ARRANGE, LVA_DEFAULT, 0);
        m_ListView.InvalidateRect(NULL, TRUE);
    }
    m_ListView.SendMessage(WM_SETREDRAW, TRUE, 0);
    CheckToolbar();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetFolder(REFIID riid, void **ppv)
{
    if (m_pSFParent == NULL)
        return E_FAIL;

    return m_pSFParent->QueryInterface(riid, ppv);
}

HRESULT STDMETHODCALLTYPE CDefView::Item(int iItemIndex, PITEMID_CHILD *ppidl)
{
    PCUITEMID_CHILD pidl = _PidlByItem(iItemIndex);
    if (pidl)
    {
        *ppidl = ILClone(pidl);
        return S_OK;
    }

    *ppidl = 0;
    return E_INVALIDARG;
}

HRESULT STDMETHODCALLTYPE CDefView::ItemCount(UINT uFlags, int *pcItems)
{
    TRACE("(%p)->(%u %p)\n", this, uFlags, pcItems);
    if (uFlags != SVGIO_ALLVIEW && uFlags != SVGIO_SELECTION)
        FIXME("some flags unsupported, %x\n", uFlags & ~(SVGIO_ALLVIEW | SVGIO_SELECTION));
    if (!m_ListView)
    {
        *pcItems = 0;
        return E_FAIL;
    }
    if ((uFlags & SVGIO_TYPE_MASK) == SVGIO_SELECTION)
        *pcItems = m_ListView.GetSelectedCount();
    else
        *pcItems = m_ListView.GetItemCount();
    return S_OK;
}

HRESULT CDefView::GetViewItems(UINT uFlags, CSimpleArray<PCUITEMID_CHILD> &Items)
{
    int lvIndex = -1;

    if (!m_ListView)
        return E_FAIL;

    switch (uFlags & SVGIO_TYPE_MASK)
    {
        case SVGIO_SELECTION:
            while ((lvIndex = m_ListView.GetNextItem(lvIndex, LVNI_SELECTED)) > -1)
            {
                if (!Items.Add(_PidlByItem(lvIndex)))
                    return E_OUTOFMEMORY;
            }
            return S_OK;
        case SVGIO_ALLVIEW:
        case SVGIO_CHECKED:
            for (lvIndex = 0; lvIndex < m_ListView.GetItemCount(); lvIndex++)
            {
                if ((uFlags & SVGIO_TYPE_MASK) == SVGIO_CHECKED && !ListView_GetCheckState(m_ListView, lvIndex))
                    continue;
                if (!Items.Add(_PidlByItem(lvIndex)))
                    return E_OUTOFMEMORY;
            }
            return S_OK;
    }
    return E_INVALIDARG;
}

HRESULT STDMETHODCALLTYPE CDefView::Items(UINT uFlags, REFIID riid, void **ppv)
{
    CSimpleArray<PCUITEMID_CHILD> items;
    HRESULT hr;

    if (!ppv)
        return E_POINTER;
    *ppv = NULL;

    hr = GetViewItems(uFlags, items);
    if (FAILED(hr))
        return hr;

    if (IsEqualIID(riid, IID_IEnumIDList))
    {
        CComPtr<CEnumIDListBase> pEnum;
        hr = ShellObjectCreator(pEnum);
        if (FAILED_UNEXPECTEDLY(hr))
            return hr;
        for (int i = 0; i < items.GetSize(); i++)
        {
            LPITEMIDLIST pidl = ILClone(items[i]);
            if (!pidl || !pEnum->AddToEnumList(pidl))
            {
                ILFree(pidl);
                return E_OUTOFMEMORY;
            }
        }
        return pEnum->QueryInterface(riid, ppv);
    }

    if (!items.GetSize())
        return HRESULT_FROM_WIN32(ERROR_NO_DATA);

    if (IsEqualIID(riid, IID_IDataObject))
        return m_pSFParent->GetUIObjectOf(m_hWnd, items.GetSize(), items.GetData(), riid, NULL, ppv);

    if (IsEqualIID(riid, IID_IShellItemArray))
        return SHCreateShellItemArray(m_pidlParent, m_pSFParent, items.GetSize(), items.GetData(), (IShellItemArray **)ppv);

    return E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSelectionMarkedItem(int *piItem)
{
    TRACE("(%p)->(%p)\n", this, piItem);

    *piItem = m_ListView.GetSelectionMark();

    return *piItem >= 0 ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDefView::GetFocusedItem(int *piItem)
{
    TRACE("(%p)->(%p)\n", this, piItem);

    *piItem = m_ListView.GetNextItem(-1, LVNI_FOCUSED);

    return *piItem >= 0 ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDefView::GetItemPosition(PCUITEMID_CHILD pidl, POINT *ppt)
{
    if (!m_ListView)
    {
        ERR("!m_ListView\n");
        return E_FAIL;
    }

    int lvIndex = LV_FindItemByPidl(pidl);
    if (lvIndex == -1 || ppt == NULL)
        return E_INVALIDARG;

    m_ListView.GetItemPosition(lvIndex, ppt);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetWatermark(HBITMAP hbmp, VPWATERMARKFLAGS vpwf)
{
    if (!hbmp)
        return S_OK;
    /* TODO: draw the watermark bitmap behind the items */
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetColor(VPCOLORFLAGS vpcf, COLORREF cr)
{
    if (vpcf < VPCF_TEXT || vpcf > VPCF_TEXTBACKGROUND)
        return E_INVALIDARG;

    m_VisualColors[vpcf] = cr == CLR_DEFAULT || cr == CLR_NONE ? CLR_INVALID : cr;
    if (m_ListView.IsWindow())
    {
        RefreshExplorerContentAppearance();
        UpdateListColors();
        UpdateHostHeader();
        UpdateHostRows();
        UpdateHostGrid();
        m_ListView.InvalidateRect(NULL, TRUE);
    }
    return S_OK;
}

void CDefView::UpdateHostRows()
{
    const BOOL host = m_VisualColors[VPCF_BACKGROUND] != CLR_INVALID && m_FolderSettings.ViewMode == FVM_DETAILS &&
                      !(m_FolderSettings.fFlags & FWF_DESKTOP);
    const BOOL padded = m_ViewImageList && m_ViewImageListSlot == LVSIL_SMALL && m_HostRowImages;

    if (!m_ListView.IsWindow())
        return;
    if (m_AeroList != (HostAeroLook() && !(m_FolderSettings.fFlags & FWF_DESKTOP)))
    {
        m_AeroList = !m_AeroList;
        if (m_AeroList)
            SetWindowSubclass(m_ListView, HostGridProc, 1, (DWORD_PTR)this);
        else
            RemoveWindowSubclass(m_ListView, HostGridProc, 1);
        m_ListView.SendMessageW(WM_CHANGEUISTATE, MAKEWPARAM(m_AeroList ? UIS_SET : UIS_CLEAR, UISF_HIDEFOCUS), 0);
    }
    if (host && (!padded || m_HostRowAero != HostAeroLook()))
    {
        const UINT dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;
        const BOOL aero = HostAeroLook();
        HIMAGELIST rows = SIC_AcquirePaddedViewImageList(MulDiv(aero ? 33 : 54, dpi, 96), MulDiv(aero ? 20 : 35, dpi, 96),
                                                         MulDiv(aero ? 14 : 26, dpi, 96), MulDiv(aero ? 2 : 8, dpi, 96),
                                                         MulDiv(aero ? 16 : 20, dpi, 96));

        if (rows)
        {
            SetViewImageList(LVSIL_SMALL, rows, TRUE);
            m_HostRowImages = TRUE;
            m_HostRowAero = aero;
        }
    }
    else if (!host && padded)
    {
        SetViewImageList(LVSIL_SMALL, SIC_GetImageList(SHIL_SMALL), FALSE);
        m_HostRowImages = FALSE;
    }
}

void CDefView::UpdateHostGrid()
{
    const BOOL host = HostListLook() && m_FolderSettings.ViewMode == FVM_ICON &&
                      !(m_FolderSettings.fFlags & FWF_DESKTOP) && !IsComputerTileView();

    if (!m_ListView.IsWindow())
        return;
    if (!host)
    {
        if (m_HostGridTracking)
        {
            SetHostGridHot(-1);
            RemoveWindowSubclass(m_ListView, HostGridProc, 0);
            m_HostGridTracking = FALSE;
        }
        if (m_HostGrid)
        {
            m_HostGrid = FALSE;
            ListView_SetWorkAreas(m_ListView, 0, NULL);
            ListView_SetIconSpacing(m_ListView, -1, -1);
            if (m_FolderSettings.ViewMode == FVM_ICON)
                SetViewImageList(LVSIL_NORMAL, SIC_GetImageList(SHIL_LARGE), FALSE);
        }
        return;
    }

    const UINT dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;
    const INT size = MulDiv(56, dpi, 96), gap = MulDiv(4, dpi, 96), left = MulDiv(16, dpi, 96);
    const INT right = MulDiv(2 + 14, dpi, 96), top = MulDiv(6, dpi, 96), cell = MulDiv(104, dpi, 96);
    INT width = 0, height = 0;
    RECT client, area;

    if (!m_HostGrid || !ImageList_GetIconSize(ListView_GetImageList(m_ListView, LVSIL_NORMAL), &width, &height) ||
        width != size)
    {
        HIMAGELIST icons = SIC_AcquireViewImageList(size);

        if (icons && icons != m_ViewImageList)
            SetViewImageList(LVSIL_NORMAL, icons, TRUE);
        else if (icons)
            SIC_ReleaseViewImageList(icons);
    }
    m_HostGrid = TRUE;
    if (!m_HostGridTracking)
        m_HostGridTracking = SetWindowSubclass(m_ListView, HostGridProc, 0, (DWORD_PTR)this);
    ::GetClientRect(m_ListView, &client);
    if (m_ListView.GetStyle() & WS_VSCROLL)
        client.right += GetSystemMetrics(SM_CXVSCROLL);
    const INT available = max(0, (INT)client.right - left - right);
    const INT columns = max(1, (available + gap) / (cell + gap));
    const INT pitch = max(cell + gap, (available + gap) / columns);
    ListView_SetIconSpacing(m_ListView, pitch, MulDiv(118, dpi, 96) + gap);
    SetRect(&area, left, top, max(left + pitch, (INT)client.right - right + gap), max((INT)client.bottom, top + 1));
    ListView_SetWorkAreas(m_ListView, 1, &area);
    m_ListView.Arrange(LVA_DEFAULT);
}

INT CDefView::HostGridItemFromPoint(POINT pt)
{
    const UINT dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;
    const DWORD spacing = ListView_GetItemSpacing(m_ListView, FALSE);
    const INT pitchX = LOWORD(spacing), pitchY = HIWORD(spacing), gap = MulDiv(4, dpi, 96);
    LVHITTESTINFO hit = {pt};
    RECT anchor;
    INT item = (INT)m_ListView.SendMessage(LVM_HITTEST, 0, (LPARAM)&hit);

    if (item >= 0 && (hit.flags & LVHT_ONITEM))
        return item;
    if (pitchX <= gap || pitchY <= gap || m_ListView.GetItemCount() <= 0 ||
        !ListView_GetItemRect(m_ListView, 0, &anchor, LVIR_BOUNDS))
        return -1;

    const INT x = pt.x - anchor.left, y = pt.y - anchor.top;
    const INT column = (x >= 0 ? x : x - pitchX + 1) / pitchX, row = (y >= 0 ? y : y - pitchY + 1) / pitchY;

    if (x - column * pitchX >= pitchX - gap || y - row * pitchY >= pitchY - gap)
        return -1;
    hit.pt.x = anchor.left + column * pitchX + (pitchX - gap) / 2;
    hit.pt.y = anchor.top + row * pitchY + MulDiv(10 + 28, dpi, 96);
    hit.flags = 0;
    item = (INT)m_ListView.SendMessage(LVM_HITTEST, 0, (LPARAM)&hit);
    return (item >= 0 && (hit.flags & LVHT_ONITEM)) ? item : -1;
}

void CDefView::SetHostGridHot(INT item)
{
    const LPARAM hot = item >= 0 ? (LPARAM)m_ListView.GetItemData(item) : 0;
    LVFINDINFOW find = {LVFI_PARAM};
    RECT bounds;
    INT old;

    if (hot == m_HostGridHot)
        return;
    find.lParam = m_HostGridHot;
    old = m_HostGridHot ? ListView_FindItem(m_ListView, -1, &find) : -1;
    if (old >= 0 && ListView_GetItemRect(m_ListView, old, &bounds, LVIR_BOUNDS))
        m_ListView.InvalidateRect(&bounds, TRUE);
    m_HostGridHot = hot;
    if (hot && ListView_GetItemRect(m_ListView, item, &bounds, LVIR_BOUNDS))
    {
        TRACKMOUSEEVENT track = {sizeof(track), TME_LEAVE, m_ListView};

        TrackMouseEvent(&track);
        m_ListView.InvalidateRect(&bounds, TRUE);
    }
}

LRESULT CALLBACK CDefView::HostGridProc(HWND List, UINT Msg, WPARAM wParam, LPARAM lParam, UINT_PTR Id,
                                        DWORD_PTR Data)
{
    CDefView *View = reinterpret_cast<CDefView *>(Data);
    LRESULT Result;

    switch (Msg)
    {
        case WM_MOUSEMOVE:
        {
            POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};

            Result = DefSubclassProc(List, Msg, wParam, lParam);
            if (View->m_AeroList)
            {
                LVHITTESTINFO hit = {pt};
                const INT item = (INT)::SendMessageW(List, LVM_HITTEST, 0, (LPARAM)&hit);

                View->SetHostGridHot((hit.flags & LVHT_ONITEM) ? item : -1);
                return Result;
            }
            View->SetHostGridHot(View->m_HostGrid && View->m_FolderSettings.ViewMode == FVM_ICON
                                     ? View->HostGridItemFromPoint(pt)
                                     : -1);
            return Result;
        }
        case WM_MOUSELEAVE:
            View->SetHostGridHot(-1);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(List, HostGridProc, Id);
            View->m_HostGridTracking = FALSE;
            View->m_HostGridHot = 0;
            break;
    }
    return DefSubclassProc(List, Msg, wParam, lParam);
}

void CDefView::DrawHostGridItem(NMLVCUSTOMDRAW *pDraw)
{
    const UINT dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;
    const DWORD spacing = ListView_GetItemSpacing(m_ListView, FALSE);
    const COLORREF back = m_VisualColors[VPCF_BACKGROUND], text = ExplorerContentTextColor();
    const BOOL dark = GetRValue(back) * 299 + GetGValue(back) * 587 + GetBValue(back) * 114 < 128000;
    const BOOL selected = !!(pDraw->nmcd.uItemState & CDIS_SELECTED);
    const BOOL hot = m_HostGridHot && pDraw->nmcd.lItemlParam == m_HostGridHot;
    const BOOL spec = HostSpecLook();
    COLORREF themedText = CLR_INVALID;
    HIMAGELIST icons = ListView_GetImageList(m_ListView, LVSIL_NORMAL);
    HDC hdc = pDraw->nmcd.hdc;
    WCHAR label[MAX_PATH] = L"";
    LVITEMW item = {LVIF_IMAGE | LVIF_STATE, (INT)pDraw->nmcd.dwItemSpec};
    INT iconWidth = 0, iconHeight = 0;
    RECT cell, name;
    LOGFONTW face = {};
    HFONT listFont = (HFONT)m_ListView.SendMessage(WM_GETFONT), caption;
    HGDIOBJ oldFont;

    item.stateMask = LVIS_OVERLAYMASK | LVIS_CUT;
    m_ListView.SendMessageW(LVM_GETITEMW, 0, (LPARAM)&item);
    if (icons)
        ImageList_GetIconSize(icons, &iconWidth, &iconHeight);
    if (!ListView_GetItemRect(m_ListView, item.iItem, &cell, LVIR_BOUNDS))
        cell = pDraw->nmcd.rc;
    cell.right = cell.left + LOWORD(spacing) - MulDiv(4, dpi, 96);
    cell.bottom = cell.top + HIWORD(spacing) - MulDiv(4, dpi, 96);
    if (spec && (selected || hot))
    {
        COLORREF fill = selected ? ShellFrame::AccentSubtle(back, dark, hot)
                                 : BlendHeaderColor(back, dark ? RGB(255, 255, 255) : RGB(0, 0, 0), dark ? 0x11 : 0x0B);
        ShellFrame::FillRoundSmooth(hdc, cell, (float)MulDiv(4, dpi, 96), fill);
    }
    else if (!spec)
        DrawHostThemedItem(hdc, cell, pDraw->nmcd.uItemState & CDIS_SELECTED, hot, &themedText);
    if (icons)
        ImageList_Draw(icons, item.iImage, hdc, cell.left + ((cell.right - cell.left) - iconWidth) / 2,
                       cell.top + MulDiv(10, dpi, 96),
                       ILD_TRANSPARENT | (item.state & LVIS_OVERLAYMASK) | ((item.state & LVIS_CUT) ? ILD_BLEND50 : 0));
    ListView_GetItemTextW(m_ListView, item.iItem, 0, label, _countof(label));
    if (!listFont || ::GetObjectW(listFont, sizeof(face), &face) != sizeof(face))
        SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(face), &face, 0);
    if (spec)
    {
        face.lfHeight = -MulDiv(12, dpi, 96);
        face.lfWeight = FW_NORMAL;
    }
    caption = CreateFontIndirectW(&face);
    oldFont = SelectObject(hdc, caption);
    SetRect(&name, cell.left + MulDiv(8, dpi, 96), cell.top + MulDiv(10, dpi, 96) + iconHeight + MulDiv(6, dpi, 96),
            cell.right - MulDiv(8, dpi, 96), 0);
    name.bottom = min((LONG)(name.top + MulDiv(32, dpi, 96)), cell.bottom - MulDiv(6, dpi, 96));
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, themedText != CLR_INVALID ? themedText : text);
    DrawTextW(hdc, label, -1, &name, DT_CENTER | DT_WORDBREAK | DT_EDITCONTROL | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
    DeleteObject(caption);
}

void CDefView::UpdateHostHeader()
{
    HWND Header = ListView_GetHeader(m_ListView.m_hWnd);
    BOOL Styled = HostListLook();

    if (!Header || Styled == m_HeaderStyled)
    {
        if (Header)
            ::InvalidateRect(Header, NULL, TRUE);
        return;
    }
    if (Styled)
        Styled = SetWindowSubclass(Header, HostHeaderProc, 0, (DWORD_PTR)this);
    else
        RemoveWindowSubclass(Header, HostHeaderProc, 0);
    m_HeaderStyled = Styled;
    m_HeaderHot = -1;
    m_ListView.SendMessageW(WM_SETFONT, m_ListView.SendMessageW(WM_GETFONT, 0, 0), TRUE);
    ApplyHostColumnWidths();
    ::InvalidateRect(Header, NULL, TRUE);
}

COLORREF CDefView::HostSecondaryText()
{
    const COLORREF Back = m_VisualColors[VPCF_BACKGROUND], Text = ExplorerContentTextColor();
    const BOOL Dark = GetRValue(Back) * 299 + GetGValue(Back) * 587 + GetBValue(Back) * 114 < 128000;
    HWND Header = ListView_GetHeader(m_ListView.m_hWnd);
    HTHEME Theme = Header ? OpenThemeData(Header, L"HEADER") : NULL;
    COLORREF Secondary = BlendHeaderColor(Back, Text, Dark ? 0xB8 : 0x9E), Themed;

    if (Theme)
    {
        if (SUCCEEDED(GetThemeColor(Theme, HP_HEADERITEM, HIS_NORMAL, TMT_TEXTCOLOR, &Themed)))
            Secondary = Themed;
        CloseThemeData(Theme);
    }
    return Secondary;
}

BOOL CDefView::HostSpecLook()
{
    if (m_HostSpecLook < 0)
    {
        LNT_SHELL_COLORS Shell = {};

        m_HostSpecLook = ShellFrame::ThemeShellColors(&Shell) && Shell.SpecSelection;
    }
    return m_HostSpecLook > 0;
}

BOOL CDefView::DrawHostThemedItem(HDC hdc, const RECT &Cell, UINT ItemState, BOOL Hot, COLORREF *Text)
{
    HTHEME Theme = GetWindowTheme(m_ListView);
    const BOOL Focus = ::GetFocus() == m_ListView;
    BOOL Selected = !!(ItemState & CDIS_SELECTED);
    INT State = 0;

    *Text = CLR_INVALID;
    if (Theme && IsThemePartDefined(Theme, LVP_LISTITEM, 0))
    {
        if (Selected && !Focus && !(m_ListView.GetStyle() & LVS_SHOWSELALWAYS))
            Selected = FALSE;
        State = Selected ? (Hot ? LISS_HOTSELECTED : Focus ? LISS_SELECTED : LISS_SELECTEDNOTFOCUS) : Hot ? LISS_HOT : 0;
        if (!State || FAILED(DrawThemeBackground(Theme, hdc, LVP_LISTITEM, State, &Cell, NULL)))
            return FALSE;
        if (FAILED(GetThemeColor(Theme, LVP_LISTITEM, State, TMT_TEXTCOLOR, Text)))
            *Text = CLR_INVALID;
        return TRUE;
    }
    if (!Selected || (!Focus && !(m_ListView.GetStyle() & LVS_SHOWSELALWAYS)))
        return FALSE;
    ::FillRect(hdc, &Cell, GetSysColorBrush(Focus ? COLOR_HIGHLIGHT : COLOR_3DFACE));
    *Text = GetSysColor(Focus ? COLOR_HIGHLIGHTTEXT : COLOR_BTNTEXT);
    return TRUE;
}

void CDefView::DrawHostRowSelection(NMLVCUSTOMDRAW *pDraw)
{
    const UINT Dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;
    const COLORREF Back = m_VisualColors[VPCF_BACKGROUND];
    const BOOL Dark = GetRValue(Back) * 299 + GetGValue(Back) * 587 + GetBValue(Back) * 114 < 128000;
    RECT Client, Row;

    ::GetClientRect(m_ListView, &Client);
    SetRect(&Row, MulDiv(16, Dpi, 96), pDraw->nmcd.rc.top, Client.right - MulDiv(2 + 14, Dpi, 96),
            pDraw->nmcd.rc.bottom);
    if (Row.right > Row.left && HostSpecLook())
        ShellFrame::FillRoundSmooth(pDraw->nmcd.hdc, Row, (float)MulDiv(4, Dpi, 96),
                                    ShellFrame::AccentSubtle(Back, Dark, !!(pDraw->nmcd.uItemState & CDIS_HOT)));
    else if (Row.right > Row.left)
        DrawHostThemedItem(pDraw->nmcd.hdc, Row, pDraw->nmcd.uItemState, !!(pDraw->nmcd.uItemState & CDIS_HOT),
                           &m_HostSelectedText);
    pDraw->nmcd.uItemState &= ~CDIS_SELECTED;
    pDraw->clrTextBk = CLR_NONE;
}

void CDefView::ApplyHostColumnWidths()
{
    HWND Header = m_ListView.IsWindow() ? ListView_GetHeader(m_ListView.m_hWnd) : NULL;

    if (!Header || !m_HostColumnWidths || !m_TemplateColumns || !HostListLook() ||
        m_FolderSettings.ViewMode != FVM_DETAILS || Header_GetItemCount(Header) != 4)
        return;

    const UINT Dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;
    const INT Padding = MulDiv(28, Dpi, 96), Date = MulDiv(160, Dpi, 96), Type = MulDiv(150, Dpi, 96);
    const INT Size = MulDiv(96, Dpi, 96);
    RECT Client;

    ::GetClientRect(m_ListView, &Client);

    const INT Visible = Client.right;
    const INT Stable = Visible + ((m_ListView.GetStyle() & WS_VSCROLL) ? GetSystemMetrics(SM_CXVSCROLL) : 0);
    const INT Name = max(MulDiv(180, Dpi, 96), Stable - 2 * Padding - Date - Type - Size);
    const INT Widths[4] = {Padding + Name - HostLabelPadding, Date, Type, Size};
    INT Used = 0;

    for (INT Column = 0; Column < 4; Column++)
    {
        const INT Width = max(0, min(Widths[Column], Visible - Used));

        if (m_ListView.GetColumnWidth(Column) != Width)
            ListView_SetColumnWidth(m_ListView.m_hWnd, Column, Width);
        Used += Width;
    }
}

void CDefView::PaintHostHeader(HWND Header, HDC Target)
{
    const UINT Dpi = GetDpiForWindow(Header) ? GetDpiForWindow(Header) : 96;
    const COLORREF Back = m_VisualColors[VPCF_BACKGROUND], Text = ExplorerContentTextColor();
    const BOOL Dark = GetRValue(Back) * 299 + GetGValue(Back) * 587 + GetBValue(Back) * 114 < 128000;
    const COLORREF Hover = BlendHeaderColor(Back, Dark ? RGB(255, 255, 255) : RGB(0, 0, 0), Dark ? 0x11 : 0x0B);
    const INT First = Header_OrderToIndex(Header, 0);
    COLORREF Secondary = BlendHeaderColor(Back, Text, Dark ? 0xB8 : 0x9E), Primary = Text;
    HTHEME Theme = OpenThemeData(Header, L"HEADER");
    BOOL ThemedTitles = Theme && SUCCEEDED(GetThemeColor(Theme, HP_HEADERITEM, HIS_NORMAL, TMT_TEXTCOLOR, &Secondary)) &&
                        SUCCEEDED(GetThemeColor(Theme, HP_HEADERITEM, HIS_HOT, TMT_TEXTCOLOR, &Primary));
    RECT Client;
    LOGFONTW Face = {};
    HFONT ListFont = (HFONT)m_ListView.SendMessageW(WM_GETFONT, 0, 0), Caption;
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ OldBitmap, OldFont;
    HBRUSH Brush;

    ::GetClientRect(Header, &Client);
    if (IsRectEmpty(&Client))
    {
        if (Theme)
            CloseThemeData(Theme);
        return;
    }
    Dc = CreateCompatibleDC(Target);
    Bitmap = CreateCompatibleBitmap(Target, Client.right, Client.bottom);
    OldBitmap = SelectObject(Dc, Bitmap);
    Brush = CreateSolidBrush(Back);
    FillRect(Dc, &Client, Brush);
    DeleteObject(Brush);
    if (!ListFont || ::GetObjectW(ListFont, sizeof(Face), &Face) != sizeof(Face))
        SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(Face), &Face, 0);
    Face.lfHeight = -MulDiv(12, Dpi, 96);
    Face.lfWeight = FW_NORMAL;
    Caption = CreateFontIndirectW(&Face);
    OldFont = SelectObject(Dc, Caption);
    SetBkMode(Dc, TRANSPARENT);
    for (INT Index = 0; Index < Header_GetItemCount(Header); ++Index)
    {
        WCHAR Label[MAX_PATH] = L"";
        HDITEMW Item = {HDI_TEXT | HDI_FORMAT};
        RECT Box, Title;
        SIZE Extent = {};
        INT Left, Glyph, Middle;
        COLORREF Color = Index == m_HeaderHot ? Primary : Secondary;

        Item.pszText = Label;
        Item.cchTextMax = _countof(Label);
        if (!Header_GetItemRect(Header, Index, &Box) || !Header_GetItem(Header, Index, &Item))
            continue;
        Box.bottom = min(Box.bottom, Box.top + MulDiv(32, Dpi, 96));
        Left = Box.left + (Index == First ? MulDiv(28, Dpi, 96) : HostLabelPadding);
        Middle = (Box.top + Box.bottom) / 2;
        Glyph = (Item.fmt & (HDF_SORTUP | HDF_SORTDOWN)) ? MulDiv(4 + 16, Dpi, 96) : 0;
        GetTextExtentPoint32W(Dc, Label, lstrlenW(Label), &Extent);
        if (Index == m_HeaderHot)
        {
            RECT Plate = {Left - MulDiv(6, Dpi, 96), Middle - MulDiv(12, Dpi, 96),
                          min(Box.right, Left + Extent.cx + Glyph + MulDiv(6, Dpi, 96)), Middle + MulDiv(12, Dpi, 96)};
            if (ThemedTitles)
                DrawThemeBackground(Theme, Dc, HP_HEADERITEM, HIS_HOT, &Plate, NULL);
            else
                ShellFrame::FillRoundSmooth(Dc, Plate, (float)MulDiv(4, Dpi, 96), Hover);
        }
        SetRect(&Title, Left, Box.top, max(Left, (INT)Box.right - Glyph), Box.bottom);
        SetTextColor(Dc, Color);
        DrawTextW(Dc, Label, -1, &Title, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (Glyph && Left + Extent.cx + Glyph <= Box.right)
        {
            const INT Size = MulDiv(16, Dpi, 96);
            HICON Icon = ShellFrame::CreateGlyphIcon((Item.fmt & HDF_SORTUP) ? L"arrow_sort_up_16_regular"
                                                                              : L"arrow_sort_down_16_regular",
                                                     Size, Color);

            if (Icon)
            {
                DrawIconEx(Dc, Left + Extent.cx + MulDiv(4, Dpi, 96), Middle - Size / 2, Icon, Size, Size, 0, NULL,
                           DI_NORMAL);
                DestroyIcon(Icon);
            }
        }
    }
    SelectObject(Dc, OldFont);
    DeleteObject(Caption);
    if (Theme)
        CloseThemeData(Theme);
    BitBlt(Target, 0, 0, Client.right, Client.bottom, Dc, 0, 0, SRCCOPY);
    SelectObject(Dc, OldBitmap);
    DeleteObject(Bitmap);
    DeleteDC(Dc);
}

void CDefView::PaintHostEmptyState(HDC Target, const RECT &Client)
{
    const UINT Dpi = GetDpiForWindow(m_ListView) ? GetDpiForWindow(m_ListView) : 96;
    const INT Size = MulDiv(72, Dpi, 96), Gap = MulDiv(12, Dpi, 96), Margin = MulDiv(16, Dpi, 96);
    const COLORREF Back = m_VisualColors[VPCF_BACKGROUND], Text = ExplorerContentTextColor();
    const BOOL Dark = GetRValue(Back) * 299 + GetGValue(Back) * 587 + GetBValue(Back) * 114 < 128000;
    HWND Header = ListView_GetHeader(m_ListView.m_hWnd);
    RECT Area = Client, Label;
    WCHAR Message[128], Module[MAX_PATH];
    HICON Icon = NULL;
    HFONT ListFont = (HFONT)m_ListView.SendMessageW(WM_GETFONT, 0, 0), Body = NULL;
    LOGFONTW Face;
    HGDIOBJ OldFont;
    INT Top;

    if (!LoadStringW(shell32_hInstance, IDS_FOLDER_EMPTY, Message, _countof(Message)))
        return;
    if (Header && ::IsWindowVisible(Header))
    {
        RECT Bar;
        ::GetWindowRect(Header, &Bar);
        Area.top += Bar.bottom - Bar.top;
    }
    Area.bottom = max(Area.top, Area.bottom - Margin);
    if (ListFont && ::GetObjectW(ListFont, sizeof(Face), &Face) == sizeof(Face))
    {
        Face.lfHeight = -MulDiv(14, Dpi, 96);
        Body = CreateFontIndirectW(&Face);
    }
    OldFont = SelectObject(Target, Body ? Body : ListFont);
    SetRect(&Label, Area.left + Margin, 0, max(Area.left + Margin, (INT)Area.right - Margin), 0);
    DrawTextW(Target, Message, -1, &Label, DT_CALCRECT | DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    Label.left = Area.left + Margin;
    Label.right = max(Label.left, (INT)Area.right - Margin);
    Top = Area.top + ((Area.bottom - Area.top) - (Size + Gap + (Label.bottom - Label.top))) / 2;
    if (GetModuleFileNameW(shell32_hInstance, Module, _countof(Module)) &&
        SHDefExtractIconW(Module, -IDI_SHELL_FOLDER_OPEN, 0, &Icon, NULL, MAKELONG(Size, Size)) == S_OK && Icon)
    {
        HDC Memory = CreateCompatibleDC(Target);
        HBITMAP Bitmap = CreateCompatibleBitmap(Target, Size, Size);
        HGDIOBJ OldBitmap = SelectObject(Memory, Bitmap);
        RECT Square = {0, 0, Size, Size};
        BLENDFUNCTION Blend = {AC_SRC_OVER, 0, 179, 0};

        SHFillRectClr(Memory, &Square, Back);
        DrawIconEx(Memory, 0, 0, Icon, Size, Size, 0, NULL, DI_NORMAL);
        GdiAlphaBlend(Target, (Area.left + Area.right - Size) / 2, Top, Size, Size, Memory, 0, 0, Size, Size, Blend);
        SelectObject(Memory, OldBitmap);
        DeleteObject(Bitmap);
        DeleteDC(Memory);
        DestroyIcon(Icon);
    }
    OffsetRect(&Label, 0, Top + Size + Gap - Label.top);
    SetBkMode(Target, TRANSPARENT);
    SetTextColor(Target, BlendHeaderColor(Back, Text, Dark ? 0x80 : 0x75));
    DrawTextW(Target, Message, -1, &Label, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(Target, OldFont);
    if (Body)
        DeleteObject(Body);
}

LRESULT CALLBACK CDefView::HostHeaderProc(HWND Header, UINT Msg, WPARAM wParam, LPARAM lParam, UINT_PTR Id,
                                          DWORD_PTR Data)
{
    CDefView *View = reinterpret_cast<CDefView *>(Data);

    switch (Msg)
    {
        case HDM_LAYOUT:
        {
            LRESULT Result = DefSubclassProc(Header, Msg, wParam, lParam);
            HDLAYOUT *Layout = reinterpret_cast<HDLAYOUT *>(lParam);
            const UINT Dpi = GetDpiForWindow(Header) ? GetDpiForWindow(Header) : 96;

            if (Result && Layout && Layout->prc && Layout->pwpos && Layout->pwpos->cy > 0)
            {
                const INT Height = MulDiv(32 + 6, Dpi, 96);

                Layout->prc->top += Height - Layout->pwpos->cy;
                Layout->pwpos->cy = Height;
            }
            return Result;
        }
        case WM_NCHITTEST:
        {
            POINT Point = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const UINT Dpi = GetDpiForWindow(Header) ? GetDpiForWindow(Header) : 96;

            ::ScreenToClient(Header, &Point);
            if (Point.y >= MulDiv(32, Dpi, 96))
                return HTTRANSPARENT;
            break;
        }
        case WM_ERASEBKGND:
            return TRUE;
        case WM_PAINT:
        {
            PAINTSTRUCT Paint;
            HDC Dc = ::BeginPaint(Header, &Paint);

            if (Dc)
                View->PaintHostHeader(Header, Dc);
            ::EndPaint(Header, &Paint);
            return 0;
        }
        case WM_PRINTCLIENT:
            View->PaintHostHeader(Header, (HDC)wParam);
            return 0;
        case WM_MOUSEMOVE:
        {
            HDHITTESTINFO Hit = {{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}};
            INT Item = (INT)DefSubclassProc(Header, HDM_HITTEST, 0, (LPARAM)&Hit);

            if (!(Hit.flags & HHT_ONHEADER))
                Item = -1;
            if (Item != View->m_HeaderHot)
            {
                TRACKMOUSEEVENT Track = {sizeof(Track), TME_LEAVE, Header};

                View->m_HeaderHot = Item;
                TrackMouseEvent(&Track);
                ::InvalidateRect(Header, NULL, FALSE);
            }
            break;
        }
        case WM_MOUSELEAVE:
            View->m_HeaderHot = -1;
            ::InvalidateRect(Header, NULL, FALSE);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(Header, HostHeaderProc, Id);
            View->m_HeaderStyled = FALSE;
            break;
    }
    return DefSubclassProc(Header, Msg, wParam, lParam);
}

HRESULT STDMETHODCALLTYPE CDefView::GetColor(VPCOLORFLAGS vpcf, COLORREF *pcr)
{
    if (!pcr)
        return E_POINTER;
    switch (vpcf)
    {
        case VPCF_BACKGROUND:
        case VPCF_TEXTBACKGROUND:
            *pcr = m_VisualColors[vpcf] != CLR_INVALID ? m_VisualColors[vpcf] : ComputerViewBackgroundColor();
            return S_OK;
        case VPCF_TEXT:
        case VPCF_SUBTEXT:
            *pcr = m_VisualColors[vpcf] != CLR_INVALID ? m_VisualColors[vpcf] : ExplorerContentTextColor();
            return S_OK;
        case VPCF_SORTCOLUMN:
            *pcr = m_VisualColors[vpcf] != CLR_INVALID ? m_VisualColors[vpcf] : ComputerViewBackgroundColor();
            return S_OK;
        default:
            *pcr = CLR_INVALID;
            return E_INVALIDARG;
    }
}

HRESULT STDMETHODCALLTYPE CDefView::SetItemHeight(int cyItemInPixels)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetItemHeight(int *cyItemInPixels)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetFont(const LOGFONTW *plf, BOOL bRedraw)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetFont(LOGFONTW *plf)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetTheme(LPCWSTR pszSubAppName, LPCWSTR pszSubIdList)
{
    if (!m_ListView.IsWindow())
        return E_UNEXPECTED;
    return SetWindowTheme(m_ListView, pszSubAppName, pszSubIdList);
}

HRESULT STDMETHODCALLTYPE CDefView::GetSpacing(POINT *ppt)
{
    TRACE("(%p)->(%p)\n", this, ppt);

    if (!m_ListView)
    {
        ERR("!m_ListView\n");
        return S_FALSE;
    }

    if (ppt)
    {
        SIZE spacing;
        m_ListView.GetItemSpacing(spacing);

        ppt->x = spacing.cx;
        ppt->y = spacing.cy;
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetDefaultSpacing(POINT *ppt)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetAutoArrange()
{
    return ((m_ListView.GetStyle() & LVS_AUTOARRANGE) ? S_OK : S_FALSE);
}

HRESULT CDefView::_GetSnapToGrid()
{
    DWORD dwExStyle = (DWORD)m_ListView.SendMessage(LVM_GETEXTENDEDLISTVIEWSTYLE, 0, 0);
    return ((dwExStyle & LVS_EX_SNAPTOGRID) ? S_OK : S_FALSE);
}

HRESULT STDMETHODCALLTYPE CDefView::SelectItem(int iItem, DWORD dwFlags)
{
    LVITEMW lvItem;

    TRACE("(%p)->(%d, %x)\n", this, iItem, dwFlags);

    lvItem.state = 0;
    lvItem.stateMask = LVIS_SELECTED;

    if (dwFlags & SVSI_ENSUREVISIBLE)
        m_ListView.EnsureVisible(iItem, 0);

    /* all items */
    if (dwFlags & SVSI_DESELECTOTHERS)
        m_ListView.SetItemState(-1, 0, LVIS_SELECTED);

    /* this item */
    if (dwFlags & SVSI_SELECT)
        lvItem.state |= LVIS_SELECTED;

    if (dwFlags & SVSI_FOCUSED)
    {
        lvItem.state |= LVIS_FOCUSED;
        lvItem.stateMask |= LVIS_FOCUSED;
    }

    m_ListView.SetItemState(iItem, lvItem.state, lvItem.stateMask);

    if ((dwFlags & SVSI_EDIT) == SVSI_EDIT)
    {
        m_ListView.SetFocus();
        m_ListView.EditLabel(iItem);
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SelectAndPositionItems(UINT cidl, PCUITEMID_CHILD_ARRAY apidl, POINT *apt, DWORD dwFlags)
{
    ASSERT(m_ListView);
    m_ListView.SetItemState(-1, 0, LVIS_SELECTED); // Reset the selection
    for (UINT i = 0 ; i < cidl; i++)
    {
        int lvIndex = LV_FindItemByPidl(apidl[i]);
        if (lvIndex != -1)
            SelectAndPositionItem(lvIndex, dwFlags, apt ? &apt[i] : NULL);
        else if (apt && !m_FillComplete)
            SaveItemPosition(apidl[i], apt[i]);
    }
    return S_OK;
}


// IFolderView2 implementation

HRESULT STDMETHODCALLTYPE CDefView::SetGroupBy(REFPROPERTYKEY key, BOOL ascending)
{
    if (IsEqualGUID(key.fmtid, GUID_NULL) && key.pid == 0)
        return S_OK;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetGroupBy(PROPERTYKEY *pkey, BOOL *ascending)
{
    if (!pkey)
        return E_POINTER;
    pkey->fmtid = GUID_NULL;
    pkey->pid = 0;
    if (ascending)
        *ascending = TRUE;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetViewProperty(PCUITEMID_CHILD pidl, REFPROPERTYKEY propkey, REFPROPVARIANT propvar)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetViewProperty(PCUITEMID_CHILD pidl, REFPROPERTYKEY propkey, PROPVARIANT *propvar)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetTileViewProperties(PCUITEMID_CHILD pidl, LPCWSTR prop_list)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetExtendedTileViewProperties(PCUITEMID_CHILD pidl, LPCWSTR prop_list)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetText(FVTEXTTYPE type, LPCWSTR text)
{
    return E_NOTIMPL;
}

void CDefView::ApplyFolderFlags(DWORD dwOldFlags)
{
    DWORD dwChanged = dwOldFlags ^ m_FolderSettings.fFlags;
    DWORD dwFlags = m_FolderSettings.fFlags;

    if (!m_ListView)
        return;

    if ((dwChanged & FWF_AUTOARRANGE) && !IsComputerTileView())
        m_ListView.ModifyStyle((dwFlags & FWF_AUTOARRANGE) ? 0 : LVS_AUTOARRANGE, (dwFlags & FWF_AUTOARRANGE) ? LVS_AUTOARRANGE : 0);
    if (dwChanged & FWF_SINGLESEL)
        m_ListView.ModifyStyle((dwFlags & FWF_SINGLESEL) ? 0 : LVS_SINGLESEL, (dwFlags & FWF_SINGLESEL) ? LVS_SINGLESEL : 0);
    if (dwChanged & FWF_NOCOLUMNHEADER)
        m_ListView.ModifyStyle((dwFlags & FWF_NOCOLUMNHEADER) ? 0 : LVS_NOCOLUMNHEADER, (dwFlags & FWF_NOCOLUMNHEADER) ? LVS_NOCOLUMNHEADER : 0);
    if (dwChanged & FWF_SNAPTOGRID)
        m_ListView.SetExtendedListViewStyle(LVS_EX_SNAPTOGRID, (dwFlags & FWF_SNAPTOGRID) ? LVS_EX_SNAPTOGRID : 0);
    if (dwChanged & FWF_FULLROWSELECT)
        m_ListView.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT, (dwFlags & FWF_FULLROWSELECT) ? LVS_EX_FULLROWSELECT : 0);
    if (dwChanged & FWF_CHECKSELECT)
        m_ListView.SetExtendedListViewStyle(LVS_EX_CHECKBOXES, (dwFlags & FWF_CHECKSELECT) ? LVS_EX_CHECKBOXES : 0);
    if (dwChanged & FWF_NOCLIENTEDGE)
        m_ListView.ModifyStyleEx((dwFlags & FWF_NOCLIENTEDGE) ? WS_EX_CLIENTEDGE : 0, (dwFlags & FWF_NOCLIENTEDGE) ? 0 : WS_EX_CLIENTEDGE, SWP_FRAMECHANGED);
    if (dwChanged & (FWF_AUTOARRANGE | FWF_SNAPTOGRID))
        m_ListView.Arrange(LVA_DEFAULT);
    if (dwChanged & FWF_NOICONS)
        m_ListView.ShowWindow((dwFlags & FWF_NOICONS) ? SW_HIDE : SW_SHOW);
}

HRESULT STDMETHODCALLTYPE CDefView::SetCurrentFolderFlags(DWORD mask, DWORD flags)
{
    DWORD dwOldFlags = m_FolderSettings.fFlags;

    m_FolderSettings.fFlags = (dwOldFlags & ~mask) | (flags & mask);
    ApplyFolderFlags(dwOldFlags);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetCurrentFolderFlags(DWORD *flags)
{
    if (flags)
        *flags = m_FolderSettings.fFlags;
    return S_OK;
}

HRESULT CDefView::FindListColumnByKey(REFPROPERTYKEY key, int *pListCol)
{
    if (!m_pSF2Parent)
        return E_NOTIMPL;

    for (UINT FoldCol = 0;; FoldCol++)
    {
        SHCOLUMNID scid;
        if (FAILED(m_pSF2Parent->MapColumnToSCID(FoldCol, &scid)))
            break;
        if (!IsEqualGUID(scid.fmtid, key.fmtid) || scid.pid != key.pid)
            continue;
        HRESULT hr = MapFolderColumnToListColumn(FoldCol);
        if (FAILED(hr))
            return hr;
        *pListCol = hr;
        return S_OK;
    }
    return E_INVALIDARG;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSortColumnCount(int *columns)
{
    if (!columns)
        return E_POINTER;
    *columns = (m_sortInfo.ListColumn != LISTVIEW_SORT_INFO::UNSPECIFIEDCOLUMN) ? 1 : 0;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetSortColumns(const SORTCOLUMN *columns, int count)
{
    int ListCol;
    HRESULT hr;

    if (!columns || count < 1)
        return E_INVALIDARG;

    hr = FindListColumnByKey(columns[0].propkey, &ListCol);
    if (FAILED(hr))
        return hr;

    if (!_Sort(ListCol))
        return E_FAIL;
    if ((m_sortInfo.Direction > 0) != (columns[0].direction == SORT_ASCENDING) && !_Sort(ListCol))
        return E_FAIL;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSortColumns(SORTCOLUMN *columns, int count)
{
    SHCOLUMNID scid;
    HRESULT hr;

    if (!columns || count < 1)
        return E_INVALIDARG;
    if (m_sortInfo.ListColumn == LISTVIEW_SORT_INFO::UNSPECIFIEDCOLUMN || !m_pSF2Parent)
        return E_FAIL;

    hr = m_pSF2Parent->MapColumnToSCID(MapListColumnToFolderColumn(m_sortInfo.ListColumn), &scid);
    if (FAILED(hr))
        return hr;
    columns[0].propkey.fmtid = scid.fmtid;
    columns[0].propkey.pid = scid.pid;
    columns[0].direction = (m_sortInfo.Direction < 0) ? SORT_DESCENDING : SORT_ASCENDING;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetItem(int item, REFIID riid, void **ppv)
{
    if (!ppv)
        return E_POINTER;
    *ppv = NULL;

    PCUITEMID_CHILD pidl = _PidlByItem(item);
    if (!pidl)
        return E_INVALIDARG;

    CComPtr<IShellItem> psi;
    HRESULT hr = SHCreateShellItem(m_pidlParent, m_pSFParent, pidl, &psi);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    return psi->QueryInterface(riid, ppv);
}

HRESULT STDMETHODCALLTYPE CDefView::GetVisibleItem(int start, BOOL previous, int *item)
{
    int count, next;

    if (!item)
        return E_POINTER;
    *item = -1;
    if (!m_ListView)
        return E_FAIL;

    count = m_ListView.GetItemCount();
    if (previous)
        next = (start < 0) ? count - 1 : start - 1;
    else
        next = start + 1;
    if (next < 0 || next >= count)
        return S_FALSE;
    *item = next;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSelectedItem(int start, int *item)
{
    if (!item)
        return E_POINTER;
    *item = -1;
    if (!m_ListView)
        return E_FAIL;

    *item = m_ListView.GetNextItem(start, LVNI_SELECTED);
    return (*item == -1) ? S_FALSE : S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSelection(BOOL none_implies_folder, IShellItemArray **array)
{
    CSimpleArray<PCUITEMID_CHILD> items;
    HRESULT hr;

    if (!array)
        return E_POINTER;
    *array = NULL;

    hr = GetViewItems(SVGIO_SELECTION, items);
    if (FAILED(hr))
        return hr;

    if (items.GetSize())
        return SHCreateShellItemArray(m_pidlParent, m_pSFParent, items.GetSize(), items.GetData(), array);
    if (none_implies_folder && m_pidlParent)
        return SHCreateShellItemArrayFromIDLists(1, (PCIDLIST_ABSOLUTE_ARRAY)&m_pidlParent, array);
    return E_FAIL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSelectionState(PCUITEMID_CHILD pidl, DWORD *flags)
{
    if (!flags)
        return E_POINTER;
    *flags = 0;
    if (!m_ListView)
        return E_FAIL;

    int lvIndex = LV_FindItemByPidl(pidl);
    if (lvIndex == -1)
        return E_INVALIDARG;

    UINT state = m_ListView.GetItemState(lvIndex, LVIS_SELECTED | LVIS_FOCUSED);
    if (state & LVIS_SELECTED)
        *flags |= SVSI_SELECT;
    if (state & LVIS_FOCUSED)
        *flags |= SVSI_FOCUSED;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::InvokeVerbOnSelection(LPCSTR verb)
{
    if (!verb)
        return OpenSelectedItems(NULL);

    if (m_ListView.GetSelectedCount() == 0)
        return S_OK;

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu)
        return E_OUTOFMEMORY;

    CComPtr<IContextMenu> pCM;
    HRESULT hr = GetItemObject(SVGIO_SELECTION, IID_PPV_ARG(IContextMenu, &pCM));
    MenuCleanup _(pCM, hMenu);
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;

    hr = pCM->QueryContextMenu(hMenu, 0, DVIDM_CONTEXTMENU_FIRST, DVIDM_CONTEXTMENU_LAST,
                               CMF_NORMAL | GetContextMenuFlags(m_pShellBrowser, 0));
    if (FAILED_UNEXPECTEDLY(hr))
        return hr;
    return InvokeContextMenuCommand(pCM, verb, NULL);
}

HRESULT STDMETHODCALLTYPE CDefView::SetViewModeAndIconSize(FOLDERVIEWMODE mode, int size)
{
    return SetViewMode(mode, size, mode == FVM_ICON || mode == FVM_SMALLICON);
}

HRESULT STDMETHODCALLTYPE CDefView::GetViewModeAndIconSize(FOLDERVIEWMODE *mode, int *size)
{
    if (!mode && !size)
        return E_POINTER;
    if (mode)
        *mode = (FOLDERVIEWMODE)m_FolderSettings.ViewMode;
    if (size)
    {
        int cx = 0, cy = 0;
        HIMAGELIST himl = m_ListView ? ListView_GetImageList(m_ListView, m_FolderSettings.ViewMode == FVM_ICON ? LVSIL_NORMAL : LVSIL_SMALL) : NULL;
        if (!himl || !ImageList_GetIconSize(himl, &cx, &cy))
            cx = GetSystemMetrics(m_FolderSettings.ViewMode == FVM_ICON ? SM_CXICON : SM_CXSMICON);
        *size = cx;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetGroupSubsetCount(UINT visible_rows)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetGroupSubsetCount(UINT *visible_rows)
{
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::IsMoveInSameFolder()
{
    return m_pSourceDataObject ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDefView::DoRename()
{
    if (!m_ListView)
        return E_FAIL;

    int lvIndex = m_ListView.GetNextItem(-1, LVNI_FOCUSED);
    if (lvIndex == -1)
        lvIndex = m_ListView.GetNextItem(-1, LVNI_SELECTED);
    if (lvIndex == -1 || !(GetItemAttributes(lvIndex, SFGAO_CANRENAME) & SFGAO_CANRENAME))
        return E_FAIL;
    m_ListView.SetFocus();
    return m_ListView.EditLabel(lvIndex) ? S_OK : E_FAIL;
}

// IShellView2 implementation

HRESULT STDMETHODCALLTYPE CDefView::GetView(SHELLVIEWID *pVid, ULONG view_type)
{
    if (view_type == SV2GV_DEFAULTVIEW)
    {
        *pVid = VID_Default;
        return S_OK;
    }
    if (view_type == SV2GV_CURRENTVIEW)
        view_type = m_FolderSettings.ViewMode;
    if ((int)view_type < 0)
        return E_UNEXPECTED;

    view_type += FVM_FIRST;
    if (!IsSupportedFolderViewMode(view_type))
        return E_INVALIDARG;
    *pVid = *FolderViewModeToShellViewId(view_type);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::CreateViewWindow2(LPSV2CVW2_PARAMS view_params)
{
    return CreateViewWindow3(view_params->psbOwner, view_params->psvPrev,
        SV3CVW3_DEFAULT, (FOLDERFLAGS)view_params->pfs->fFlags, (FOLDERFLAGS)view_params->pfs->fFlags,
        (FOLDERVIEWMODE)view_params->pfs->ViewMode, view_params->pvid, view_params->prcView, &view_params->hwndView);
}

HRESULT STDMETHODCALLTYPE CDefView::CreateViewWindow3(IShellBrowser *psb, IShellView *psvPrevious, SV3CVW3_FLAGS view_flags, FOLDERFLAGS mask, FOLDERFLAGS flags, FOLDERVIEWMODE mode, const SHELLVIEWID *view_id, const RECT *prcView, HWND *hwnd)
{
    const UINT SUPPORTED_SV3CVW3 = SV3CVW3_FORCEVIEWMODE | SV3CVW3_FORCEFOLDERFLAGS;
    const UINT IGNORE_FWF = FWF_OWNERDATA; // FIXME: Support this

    *hwnd = NULL;

    TRACE("(%p)->(shlview=%p shlbrs=%p rec=%p hwnd=%p vmode=%x flags=%x)\n", this, psvPrevious, psb, prcView, hwnd, mode, flags);
    if (prcView != NULL)
        TRACE("-- left=%i top=%i right=%i bottom=%i\n", prcView->left, prcView->top, prcView->right, prcView->bottom);

    /* Validate the Shell Browser */
    if (psb == NULL || m_hWnd)
        return E_UNEXPECTED;

    if (view_flags & ~SUPPORTED_SV3CVW3)
        FIXME("unsupported view flags 0x%08x\n", view_flags & ~SUPPORTED_SV3CVW3);

    /* Set up the member variables */
    m_pShellBrowser = psb;
    m_FolderSettings.ViewMode = mode;
    m_FolderSettings.fFlags = (mask & flags) & ~IGNORE_FWF;

    if (view_id)
    {
        FOLDERVIEWMODE temp = (FOLDERVIEWMODE)ShellViewIdToFolderViewMode(view_id);
        if (IsSupportedFolderViewMode(temp))
            mode = temp;
        else if (*view_id == VID_Default)
            mode = FVM_AUTO;
        else
            FIXME("Ignoring unrecognized VID %s\n", debugstr_guid(view_id));
    }
    if (mode == FVM_AUTO)
        m_FolderSettings.ViewMode = GetDefaultViewMode();

    if (m_FolderSettings.ViewMode != FVM_CONTENT && !IsSupportedFolderViewMode(m_FolderSettings.ViewMode))
    {
        ERR("Ignoring %s FVM %u\n", FolderViewModeToShellViewId(m_FolderSettings.ViewMode)
            ? "unsupported" : "invalid", m_FolderSettings.ViewMode);
        m_FolderSettings.ViewMode = FVM_ICON;
    }
    const UINT requestedViewMode = m_FolderSettings.ViewMode;

    /* Get our parent window */
    m_pShellBrowser->GetWindow(&m_hWndParent);
    _DoFolderViewCB(SFVM_HWNDMAIN, 0, (LPARAM)m_hWndParent);

    /* Try to get the ICommDlgBrowserInterface, adds a reference !!! */
    m_pCommDlgBrowser = NULL;
    if (SUCCEEDED(m_pShellBrowser->QueryInterface(IID_PPV_ARG(ICommDlgBrowser, &m_pCommDlgBrowser))))
    {
        TRACE("-- CommDlgBrowser\n");
    }

    LoadViewState();
    if (view_flags & SV3CVW3_FORCEVIEWMODE)
        m_FolderSettings.ViewMode = requestedViewMode;
    if (view_flags & SV3CVW3_FORCEFOLDERFLAGS)
        m_FolderSettings.fFlags = (mask & flags) & ~IGNORE_FWF;

    RECT rcView = *prcView;
    Create(m_hWndParent, rcView, NULL, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP, 0, 0U);
    if (m_hWnd == NULL)
        return E_FAIL;

    *hwnd = m_hWnd;

    CheckToolbar();

    if (!*hwnd)
        return E_FAIL;

    _DoFolderViewCB(SFVM_WINDOWCREATED, (WPARAM)m_hWnd, 0);

    SetWindowPos(HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    UpdateWindow();

    _MergeMenus();

    _MergeToolbar();

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::HandleRename(LPCITEMIDLIST pidl)
{
    if (!pidl)
    {
        int idx = m_ListView.GetNextItem(-1, LVNI_SELECTED | LVNI_FOCUSED);
        if (idx < 0)
            idx = m_ListView.GetNextItem(-1, LVNI_SELECTED);
        pidl = _PidlByItem(idx);
    }
    if (ILFindLastID(pidl) != pidl)
        return E_INVALIDARG;
    return SelectItem(pidl, SVSI_EDIT | SVSI_ENSUREVISIBLE | SVSI_FOCUSED | SVSI_SELECT);
}

HRESULT CDefView::SelectAndPositionItem(int Idx, UINT fSVSI, POINT *ppt)
{
    if (Idx == -1)
        return fSVSI == SVSI_DESELECTOTHERS ? SelectItem(-2, fSVSI) : E_INVALIDARG;
    if (ppt)
    {
        DWORD ExStyle = m_ListView.SetExtendedListViewStyle(0, LVS_EX_SNAPTOGRID);

        m_ListView.SetItemPosition(Idx, ppt);
        if (ExStyle & LVS_EX_SNAPTOGRID)
            m_ListView.SetExtendedListViewStyle(LVS_EX_SNAPTOGRID, LVS_EX_SNAPTOGRID);
        UpdateSavedItemPosition(Idx);
    }
    return SelectItem(Idx, fSVSI); // After SetItemPosition for SVSI_ENSUREVISIBLE
}

HRESULT STDMETHODCALLTYPE CDefView::SelectAndPositionItem(LPCITEMIDLIST item, UINT flags, POINT *point)
{
    if (!item)
        return SelectAndPositionItem(-1, flags, point);
    int idx = LV_FindItemByPidl(item);
    return idx != -1 ? SelectAndPositionItem(idx, flags, point) : S_FALSE;
}

// IShellFolderView implementation

HRESULT STDMETHODCALLTYPE CDefView::Rearrange(LPARAM sort)
{
    _Sort(LOWORD(sort & SHCIDS_COLUMNMASK));
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetArrangeParam(LPARAM *sort)
{
    int col = m_sortInfo.ListColumn;
    *sort = col != LISTVIEW_SORT_INFO::UNSPECIFIEDCOLUMN ? col : 0;
    return col != LISTVIEW_SORT_INFO::UNSPECIFIEDCOLUMN ? S_OK : S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDefView::ArrangeGrid()
{
    m_ListView.SetExtendedListViewStyle(LVS_EX_SNAPTOGRID, LVS_EX_SNAPTOGRID);
    m_ListView.Arrange(LVA_SNAPTOGRID);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::AutoArrange()
{
    m_ListView.ModifyStyle(0, LVS_AUTOARRANGE);
    m_ListView.Arrange(LVA_DEFAULT);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::AddObject(PITEMID_CHILD pidl, UINT *item)
{
    TRACE("(%p)->(%p %p)\n", this, pidl, item);
    if (!m_ListView)
    {
        ERR("!m_ListView\n");
        return E_FAIL;
    }
    *item = AddChangedItem(pidl);
    return (int)*item >= 0 ? S_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE CDefView::GetObject(PITEMID_CHILD *pidl, UINT item)
{
    TRACE("(%p)->(%p %d)\n", this, pidl, item);
    return Item(item, pidl);
}

HRESULT STDMETHODCALLTYPE CDefView::RemoveObject(PITEMID_CHILD pidl, UINT *item)
{
    TRACE("(%p)->(%p %p)\n", this, pidl, item);

    if (!m_ListView)
    {
        ERR("!m_ListView\n");
        return E_FAIL;
    }

    if (pidl)
    {
        *item = LV_FindItemByPidl(ILFindLastID(pidl));
        m_ListView.DeleteItem(*item);
    }
    else
    {
        *item = 0;
        m_ListView.DeleteAllItems();
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetObjectCount(UINT *count)
{
    TRACE("(%p)->(%p)\n", this, count);
    *count = m_ListView.GetItemCount();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetObjectCount(UINT count, UINT flags)
{
    FIXME("(%p)->(%d %x) stub\n", this, count, flags);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::UpdateObject(PITEMID_CHILD pidl_old, PITEMID_CHILD pidl_new, UINT *item)
{
    FIXME("(%p)->(%p %p %p) stub\n", this, pidl_old, pidl_new, item);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::RefreshObject(PITEMID_CHILD pidl, UINT *item)
{
    FIXME("(%p)->(%p %p) stub\n", this, pidl, item);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetRedraw(BOOL redraw)
{
    TRACE("(%p)->(%d)\n", this, redraw);
    if (m_ListView)
        m_ListView.SetRedraw(redraw);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSelectedCount(UINT *count)
{
    *count = m_ListView.GetSelectedCount();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetSelectedObjects(PCUITEMID_CHILD **pidl, UINT *items)
{
    TRACE("(%p)->(%p %p)\n", this, pidl, items);

    *items = GetSelections();

    if (*items)
    {
        *pidl = static_cast<PCUITEMID_CHILD *>(LocalAlloc(0, *items * sizeof(PCUITEMID_CHILD)));
        if (!*pidl)
        {
            return E_OUTOFMEMORY;
        }

        // It's documented that caller shouldn't free the PIDLs, only the array itself
        memcpy(*pidl, m_apidl, *items * sizeof(PCUITEMID_CHILD));
    }

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::IsDropOnSource(IDropTarget *drop_target)
{
    if ((m_iDragOverItem == -1 || m_pCurDropTarget == NULL) &&
        (m_pSourceDataObject.p))
    {
        return S_OK;
    }

    return S_FALSE;
}

HRESULT STDMETHODCALLTYPE CDefView::GetDragPoint(POINT *pt)
{
    if (!pt)
        return E_INVALIDARG;

    *pt = m_ptFirstMousePos;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::GetDropPoint(POINT *pt)
{
    FIXME("(%p)->(%p) stub\n", this, pt);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::MoveIcons(IDataObject *obj)
{
    TRACE("(%p)->(%p)\n", this, obj);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetItemPos(PCUITEMID_CHILD pidl, POINT *pt)
{
    FIXME("(%p)->(%p %p) stub\n", this, pidl, pt);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::IsBkDropTarget(IDropTarget *drop_target)
{
    FIXME("(%p)->(%p) stub\n", this, drop_target);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetClipboard(BOOL move)
{
    if (!move)
        return S_OK;

    UINT CutCount = 0;
    for (int i = -1; (i = m_ListView.GetNextItem(i, LVNI_SELECTED)) != -1;)
    {
        if (!CutCount++)
        {
            // Turn off the LVIS_CUT LVM_SETCALLBACKMASK optimization
            m_ListView.SendMessageW(LVM_SETCALLBACKMASK, m_ListView.SendMessageW(LVM_GETCALLBACKMASK, 0, 0) & ~LVIS_CUT, 0);
            RefreshGhostedState();
        }
        m_ListView.SetItemState(i, LVIS_CUT, LVIS_CUT);
    }
    if (CutCount)
    {
        m_ClipboardChain.Hook(m_hWnd);
        m_HasCutItems = true;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetPoints(IDataObject *obj)
{
    FIXME("(%p)->(%p) stub\n", this, obj);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::GetItemSpacing(ITEMSPACING *spacing)
{
    FIXME("(%p)->(%p) stub\n", this, spacing);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::SetCallback(IShellFolderViewCB  *new_cb, IShellFolderViewCB **old_cb)
{
    if (old_cb)
        *old_cb = m_pShellFolderViewCB.Detach();

    m_pShellFolderViewCB = new_cb;
    m_pFolderFilter = NULL;
    if (new_cb)
        new_cb->QueryInterface(IID_PPV_ARG(IFolderFilter, &m_pFolderFilter));
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::Select(UINT flags)
{
    FIXME("(%p)->(%d) stub\n", this, flags);
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE CDefView::QuerySupport(UINT *support)
{
    TRACE("(%p)->(%p)\n", this, support);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetAutomationObject(IDispatch *disp)
{
    FIXME("(%p)->(%p) stub\n", this, disp);
    return E_NOTIMPL;
}

HRESULT WINAPI CDefView::QueryStatus(const GUID *pguidCmdGroup, ULONG cCmds, OLECMD *prgCmds, OLECMDTEXT *pCmdText)
{
    FIXME("(%p)->(%p(%s) 0x%08x %p %p\n",
          this, pguidCmdGroup, debugstr_guid(pguidCmdGroup), cCmds, prgCmds, pCmdText);

    if (!prgCmds)
        return E_INVALIDARG;
    if (pguidCmdGroup)
        return OLECMDERR_E_UNKNOWNGROUP;

    for (UINT i = 0; i < cCmds; i++)
        prgCmds[i].cmdf = (prgCmds[i].cmdID == OLECMDID_REFRESH) ? OLECMDF_ENABLED : 0;

    return OLECMDERR_E_UNKNOWNGROUP;
}

///
// ISVOleCmdTarget_Exec(IOleCommandTarget)
//
// nCmdID is the OLECMDID_* enumeration
HRESULT WINAPI CDefView::Exec(const GUID *pguidCmdGroup, DWORD nCmdID, DWORD nCmdexecopt, VARIANT *pvaIn, VARIANT *pvaOut)
{
    FIXME("(%p)->(\n\tTarget GUID:%s Command:0x%08x Opt:0x%08x %p %p)\n",
          this, debugstr_guid(pguidCmdGroup), nCmdID, nCmdexecopt, pvaIn, pvaOut);

    if (!pguidCmdGroup)
        return (nCmdID == OLECMDID_REFRESH) ? Refresh() : OLECMDERR_E_UNKNOWNGROUP;

    if (IsEqualCLSID(*pguidCmdGroup, m_Category))
    {
        if (nCmdID == FCIDM_SHVIEW_AUTOARRANGE)
        {
            if (V_VT(pvaIn) != VT_INT_PTR)
                return OLECMDERR_E_NOTSUPPORTED;

            TPMPARAMS params;
            params.cbSize = sizeof(params);
            params.rcExclude = *(RECT*) V_INTREF(pvaIn);

            if (m_hMenuViewModes)
            {
                // Duplicate all but the last two items of the view modes menu
                HMENU hmenuViewPopup = CreatePopupMenu();
                Shell_MergeMenus(hmenuViewPopup, m_hMenuViewModes, 0, 0, 0xFFFF, 0);
                DeleteMenu(hmenuViewPopup, GetMenuItemCount(hmenuViewPopup) - 1, MF_BYPOSITION);
                DeleteMenu(hmenuViewPopup, GetMenuItemCount(hmenuViewPopup) - 1, MF_BYPOSITION);
                CheckViewMode(hmenuViewPopup);
                TrackPopupMenuEx(hmenuViewPopup, TPM_LEFTALIGN | TPM_TOPALIGN, params.rcExclude.left, params.rcExclude.bottom, m_hWndParent, &params);
                ::DestroyMenu(hmenuViewPopup);
            }

            // pvaOut is VT_I4 with value 0x403 (cmd id of the new mode maybe?)
            V_VT(pvaOut) = VT_I4;
            V_I4(pvaOut) = 0x403;
        }
    }

    if (IsEqualIID(*pguidCmdGroup, CGID_Explorer) &&
            (nCmdID == 0x29) &&
            (nCmdexecopt == 4) && pvaOut)
        return S_OK;

    if (IsEqualIID(*pguidCmdGroup, CGID_ShellDocView) &&
            (nCmdID == 9) &&
            (nCmdexecopt == 0))
        return 1;

    if (IsEqualIID(*pguidCmdGroup, CGID_DefView))
    {
        CComPtr<IStream> pStream;
        WCHAR SubKey[MAX_PATH];
        switch (nCmdID)
        {
            case DVCMDID_SET_DEFAULTFOLDER_SETTINGS:
                SHDeleteKey(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\ShellNoRoam\\Bags");
                if (SUCCEEDED(GetDefaultViewStream(STGM_WRITE, &pStream)))
                    SaveViewState(pStream);
                return S_OK;
            case DVCMDID_RESET_DEFAULTFOLDER_SETTINGS:
                PathCombineW(SubKey, REGSTR_PATH_EXPLORER, L"Streams\\Default");
                SHDeleteKey(HKEY_CURRENT_USER, SubKey);
                SHDeleteKey(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\ShellNoRoam\\Bags");
                m_FolderSettings.fFlags |= FWF_NOBROWSERVIEWSTATE; // Don't let this folder save itself
                return S_OK;
        }
    }

    return OLECMDERR_E_UNKNOWNGROUP;
}

/**********************************************************
 * ISVDropTarget implementation
 */

/******************************************************************************
 * drag_notify_subitem [Internal]
 *
 * Figure out the shellfolder object, which is currently under the mouse cursor
 * and notify it via the IDropTarget interface.
 */

#define SCROLLAREAWIDTH 20

HRESULT CDefView::drag_notify_subitem(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    LONG lResult;
    HRESULT hr;
    RECT clientRect;

    /* The key state on drop doesn't have MK_LBUTTON or MK_RBUTTON because it
       reflects the key state after the user released the button, so we need
       to remember the last key state when the button was pressed */
    m_grfKeyState = grfKeyState;

    // Map from global to client coordinates and query the index of the
    // listview-item, which is currently under the mouse cursor.
    LVHITTESTINFO htinfo = {{pt.x, pt.y}, LVHT_ONITEM};
    ScreenToClient(&htinfo.pt);
    lResult = m_ListView.HitTest(&htinfo);

    /* Send WM_*SCROLL messages every 250 ms during drag-scrolling */
    ::GetClientRect(m_ListView, &clientRect);
    if (htinfo.pt.x == m_ptLastMousePos.x && htinfo.pt.y == m_ptLastMousePos.y &&
            (htinfo.pt.x < SCROLLAREAWIDTH || htinfo.pt.x > clientRect.right - SCROLLAREAWIDTH ||
             htinfo.pt.y < SCROLLAREAWIDTH || htinfo.pt.y > clientRect.bottom - SCROLLAREAWIDTH))
    {
        m_cScrollDelay = (m_cScrollDelay + 1) % 5; // DragOver is called every 50 ms
        if (m_cScrollDelay == 0)
        {
            /* Mouse did hover another 250 ms over the scroll-area */
            if (htinfo.pt.x < SCROLLAREAWIDTH)
                m_ListView.SendMessageW(WM_HSCROLL, SB_LINEUP, 0);

            if (htinfo.pt.x > clientRect.right - SCROLLAREAWIDTH)
                m_ListView.SendMessageW(WM_HSCROLL, SB_LINEDOWN, 0);

            if (htinfo.pt.y < SCROLLAREAWIDTH)
                m_ListView.SendMessageW(WM_VSCROLL, SB_LINEUP, 0);

            if (htinfo.pt.y > clientRect.bottom - SCROLLAREAWIDTH)
                m_ListView.SendMessageW(WM_VSCROLL, SB_LINEDOWN, 0);
        }
    }
    else
    {
        m_cScrollDelay = 0; // Reset, if cursor is not over the listview's scroll-area
    }

    m_ptLastMousePos = htinfo.pt;
    ::ClientToListView(m_ListView, &m_ptLastMousePos);

    /* We need to check if we drag the selection over itself */
    if (lResult != -1 && m_pSourceDataObject.p != NULL)
    {
        PCUITEMID_CHILD pidl = _PidlByItem(lResult);

        for (UINT i = 0; i < m_cidl; i++)
        {
            if (pidl == m_apidl[i])
            {
                /* The item that is being draged is hovering itself. */
                lResult = -1;
                break;
            }
        }
    }

    // If we are still over the previous sub-item, notify it via DragOver and return
    if (m_pCurDropTarget && lResult == m_iDragOverItem)
        return m_pCurDropTarget->DragOver(grfKeyState, pt, pdwEffect);

    // We've left the previous sub-item, notify it via DragLeave and release it
    if (m_pCurDropTarget)
    {
        PCUITEMID_CHILD pidl = _PidlByItem(m_iDragOverItem);
        if (pidl)
            SelectItem(pidl, 0);

        m_pCurDropTarget->DragLeave();
        m_pCurDropTarget.Release();
    }

    m_iDragOverItem = lResult;

    if (lResult == -1)
    {
        // We are not above one of the listview's subitems. Bind to the
        // parent folder's DropTarget interface.
        hr = m_pSFParent->CreateViewObject(NULL, IID_PPV_ARG(IDropTarget,&m_pCurDropTarget));
    }
    else
    {
        // Query the relative PIDL of the shellfolder object represented
        // by the currently dragged over listview-item ...
        PCUITEMID_CHILD pidl = _PidlByItem(lResult);

        // ... and bind m_pCurDropTarget to the IDropTarget interface of an UIObject of this object
        hr = m_pSFParent->GetUIObjectOf(m_ListView, 1, &pidl, IID_NULL_PPV_ARG(IDropTarget, &m_pCurDropTarget));
    }

    IUnknown_SetSite(m_pCurDropTarget, (IShellView *)this);

    // If anything failed, m_pCurDropTarget should be NULL now, which ought to be a save state
    if (FAILED(hr))
    {
        *pdwEffect = DROPEFFECT_NONE;
        return hr;
    }

    if (m_iDragOverItem != -1)
    {
        SelectItem(m_iDragOverItem, SVSI_SELECT);
    }

    // Notify the item just entered via DragEnter
    return m_pCurDropTarget->DragEnter(m_pCurDataObject, grfKeyState, pt, pdwEffect);
}

HRESULT WINAPI CDefView::DragEnter(IDataObject *pDataObject, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    if (*pdwEffect == DROPEFFECT_NONE)
        return S_OK;

    /* Get a hold on the data object for later calls to DragEnter on the sub-folders */
    m_pCurDataObject = pDataObject;

    HRESULT hr = drag_notify_subitem(grfKeyState, pt, pdwEffect);
    if (SUCCEEDED(hr))
    {
        POINT ptScreen = {pt.x, pt.y};
        if (!m_pDropTargetHelper)
            ShellObjectCreator<CDropTargetHelper>(IID_PPV_ARG(IDropTargetHelper, &m_pDropTargetHelper));
        if (m_pDropTargetHelper)
            m_pDropTargetHelper->DragEnter(m_hWnd, pDataObject, &ptScreen, *pdwEffect);
    }

    return hr;
}

HRESULT WINAPI CDefView::DragOver(DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    POINT ptScreen = {pt.x, pt.y};
    HRESULT hr = drag_notify_subitem(grfKeyState, pt, pdwEffect);
    if (m_pDropTargetHelper)
        m_pDropTargetHelper->DragOver(&ptScreen, *pdwEffect);
    return hr;
}

HRESULT WINAPI CDefView::DragLeave()
{
    if (m_pDropTargetHelper)
        m_pDropTargetHelper->DragLeave();

    if (m_pCurDropTarget)
    {
        m_pCurDropTarget->DragLeave();
        m_pCurDropTarget.Release();
    }

    if (m_pCurDataObject != NULL)
    {
        m_pCurDataObject.Release();
    }

    m_iDragOverItem = 0;

    return S_OK;
}

INT CDefView::_FindInsertableIndexFromPoint(POINT pt)
{
    RECT rcBound;
    INT i, nCount = m_ListView.GetItemCount();
    DWORD dwSpacing;
    INT dx, dy;
    BOOL bSmall = (ListView_GetView(m_ListView) != LV_VIEW_ICON);

    // FIXME: LVM_GETORIGIN is broken. See CORE-17266
    pt.x += m_ListView.GetScrollPos(SB_HORZ);
    pt.y += m_ListView.GetScrollPos(SB_VERT);

    if (m_ListView.GetStyle() & LVS_ALIGNLEFT)
    {
        // vertically
        for (i = 0; i < nCount; ++i)
        {
            dwSpacing = ListView_GetItemSpacing(m_ListView, bSmall);
            dx = LOWORD(dwSpacing);
            dy = HIWORD(dwSpacing);
            ListView_GetItemRect(m_ListView, i, &rcBound, LVIR_SELECTBOUNDS);
            rcBound.right = rcBound.left + dx;
            rcBound.bottom = rcBound.top + dy;
            if (pt.x < rcBound.right && pt.y < (rcBound.top + rcBound.bottom) / 2)
            {
                return i;
            }
        }
        for (i = nCount - 1; i >= 0; --i)
        {
            ListView_GetItemRect(m_ListView, i, &rcBound, LVIR_SELECTBOUNDS);
            if (rcBound.left < pt.x && rcBound.top < pt.y)
            {
                return i + 1;
            }
        }
    }
    else
    {
        // horizontally
        for (i = 0; i < nCount; ++i)
        {
            dwSpacing = ListView_GetItemSpacing(m_ListView, bSmall);
            dx = LOWORD(dwSpacing);
            dy = HIWORD(dwSpacing);
            ListView_GetItemRect(m_ListView, i, &rcBound, LVIR_SELECTBOUNDS);
            rcBound.right = rcBound.left + dx;
            rcBound.bottom = rcBound.top + dy;
            if (pt.y < rcBound.bottom && pt.x < rcBound.left)
            {
                return i;
            }
            if (pt.y < rcBound.bottom && pt.x < rcBound.right)
            {
                return i + 1;
            }
        }
        for (i = nCount - 1; i >= 0; --i)
        {
            ListView_GetItemRect(m_ListView, i, &rcBound, LVIR_SELECTBOUNDS);
            if (rcBound.left < pt.x && rcBound.top < pt.y)
            {
                return i + 1;
            }
        }
    }

    return nCount;
}

void CDefView::_HandleStatusBarResize(int nWidth)
{
    LRESULT lResult;

    if (!m_isFullStatusBar)
    {
        int nPartArray[] = {-1};
        m_pShellBrowser->SendControlMsg(FCW_STATUS, SB_SETPARTS, _countof(nPartArray), (LPARAM)nPartArray, &lResult);
        return;
    }

    int nFileSizePartLength = 125;
    const int nLocationPartLength = 150;
    const int nRightPartsLength = nFileSizePartLength + nLocationPartLength;
    int nObjectsPartLength = nWidth - nRightPartsLength;

    // If the window is small enough just divide each part into thirds
    // to match the behavior of Windows Server 2003
    if (nObjectsPartLength <= nLocationPartLength)
        nObjectsPartLength = nFileSizePartLength = nWidth / 3;

    int nPartArray[] = {nObjectsPartLength, nObjectsPartLength + nFileSizePartLength, -1};

    m_pShellBrowser->SendControlMsg(FCW_STATUS, SB_SETPARTS, _countof(nPartArray), (LPARAM)nPartArray, &lResult);
}

void CDefView::_ForceStatusBarResize()
{
    // Get the handle for the status bar
    HWND fStatusBar;
    m_pShellBrowser->GetControlWindow(FCW_STATUS, &fStatusBar);

    // Get the size of our status bar
    RECT statusBarSize;
    ::GetWindowRect(fStatusBar, &statusBarSize);

    // Resize the status bar
    _HandleStatusBarResize(statusBarSize.right - statusBarSize.left);
}

typedef CSimpleMap<LPARAM, INT> CLParamIndexMap;

static INT CALLBACK
SelectionMoveCompareFunc(LPARAM lParam1, LPARAM lParam2, LPARAM lParamSort)
{
    CLParamIndexMap *pmap = (CLParamIndexMap *)lParamSort;
    INT i1 = pmap->Lookup(lParam1), i2 = pmap->Lookup(lParam2);
    if (i1 < i2)
        return -1;
    if (i1 > i2)
        return 1;
    return 0;
}

void CDefView::_MoveSelectionOnAutoArrange(POINT pt)
{
    // get insertable index from position
    INT iPosition = _FindInsertableIndexFromPoint(pt);

    // create identity mapping of indexes
    CSimpleArray<INT> array;
    INT nCount = m_ListView.GetItemCount();
    for (INT i = 0; i < nCount; ++i)
    {
        array.Add(i);
    }

    // re-ordering mapping
    INT iItem = -1;
    while ((iItem = m_ListView.GetNextItem(iItem, LVNI_SELECTED)) >= 0)
    {
        INT iFrom = iItem, iTo = iPosition;
        if (iFrom < iTo)
            --iTo;
        if (iFrom >= nCount)
            iFrom = nCount - 1;
        if (iTo >= nCount)
            iTo = nCount - 1;

        // shift indexes by swapping (like a bucket relay)
        if (iFrom < iTo)
        {
            for (INT i = iFrom; i < iTo; ++i)
            {
                // swap array[i] and array[i + 1]
                INT tmp = array[i];
                array[i] = array[i + 1];
                array[i + 1] = tmp;
            }
        }
        else
        {
            for (INT i = iFrom; i > iTo; --i)
            {
                // swap array[i] and array[i - 1]
                INT tmp = array[i];
                array[i] = array[i - 1];
                array[i - 1] = tmp;
            }
        }
    }

    // create mapping (ListView's lParam to index) from array
    CLParamIndexMap map;
    for (INT i = 0; i < nCount; ++i)
    {
        LPARAM lParam = m_ListView.GetItemData(array[i]);
        map.Add(lParam, i);
    }

    // finally sort
    m_ListView.SortItems(SelectionMoveCompareFunc, &map);
}

HRESULT WINAPI CDefView::Drop(IDataObject* pDataObject, DWORD grfKeyState, POINTL pt, DWORD *pdwEffect)
{
    if (m_pDropTargetHelper)
    {
        POINT ptScreen = {pt.x, pt.y};
        m_pDropTargetHelper->Drop(pDataObject, &ptScreen, *pdwEffect);
    }

    if ((IsDropOnSource(NULL) == S_OK) &&
        (*pdwEffect & DROPEFFECT_MOVE) &&
        (m_grfKeyState & MK_LBUTTON))
    {
        if (m_pCurDropTarget)
        {
            m_pCurDropTarget->DragLeave();
            m_pCurDropTarget.Release();
        }

        POINT ptDrop = { pt.x, pt.y };
        ::ScreenToClient(m_ListView, &ptDrop);
        ::ClientToListView(m_ListView, &ptDrop);
        m_ptLastMousePos = ptDrop;

        m_ListView.SetRedraw(FALSE);
        if (m_ListView.GetStyle() & LVS_AUTOARRANGE)
        {
            _MoveSelectionOnAutoArrange(m_ptLastMousePos);
        }
        else
        {
            POINT ptItem;
            INT iItem = -1;
            while ((iItem = m_ListView.GetNextItem(iItem, LVNI_SELECTED)) >= 0)
            {
                if (m_ListView.GetItemPosition(iItem, &ptItem))
                {
                    ptItem.x += m_ptLastMousePos.x - m_ptFirstMousePos.x;
                    ptItem.y += m_ptLastMousePos.y - m_ptFirstMousePos.y;
                    if (IsDesktop())
                        MoveItemToFreeSlot(iItem, &ptItem);
                    else
                        m_ListView.SetItemPosition(iItem, &ptItem);
                    UpdateSavedItemPosition(iItem);
                }
            }
        }
        m_ListView.SetRedraw(TRUE);
    }
    else if (m_pCurDropTarget)
    {
        m_pCurDropTarget->Drop(pDataObject, grfKeyState, pt, pdwEffect);
        m_pCurDropTarget.Release();
    }

    m_pCurDataObject.Release();
    m_iDragOverItem = 0;
    return S_OK;
}

HRESULT WINAPI CDefView::QueryContinueDrag(BOOL fEscapePressed, DWORD grfKeyState)
{
    TRACE("(%p)\n", this);

    if (fEscapePressed)
        return DRAGDROP_S_CANCEL;
    else if (!(grfKeyState & MK_LBUTTON) && !(grfKeyState & MK_RBUTTON))
        return DRAGDROP_S_DROP;
    else
        return S_OK;
}

HRESULT WINAPI CDefView::GiveFeedback(DWORD dwEffect)
{
    TRACE("(%p)\n", this);

    return DRAGDROP_S_USEDEFAULTCURSORS;
}

HRESULT WINAPI CDefView::Draw(DWORD dwDrawAspect, LONG lindex, void *pvAspect, DVTARGETDEVICE *ptd, HDC hdcTargetDev, HDC hdcDraw, LPCRECTL lprcBounds, LPCRECTL lprcWBounds, BOOL (CALLBACK *pfnContinue)(ULONG_PTR dwContinue), ULONG_PTR dwContinue)
{
    FIXME("Stub: this=%p\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CDefView::GetColorSet(DWORD dwDrawAspect, LONG lindex, void *pvAspect, DVTARGETDEVICE *ptd, HDC hicTargetDevice, LOGPALETTE **ppColorSet)
{
    FIXME("Stub: this=%p\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CDefView::Freeze(DWORD dwDrawAspect, LONG lindex, void *pvAspect, DWORD *pdwFreeze)
{
    FIXME("Stub: this=%p\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CDefView::Unfreeze(DWORD dwFreeze)
{
    FIXME("Stub: this=%p\n", this);
    return E_NOTIMPL;
}

HRESULT WINAPI CDefView::SetAdvise(DWORD aspects, DWORD advf, IAdviseSink *pAdvSink)
{
    FIXME("partial stub: %p 0x%08x 0x%08x %p\n", this, aspects, advf, pAdvSink);

    // FIXME: we set the AdviseSink, but never use it to send any advice
    m_pAdvSink = pAdvSink;
    m_dwAspects = aspects;
    m_dwAdvf = advf;

    return S_OK;
}

HRESULT WINAPI CDefView::GetAdvise(DWORD *pAspects, DWORD *pAdvf, IAdviseSink **ppAdvSink)
{
    TRACE("this=%p pAspects=%p pAdvf=%p ppAdvSink=%p\n", this, pAspects, pAdvf, ppAdvSink);

    if (ppAdvSink)
    {
        *ppAdvSink = m_pAdvSink;
        m_pAdvSink.p->AddRef();
    }

    if (pAspects)
        *pAspects = m_dwAspects;

    if (pAdvf)
        *pAdvf = m_dwAdvf;

    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::SetFilter(IUnknown *punk)
{
    m_pFolderFilter.Release();
    if (punk)
    {
        HRESULT hr = punk->QueryInterface(IID_PPV_ARG(IFolderFilter, &m_pFolderFilter));
        if (FAILED(hr))
            return hr;
    }
    if (m_ListView)
        Refresh();
    return S_OK;
}

HRESULT STDMETHODCALLTYPE CDefView::QueryService(REFGUID guidService, REFIID riid, void **ppvObject)
{
    if (IsEqualIID(guidService, SID_SFolderView))
        return QueryInterface(riid, ppvObject);
    return m_pShellBrowser ? IUnknown_QueryService(m_pShellBrowser, guidService, riid, ppvObject) : E_NOINTERFACE;
}

HRESULT CDefView::_MergeToolbar()
{
    CComPtr<IExplorerToolbar> ptb;
    HRESULT hr = S_OK;

    hr = IUnknown_QueryService(m_pShellBrowser, IID_IExplorerToolbar, IID_PPV_ARG(IExplorerToolbar, &ptb));
    if (FAILED(hr))
        return hr;

    m_Category = CGID_DefViewFrame;

    hr = ptb->SetCommandTarget(static_cast<IOleCommandTarget*>(this), &m_Category, 0);
    if (FAILED(hr))
        return hr;

    if (hr == S_FALSE)
        return S_OK;

#if 0
    hr = ptb->AddButtons(&m_Category, buttonsCount, buttons);
    if (FAILED(hr))
        return hr;
#endif

    return S_OK;
}

HRESULT CDefView::_DoFolderViewCB(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    HRESULT hr = E_NOTIMPL;

    if (m_pShellFolderViewCB)
    {
        hr = m_pShellFolderViewCB->MessageSFVCB(uMsg, wParam, lParam);
    }

    return hr;
}

HRESULT CDefView::_DoNotifyCB(UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    CComPtr<IShellFolderViewCB> pCallback;

    if (!m_punkCreationCB || FAILED(m_punkCreationCB->QueryInterface(IID_PPV_ARG(IShellFolderViewCB, &pCallback))))
        return _DoFolderViewCB(uMsg, wParam, lParam);

    return pCallback->MessageSFVCB(uMsg, wParam, lParam);
}

void CDefView::SetCreationCallback(IShellFolderViewCB *pCallback)
{
    m_punkCreationCB = pCallback;
    m_pViewSettings = NULL;
    /* TODO: the settings a callback gives through IFolderViewSettings are not applied */
    if (pCallback)
        pCallback->QueryInterface(IID_PPV_ARG(IFolderViewSettings, &m_pViewSettings));
}

HRESULT CDefView_CreateInstance(IShellFolder *pFolder, REFIID riid, LPVOID * ppvOut)
{
    return ShellObjectCreatorInit<CDefView>(pFolder, riid, ppvOut);
}

HRESULT WINAPI SHCreateShellFolderView(const SFV_CREATE *pcsfv, IShellView **ppsv)
{
    CComPtr<IShellView> psv;
    HRESULT hRes;

    if (!ppsv)
        return E_INVALIDARG;

    *ppsv = NULL;

    if (!pcsfv || pcsfv->cbSize != sizeof(*pcsfv))
        return E_INVALIDARG;

    TRACE("sf=%p outer=%p callback=%p\n",
      pcsfv->pshf, pcsfv->psvOuter, pcsfv->psfvcb);

    hRes = CDefView_CreateInstance(pcsfv->pshf, IID_PPV_ARG(IShellView, &psv));
    if (FAILED(hRes))
        return hRes;

    if (pcsfv->psfvcb)
    {
        CComPtr<IShellFolderView> sfv;
        if (SUCCEEDED(psv->QueryInterface(IID_PPV_ARG(IShellFolderView, &sfv))))
        {
            sfv->SetCallback(pcsfv->psfvcb, NULL);
            static_cast<CDefView *>(psv.p)->SetCreationCallback(pcsfv->psfvcb);
        }
    }

    *ppsv = psv.Detach();
    return hRes;
}
