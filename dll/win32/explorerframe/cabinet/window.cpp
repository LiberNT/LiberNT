/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     File Explorer window: tabs, bands, panes and status
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "cabinet.h"
#include "reuse.h"
#include "../resource.h"
#include <commoncontrols.h>
#include <propvarutil.h>
#include <exdisp.h>
#include <shdispid.h>
#include <shldisp.h>
#include <wincodec.h>
#include <windowsx.h>
#include <limits.h>
#include <dwmapi.h>
#include <vssym32.h>
#include <libernt/dwmframe.h>
#include <shellframe.h>
#include <propsys.h>

#define IDC_CABINET_NAVBAR 103
#define IDC_CABINET_COMMANDS 107
#define IDC_CABINET_STATUS 108
#define IDC_CABINET_DETAILS 109
#define IDC_CABINET_DETAILSBAR 110
#define IDC_CABINET_VIEWBAR 111
#define IDC_CABINET_RIBBON 112
#define IDC_CABINET_REFRESH 113
#define IDC_PLACE(i) (0x600 + (i))
#define IDC_COMMAND(command) (0x400 + (int)(command))
#define IDC_SEPARATOR(index) (0x500 + (index))
#define WM_CABINET_STATUS (WM_APP + 1)
#define WM_CABINET_CHANGED (WM_APP + 2)
#define WM_CABINET_FOCUSVIEW (WM_APP + 3)
#define IDT_CABINET_STATUS 1
#define IDT_CABINET_SEARCH 2
#define IDT_CABINET_SELECTION 3
#define IDT_CABINET_SELECTION_SIZE 4
#define CABINET_SELECTION_IDLE_MS 200

HINSTANCE
CabinetModule()
{
    static HINSTANCE module;
    HMODULE handle = NULL;

    if (!module &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)CabinetModule, &handle))
        module = handle;
    return module;
}

#define g_hInstance CabinetModule()

static const CLSID CLSID_FindFolderShell = { 0xE17D4FC0, 0x5564, 0x11D1, { 0x83, 0xF2, 0x00, 0xA0, 0xC9, 0x0D, 0xC8, 0x49 } };

static void
FreeIdList(PIDLIST_ABSOLUTE *pidl)
{
    if (*pidl)
        ILFree(*pidl);
    *pidl = NULL;
}

static void
FreeViewState(CabinetViewState *state)
{
    FreeIdList(&state->Focus);
    state->Scroll = 0;
    state->HasScroll = FALSE;
}

static HWND
ViewListWindow(IShellView *view)
{
    HWND hwnd = NULL;

    if (FAILED(view->GetWindow(&hwnd)) || !hwnd)
        return NULL;
    return FindWindowExW(hwnd, NULL, WC_LISTVIEWW, NULL);
}

static int
ListScrollPixels(HWND list)
{
    SCROLLINFO info = { sizeof(info), SIF_POS };
    RECT item = { LVIR_BOUNDS };

    if (!GetScrollInfo(list, SB_VERT, &info))
        return 0;
    if (SendMessageW(list, LVM_GETVIEW, 0, 0) == LV_VIEW_DETAILS &&
        SendMessageW(list, LVM_GETITEMRECT, 0, (LPARAM)&item))
        return info.nPos * (item.bottom - item.top);
    return info.nPos;
}

static int
SystemIconIndex(PCIDLIST_ABSOLUTE pidl)
{
    SHFILEINFOW info;

    if (!pidl || !SHGetFileInfoW((LPCWSTR)pidl, 0, &info, sizeof(info), SHGFI_PIDL | SHGFI_SYSICONINDEX | SHGFI_SMALLICON))
        return -1;
    return info.iIcon;
}

static HICON
JumboIcon(PCIDLIST_ABSOLUTE pidl)
{
    static const int Lists[] = { SHIL_JUMBO, SHIL_EXTRALARGE, SHIL_LARGE };
    SHFILEINFOW info;
    HICON icon = NULL;

    if (!SHGetFileInfoW((LPCWSTR)pidl, 0, &info, sizeof(info), SHGFI_PIDL | SHGFI_SYSICONINDEX))
        return NULL;
    for (UINT i = 0; i < _countof(Lists) && !icon; i++)
    {
        IImageList *list = NULL;
        if (SUCCEEDED(SHGetImageList(Lists[i], IID_IImageList, (void **)&list)))
        {
            list->GetIcon(info.iIcon, ILD_TRANSPARENT, &icon);
            list->Release();
        }
    }
    return icon;
}

CCabinetWindow::CCabinetWindow() :
    m_hwnd(NULL),
    m_TabCount(0),
    m_ActiveTab(-1),
    m_TabBand(NULL),
    m_AddressBand(NULL),
    m_SearchBox(NULL),
    m_NavBar(NULL),
    m_AddressEdit(NULL),
    m_SearchEdit(NULL),
    m_CommandBar(NULL),
    m_DetailsBar(NULL),
    m_ViewBar(NULL),
    m_Status(NULL),
    m_SelectionMousePosition(),
    m_SelectionSizeView(NULL),
    m_SelectionSizeGeneration(0),
    m_SelectionSizeIndex(0),
    m_SelectionSizeCount(0),
    m_SelectionSizeVisited(0),
    m_SelectionSizeLimit(0),
    m_SelectionSize(0),
    m_SelectionSizeReady(FALSE),
    m_SelectionSizeHaveSize(FALSE),
    m_DetailsIcon(NULL),
    m_DetailsName(NULL),
    m_DetailsList(NULL),
    m_PreviewHost(NULL),
    m_PreviewText(NULL),
    m_PreviewImage(NULL),
    m_PreviewLabel(NULL),
    m_Font(NULL),
    m_TitleFont(NULL),
    m_DetailsType(NULL),
    m_Navigation(NULL),
    m_NavigationWindow(NULL),
    m_NavigationRootCount(0),
    m_PinnedCount(0),
    m_QuickAccess(TRUE),
    m_FocusSave(NULL),
    m_ViewWheelDelta(0),
    m_DetailsPane(FALSE),
    m_PreviewPane(FALSE),
    m_PreviewHandler(NULL),
    m_PreviewBitmap(NULL),
    m_PreviewPidl(NULL),
    m_DetailsIconHandle(NULL),
    m_DetailsBitmap(NULL),
    m_InHistoryNavigation(FALSE),
    m_FocusViewOnNavigate(FALSE),
    m_NavigationDepth(0),
    m_ClosePending(FALSE),
    m_ChangeNotify(0),
    m_NavigationVisible(TRUE),
    m_SearchBrowser(NULL),
    m_SearchPathCount(0),
    m_SearchActive(FALSE)
{
    m_SearchQuery[0] = UNICODE_NULL;
    m_ReadyEvent[0] = UNICODE_NULL;
    ZeroMemory(m_Images, sizeof(m_Images));
    ZeroMemory(m_NavigationRoots, sizeof(m_NavigationRoots));
    ZeroMemory(m_Tabs, sizeof(m_Tabs));
    SetRectEmpty(&m_PanelRect);
    SetRectEmpty(&m_ViewRect);
    SetRectEmpty(&m_PaneRect);
}

CCabinetWindow::~CCabinetWindow()
{
    SignalReady();
    CancelSelectionSize();
    ClearPreview();
    if (m_DetailsIconHandle)
        DestroyIcon(m_DetailsIconHandle);
    if (m_DetailsBitmap)
        DeleteObject(m_DetailsBitmap);
    if (m_TitleFont)
        DeleteObject(m_TitleFont);
    for (UINT i = 0; i < CAB_PLACE_COUNT; ++i)
    {
        FreeIdList(&m_Places[i].Pidl);
        if (m_Places[i].Icon)
            DestroyIcon(m_Places[i].Icon);
    }
    for (UINT i = 0; i < m_NavigationRootCount; i++)
        m_NavigationRoots[i]->Release();
    for (UINT i = 0; i < _countof(m_Images); i++)
    {
        if (m_Images[i])
            ImageList_Destroy(m_Images[i]);
    }
    if (m_TabBand)
        m_TabBand->Release();
    if (m_AddressBand)
        m_AddressBand->Release();
    if (m_SearchBox)
        m_SearchBox->Release();
    if (m_Font)
        DeleteObject(m_Font);
}

int
CCabinetWindow::Scale(int value) const
{
    return MulDiv(value, m_hwnd ? GetDpiForWindow(m_hwnd) : GetDpiForSystem(), 96);
}

void
CCabinetWindow::LoadText(UINT id, LPWSTR buffer, int length)
{
    if (!LoadStringW(g_hInstance, id, buffer, length))
        buffer[0] = UNICODE_NULL;
}

static HWND
CreateToolbar(HWND parent, UINT id, HIMAGELIST images, HIMAGELIST disabled, const TBBUTTON *buttons, UINT count,
              int gap)
{
    HWND toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, NULL,
                                   WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TBSTYLE_FLAT | TBSTYLE_LIST |
                                   TBSTYLE_TOOLTIPS | TBSTYLE_TRANSPARENT | CCS_NODIVIDER | CCS_NOPARENTALIGN |
                                   CCS_NORESIZE | CCS_TOP,
                                   0, 0, 0, 0, parent, (HMENU)(UINT_PTR)id, g_hInstance, NULL);
    if (!toolbar)
        return NULL;
    SendMessageW(toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessageW(toolbar, TB_SETMAXTEXTROWS, 1, 0);
    SendMessageW(toolbar, TB_SETEXTENDEDSTYLE, 0,
                 TBSTYLE_EX_MIXEDBUTTONS | TBSTYLE_EX_DRAWDDARROWS | TBSTYLE_EX_HIDECLIPPEDBUTTONS |
                 TBSTYLE_EX_DOUBLEBUFFER);
    SendMessageW(toolbar, TB_SETIMAGELIST, 0, (LPARAM)images);
    if (disabled)
        SendMessageW(toolbar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)disabled);
    SendMessageW(toolbar, TB_SETLISTGAP, gap, 0);
    SendMessageW(toolbar, TB_ADDBUTTONSW, count, (LPARAM)buttons);
    SendMessageW(toolbar, TB_AUTOSIZE, 0, 0);
    return toolbar;
}

static SIZE
ToolbarSize(HWND toolbar)
{
    SIZE size = { 0, 0 };

    SendMessageW(toolbar, TB_GETMAXSIZE, 0, (LPARAM)&size);
    return size;
}

static BOOL CALLBACK
ForwardToChild(HWND child, LPARAM param)
{
    const MSG *message = (const MSG *)param;

    SendMessageW(child, message->message, message->wParam, message->lParam);
    return TRUE;
}

void
CCabinetWindow::RefreshGlyphs()
{
    static const LPCWSTR NavGlyphs[] =
    {
        L"arrow_left_16_regular", L"arrow_right_16_regular", L"arrow_up_16_regular", L"arrow_clockwise_16_regular"
    };
    static const LPCWSTR CommandGlyphs[] =
    {
        L"add_circle_20_regular", L"cut_20_regular", L"copy_20_regular", L"clipboard_paste_20_regular",
        L"rename_20_regular", L"delete_20_regular", L"arrow_sort_20_regular", L"list_20_regular",
        L"more_horizontal_20_regular", L"panel_right_20_regular", L"info_20_regular",
        L"document_20_regular", L"folder_20_regular", L"print_20_regular", L"checkmark_circle_20_regular"
    };
    static const LPCWSTR ViewGlyphs[] = { L"text_bullet_list_ltr_16_regular", L"grid_16_regular" };
    CabinetPalette palette;
    HIMAGELIST old[_countof(m_Images)];
    int glyph = Scale(16), command = Scale(CabinetAero(m_Style) ? 16 : m_Style == DesktopMetro ? 32 : 20);
    BOOL aero = CabinetAero(m_Style);

    CopyMemory(old, m_Images, sizeof(old));
    CabinetGetPalette(&palette, m_Style);
    m_Images[0] = CabinetGlyphImages(NavGlyphs, _countof(NavGlyphs), glyph, aero ? RGB(255,255,255) : palette.Glyph);
    m_Images[1] = CabinetGlyphImages(NavGlyphs, _countof(NavGlyphs), glyph, aero ? RGB(148,167,185) : palette.GlyphDisabled);
    m_Images[2] = CabinetGlyphImages(CommandGlyphs, _countof(CommandGlyphs), command,
                                     m_Style == DesktopVista ? RGB(255,255,255) : palette.Glyph);
    m_Images[3] = CabinetGlyphImages(CommandGlyphs, _countof(CommandGlyphs), command, palette.GlyphDisabled);
    m_Images[4] = CabinetGlyphImages(ViewGlyphs, _countof(ViewGlyphs), glyph, palette.Glyph);
    m_Images[5] = CabinetGlyphImages(NavGlyphs + 3, 1, glyph, aero ? RGB(20,88,154) : palette.Glyph);
    if (m_NavBar)
    {
        SendMessageW(m_RefreshBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[5]);
        SendMessageW(m_NavBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[0]);
        SendMessageW(m_NavBar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)m_Images[1]);
        SendMessageW(m_CommandBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[2]);
        SendMessageW(m_CommandBar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)m_Images[3]);
        SendMessageW(m_DetailsBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[2]);
        SendMessageW(m_DetailsBar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)m_Images[3]);
        SendMessageW(m_ViewBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[4]);
        ListView_SetBkColor(m_DetailsList, GetSysColor(COLOR_WINDOW));
        ListView_SetTextBkColor(m_DetailsList, GetSysColor(COLOR_WINDOW));
        ListView_SetTextColor(m_DetailsList, GetSysColor(COLOR_WINDOWTEXT));
        SetNavigationBackground(palette.Body);
        if (m_AddressBand)
            m_AddressBand->RefreshGlyphs();
        if (m_SearchBox)
            m_SearchBox->RefreshGlyphs();
        RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
    for (UINT i = 0; i < _countof(old); i++)
    {
        if (old[i])
            ImageList_Destroy(old[i]);
    }
}

static void
SizeLabels(HWND toolbar, int minimum, int padding)
{
    HDC dc = GetDC(toolbar);
    int count = (int)SendMessageW(toolbar, TB_BUTTONCOUNT, 0, 0);
    if (!dc)
        return;
    HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(toolbar, WM_GETFONT, 0, 0));
    for (int i = 0; i < count; ++i)
    {
        WCHAR text[128] = {};
        TBBUTTONINFOW info = { sizeof(info), TBIF_TEXT | TBIF_BYINDEX | TBIF_STYLE };
        SIZE extent = { 0, 0 };
        info.pszText = text;
        info.cchText = _countof(text);
        if (SendMessageW(toolbar, TB_GETBUTTONINFOW, i, (LPARAM)&info) < 0 ||
            !(info.fsStyle & BTNS_SHOWTEXT) || !GetTextExtentPoint32W(dc, text, lstrlenW(text), &extent))
            continue;
        info.dwMask = TBIF_SIZE | TBIF_BYINDEX;
        info.cx = (WORD)max((LONG)minimum, extent.cx + padding);
        SendMessageW(toolbar, TB_SETBUTTONINFOW, i, (LPARAM)&info);
    }
    SelectObject(dc, old);
    ReleaseDC(toolbar, dc);
}

void
CCabinetWindow::BuildCommandBar()
{
    WCHAR text[18][64];
    BOOL aero = CabinetAero(m_Style);
    BOOL modern = m_Style == DesktopDefault;
    int side = Scale(!modern ? 29 : 32);

    if (m_CommandBar)
    {
        DestroyWindow(m_CommandBar);
        m_CommandBar = NULL;
    }
    SendMessageW(m_NavBar, TB_HIDEBUTTON, IDC_COMMAND(CabinetCommand::Up), MAKELONG(aero, 0));
    SendMessageW(m_NavBar, TB_HIDEBUTTON, IDC_COMMAND(CabinetCommand::Refresh), MAKELONG(!modern, 0));
    SendMessageW(m_NavBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(side, side));
    SendMessageW(m_RefreshBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(24), Scale(22)));
    ShowWindow(m_RibbonBar, m_Style == DesktopMetro ? SW_SHOWNOACTIVATE : SW_HIDE);
    ShowWindow(m_ToggleRibbon, m_Style == DesktopMetro ? SW_SHOWNOACTIVATE : SW_HIDE);
    ShowWindow(m_RefreshBar, modern ? SW_HIDE : SW_SHOWNOACTIVATE);
    ShowWindow(m_DetailsBar, modern ? SW_SHOWNOACTIVATE : SW_HIDE);
    ShowWindow(m_ViewBar, aero ? SW_HIDE : SW_SHOWNOACTIVATE);
    ShowWindow(m_Status, aero ? SW_HIDE : SW_SHOWNOACTIVATE);

    LoadText(IDS_CAB_NEW, text[4], _countof(text[4]));
    LoadText(IDS_CAB_CUT, text[5], _countof(text[5]));
    LoadText(IDS_CAB_COPY, text[6], _countof(text[6]));
    LoadText(IDS_CAB_PASTE, text[7], _countof(text[7]));
    LoadText(IDS_CAB_RENAME, text[8], _countof(text[8]));
    LoadText(IDS_CAB_DELETE, text[9], _countof(text[9]));
    LoadText(IDS_CAB_SORT, text[10], _countof(text[10]));
    LoadText(IDS_CAB_VIEW, text[11], _countof(text[11]));
    LoadText(IDS_CAB_MORE, text[12], _countof(text[12]));
    if (!modern)
    {
        TBBUTTON buttons[16] = {};
        int count = 0, separators = 0;
        UINT caption = 0;
        auto group = [&](UINT label)
        {
            if (count)
            {
                TBBUTTON &entry = buttons[count++];
                entry.idCommand = IDC_SEPARATOR(separators++);
                entry.iBitmap = Scale(9);
                entry.fsStyle = BTNS_SEP;
            }
            caption = label;
        };
        auto button = [&](CabinetCommand id, int image, int label, BOOL dropdown = FALSE)
        {
            TBBUTTON &entry = buttons[count++];
            entry.idCommand = IDC_COMMAND(id);
            entry.iBitmap = image;
            entry.fsState = TBSTATE_ENABLED;
            entry.fsStyle = BTNS_AUTOSIZE | BTNS_SHOWTEXT | (dropdown ? BTNS_WHOLEDROPDOWN : BTNS_BUTTON);
            entry.iString = (INT_PTR)text[label];
            entry.dwData = caption;
        };

        if (aero)
        {
            LoadText(IDS_CAB_ORGANIZE, text[12], _countof(text[12]));
            button(CabinetCommand::More, m_Style == DesktopVista ? 2 : I_IMAGENONE, 12, TRUE);
            if (m_Style == DesktopVista)
            {
                LoadText(IDS_CAB_VIEWS, text[11], _countof(text[11]));
                button(CabinetCommand::View, 7, 11, TRUE);
            }
            else
            {
                LoadText(IDS_CAB_NEW_FOLDER, text[4], _countof(text[4]));
                button(CabinetCommand::NewFolder, I_IMAGENONE, 4);
                button(CabinetCommand::View, 7, 11, TRUE);
            }
        }
        else if (m_RibbonPage == CabinetCommand::ViewTab)
        {
            LoadText(IDS_CAB_SHOW_PREVIEW, text[13], _countof(text[13]));
            LoadText(IDS_CAB_SHOW_DETAILS, text[14], _countof(text[14]));
            group(IDS_CAB_SHOW);
            button(CabinetCommand::Preview, 9, 13);
            button(CabinetCommand::Details, 10, 14);
            group(IDS_CAB_VIEW);
            button(CabinetCommand::View, 7, 11, TRUE);
            button(CabinetCommand::Sort, 6, 10, TRUE);
        }
        else if (m_RibbonPage == CabinetCommand::Share)
        {
            LoadText(IDS_CAB_COPY_PATH, text[16], _countof(text[16]));
            LoadText(IDS_CAB_PROPERTIES, text[17], _countof(text[17]));
            LoadText(IDS_CAB_PRINT, text[15], _countof(text[15]));
            group(IDS_CAB_CLIPBOARD);
            button(CabinetCommand::Copy, 2, 6);
            button(CabinetCommand::CopyPath, 11, 16);
            group(IDS_CAB_SHARE);
            button(CabinetCommand::Print, 13, 15);
            button(CabinetCommand::Properties, 10, 17);
        }
        else
        {
            LoadText(IDS_CAB_NEW_FOLDER, text[13], _countof(text[13]));
            LoadText(IDS_CAB_SELECT_ALL, text[14], _countof(text[14]));
            LoadText(IDS_CAB_COPY_PATH, text[16], _countof(text[16]));
            LoadText(IDS_CAB_PROPERTIES, text[17], _countof(text[17]));
            group(IDS_CAB_CLIPBOARD);
            button(CabinetCommand::Paste, 3, 7);
            button(CabinetCommand::Copy, 2, 6);
            button(CabinetCommand::Cut, 1, 5);
            button(CabinetCommand::CopyPath, 11, 16);
            group(IDS_CAB_ORGANIZE);
            button(CabinetCommand::Delete, 5, 9);
            button(CabinetCommand::Rename, 4, 8);
            group(IDS_CAB_NEW);
            button(CabinetCommand::NewFolder, 12, 13);
            button(CabinetCommand::NewItem, 0, 4, TRUE);
            group(IDS_CAB_OPEN);
            button(CabinetCommand::Properties, 10, 17);
            group(IDS_CAB_SELECT);
            button(CabinetCommand::SelectAll, 14, 14);
        }
        m_CommandBar = CreateToolbar(m_hwnd, IDC_CABINET_COMMANDS, m_Images[2], m_Images[3], buttons,
                                     count, Scale(aero ? 5 : 6));
        SendMessageW(m_CommandBar, WM_SETFONT, (WPARAM)m_Font, FALSE);
        if (!aero)
        {
            SetWindowLongW(m_CommandBar, GWL_STYLE, GetWindowLongW(m_CommandBar, GWL_STYLE) & ~TBSTYLE_LIST);
            SendMessageW(m_CommandBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(60), Scale(64)));
            SizeLabels(m_CommandBar, Scale(52), Scale(16));
        }
        else
            SendMessageW(m_CommandBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(32), Scale(25)));
        SendMessageW(m_CommandBar, TB_AUTOSIZE, 0, 0);
        return;
    }
    {
        TBBUTTON buttons[] =
        {
            { 0, IDC_COMMAND(CabinetCommand::NewItem), TBSTATE_ENABLED,
              BTNS_WHOLEDROPDOWN | BTNS_SHOWTEXT | BTNS_AUTOSIZE, { 0 }, 0, (INT_PTR)text[4] },
            { I_IMAGENONE, IDC_SEPARATOR(0), 0, BTNS_BUTTON, { 0 }, 0, 0 },
            { 1, IDC_COMMAND(CabinetCommand::Cut), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[5] },
            { 2, IDC_COMMAND(CabinetCommand::Copy), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[6] },
            { 3, IDC_COMMAND(CabinetCommand::Paste), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[7] },
            { 4, IDC_COMMAND(CabinetCommand::Rename), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[8] },
            { 5, IDC_COMMAND(CabinetCommand::Delete), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[9] },
            { I_IMAGENONE, IDC_SEPARATOR(1), 0, BTNS_BUTTON, { 0 }, 0, 0 },
            { 6, IDC_COMMAND(CabinetCommand::Sort), TBSTATE_ENABLED,
              BTNS_WHOLEDROPDOWN | BTNS_SHOWTEXT | BTNS_AUTOSIZE, { 0 }, 0, (INT_PTR)text[10] },
            { 7, IDC_COMMAND(CabinetCommand::View), TBSTATE_ENABLED,
              BTNS_WHOLEDROPDOWN | BTNS_SHOWTEXT | BTNS_AUTOSIZE, { 0 }, 0, (INT_PTR)text[11] },
            { I_IMAGENONE, IDC_SEPARATOR(2), 0, BTNS_BUTTON, { 0 }, 0, 0 },
            { 8, IDC_COMMAND(CabinetCommand::More), TBSTATE_ENABLED, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[12] },
        };
        m_CommandBar = CreateToolbar(m_hwnd, IDC_CABINET_COMMANDS, m_Images[2], m_Images[3], buttons,
                                     _countof(buttons), Scale(10));
        for (int i = 0; i < 3; i++)
        {
            TBBUTTONINFOW info = { sizeof(info), TBIF_SIZE };
            info.cx = (WORD)Scale(9);
            SendMessageW(m_CommandBar, TB_SETBUTTONINFOW, IDC_SEPARATOR(i), (LPARAM)&info);
        }
        SendMessageW(m_CommandBar, TB_AUTOSIZE, 0, 0);
    }
}

void
CCabinetWindow::SelectRibbon(CabinetCommand page)
{
    if (m_Style != DesktopMetro)
        return;

    m_RibbonExpanded = !m_RibbonExpanded || m_RibbonPage != page;
    InvalidateRect(m_ToggleRibbon, NULL, FALSE);
    InvalidateRect(m_RibbonBar, NULL, TRUE);
    if (m_RibbonPage != page)
    {
        m_RibbonPage = page;
        BuildCommandBar();
        UpdateCommands();
    }
    OnSize();
}

void
CCabinetWindow::CreateBands()
{
    WCHAR text[16][64];

    RefreshGlyphs();

    m_TabBand = new CCabinetTabBand();
    m_TabBand->Create(m_hwnd, this, m_Font);

    LoadText(IDS_CAB_BACK, text[0], _countof(text[0]));
    LoadText(IDS_CAB_FORWARD, text[1], _countof(text[1]));
    LoadText(IDS_CAB_UP, text[2], _countof(text[2]));
    LoadText(IDS_CAB_REFRESH, text[3], _countof(text[3]));
    {
        TBBUTTON buttons[] =
        {
            { 0, IDC_COMMAND(CabinetCommand::Back), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[0] },
            { 1, IDC_COMMAND(CabinetCommand::Forward), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[1] },
            { 2, IDC_COMMAND(CabinetCommand::Up), 0, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[2] },
            { 3, IDC_COMMAND(CabinetCommand::Refresh), TBSTATE_ENABLED, BTNS_BUTTON, { 0 }, 0, (INT_PTR)text[3] },
        };
        m_NavBar = CreateToolbar(m_hwnd, IDC_CABINET_NAVBAR, m_Images[0], m_Images[1], buttons, _countof(buttons),
                                 Scale(12));
    }

    {
        TBBUTTON button = { 0, IDC_COMMAND(CabinetCommand::Refresh), TBSTATE_ENABLED, BTNS_BUTTON,
                            { 0 }, 0, (INT_PTR)text[3] };
        m_RefreshBar = CreateToolbar(m_hwnd, IDC_CABINET_REFRESH, m_Images[5], NULL, &button, 1, 0);
    }
    LoadText(IDS_CAB_FILE, text[0], _countof(text[0]));
    LoadText(IDS_CAB_HOME, text[1], _countof(text[1]));
    LoadText(IDS_CAB_SHARE, text[2], _countof(text[2]));
    LoadText(IDS_CAB_VIEW, text[3], _countof(text[3]));
    {
        TBBUTTON buttons[] =
        {
            { I_IMAGENONE, IDC_COMMAND(CabinetCommand::File), TBSTATE_ENABLED, BTNS_SHOWTEXT | BTNS_AUTOSIZE,
              { 0 }, 0, (INT_PTR)text[0] },
            { I_IMAGENONE, IDC_COMMAND(CabinetCommand::Home), TBSTATE_ENABLED, BTNS_SHOWTEXT | BTNS_AUTOSIZE,
              { 0 }, 0, (INT_PTR)text[1] },
            { I_IMAGENONE, IDC_COMMAND(CabinetCommand::Share), TBSTATE_ENABLED, BTNS_SHOWTEXT | BTNS_AUTOSIZE,
              { 0 }, 0, (INT_PTR)text[2] },
            { I_IMAGENONE, IDC_COMMAND(CabinetCommand::ViewTab), TBSTATE_ENABLED, BTNS_SHOWTEXT | BTNS_AUTOSIZE,
              { 0 }, 0, (INT_PTR)text[3] }
        };
        m_RibbonBar = CreateToolbar(m_hwnd, IDC_CABINET_RIBBON, NULL, NULL, buttons, _countof(buttons), 0);
        SendMessageW(m_RibbonBar, WM_SETFONT, (WPARAM)m_Font, FALSE);
        SendMessageW(m_RibbonBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(54), Scale(24)));
        SizeLabels(m_RibbonBar, Scale(56), Scale(20));
        LoadText(IDS_CAB_RIBBON, text[0], _countof(text[0]));
        m_ToggleRibbon = CreateWindowExW(0, WC_BUTTONW, text[0], WS_CHILD | WS_TABSTOP | BS_OWNERDRAW,
                                        0, 0, 0, 0, m_hwnd, (HMENU)(UINT_PTR)IDC_COMMAND(CabinetCommand::ToggleRibbon),
                                        g_hInstance, NULL);
    }

    m_AddressBand = new CCabinetAddressBand();
    m_AddressBand->SetStyle(m_Style);
    if (m_AddressBand->Create(m_hwnd, this, m_Font))
        m_AddressEdit = m_AddressBand->EditWindow();
    m_SearchBox = new CCabinetSearchBox();
    m_SearchBox->SetStyle(m_Style);
    if (m_SearchBox->Create(m_hwnd, m_Font))
        m_SearchEdit = m_SearchBox->EditWindow();

    LoadText(IDS_CAB_DETAILS, text[13], _countof(text[13]));
    LoadText(IDS_CAB_VIEW_DETAILS, text[14], _countof(text[14]));
    LoadText(IDS_CAB_VIEW_LARGE, text[15], _countof(text[15]));
    {
        TBBUTTON buttons[] =
        {
            { 9, IDC_COMMAND(CabinetCommand::Details), TBSTATE_ENABLED, BTNS_CHECK | BTNS_SHOWTEXT | BTNS_AUTOSIZE,
              { 0 }, 0, (INT_PTR)text[13] },
        };
        m_DetailsBar = CreateToolbar(m_hwnd, IDC_CABINET_DETAILSBAR, m_Images[2], m_Images[3], buttons,
                                     _countof(buttons), Scale(10));
    }

    m_Status = CreateWindowExW(0, STATUSCLASSNAMEW, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                               0, 0, 0, 0, m_hwnd, (HMENU)IDC_CABINET_STATUS, g_hInstance, NULL);
    SendMessageW(m_Status, WM_SETFONT, (WPARAM)m_Font, FALSE);
    {
        TBBUTTON buttons[] =
        {
            { 0, IDC_COMMAND(CabinetCommand::ViewDetails), TBSTATE_ENABLED, BTNS_CHECK, { 0 }, 0, (INT_PTR)text[14] },
            { 1, IDC_COMMAND(CabinetCommand::ViewLarge), TBSTATE_ENABLED, BTNS_CHECK, { 0 }, 0, (INT_PTR)text[15] },
        };
        m_ViewBar = CreateToolbar(m_hwnd, IDC_CABINET_VIEWBAR, m_Images[4], NULL, buttons, _countof(buttons),
                                  Scale(4));
    }

    m_DetailsIcon = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_OWNERDRAW,
                                    0, 0, 0, 0, m_hwnd, NULL, g_hInstance, NULL);
    BuildCommandBar();
    m_DetailsName = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_CENTER | SS_NOPREFIX | SS_ENDELLIPSIS,
                                    0, 0, 0, 0, m_hwnd, NULL, g_hInstance, NULL);
    m_DetailsType = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_CENTER | SS_NOPREFIX | SS_ENDELLIPSIS,
                                    0, 0, 0, 0, m_hwnd, NULL, g_hInstance, NULL);
    {
        LOGFONTW title;
        if (GetObjectW(m_Font, sizeof(title), &title))
        {
            title.lfHeight = title.lfHeight * 4 / 3;
            title.lfWeight = FW_SEMIBOLD;
            m_TitleFont = CreateFontIndirectW(&title);
        }
    }
    SendMessageW(m_DetailsType, WM_SETFONT, (WPARAM)m_Font, FALSE);
    m_DetailsList = CreateWindowExW(0, WC_LISTVIEWW, NULL,
                                    WS_CHILD | LVS_REPORT | LVS_NOCOLUMNHEADER | LVS_SINGLESEL | LVS_NOSORTHEADER,
                                    0, 0, 0, 0, m_hwnd, (HMENU)IDC_CABINET_DETAILS, g_hInstance, NULL);
    SendMessageW(m_DetailsName, WM_SETFONT, (WPARAM)(m_TitleFont ? m_TitleFont : m_Font), FALSE);
    SendMessageW(m_DetailsList, WM_SETFONT, (WPARAM)m_Font, FALSE);
    SetWindowTheme(m_DetailsList, L"Explorer", NULL);
    ListView_SetExtendedListViewStyle(m_DetailsList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(m_DetailsList, GetSysColor(COLOR_WINDOW));
    ListView_SetTextBkColor(m_DetailsList, GetSysColor(COLOR_WINDOW));
    ListView_SetTextColor(m_DetailsList, GetSysColor(COLOR_WINDOWTEXT));
    {
        LVCOLUMNW column = { LVCF_WIDTH };
        column.cx = Scale(110);
        ListView_InsertColumn(m_DetailsList, 0, &column);
        column.cx = Scale(190);
        ListView_InsertColumn(m_DetailsList, 1, &column);
    }
    m_PreviewHost = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0,
                                    m_hwnd, NULL, g_hInstance, NULL);
    m_PreviewText = CreateWindowExW(0, WC_EDITW, L"", WS_CHILD | WS_VSCROLL | ES_MULTILINE | ES_READONLY |
                                    ES_AUTOVSCROLL, 0, 0, 0, 0, m_hwnd, NULL, g_hInstance, NULL);
    m_PreviewImage = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_BITMAP | SS_CENTERIMAGE, 0, 0, 0, 0, m_hwnd,
                                     NULL, g_hInstance, NULL);
    m_PreviewLabel = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_CENTER | SS_CENTERIMAGE | SS_NOPREFIX, 0, 0,
                                     0, 0, m_hwnd, NULL, g_hInstance, NULL);
    SendMessageW(m_PreviewText, WM_SETFONT, (WPARAM)m_Font, FALSE);
    SendMessageW(m_PreviewLabel, WM_SETFONT, (WPARAM)m_Font, FALSE);
}

static void
InitializeUserFolders()
{
    static const KNOWNFOLDERID *Folders[] =
    {
        &FOLDERID_Desktop, &FOLDERID_Documents, &FOLDERID_Downloads, &FOLDERID_Favorites, &FOLDERID_Music,
        &FOLDERID_Pictures, &FOLDERID_Videos
    };
    static LONG initialized;

    if (InterlockedExchange(&initialized, TRUE))
        return;
    for (UINT i = 0; i < _countof(Folders); i++)
    {
        PWSTR path = NULL;
        if (SUCCEEDED(SHGetKnownFolderPath(*Folders[i], KF_FLAG_CREATE | KF_FLAG_INIT, NULL, &path)))
            CoTaskMemFree(path);
    }
}

void
CCabinetWindow::OnCreate()
{
    NONCLIENTMETRICSW metrics = { sizeof(metrics) };
    SHSTOCKICONINFO icon = { sizeof(icon) };

    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
        m_Font = CreateFontIndirectW(&metrics.lfMessageFont);
    if (SUCCEEDED(SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICON | SHGSI_SMALLICON, &icon)))
        SendMessageW(m_hwnd, WM_SETICON, ICON_SMALL, (LPARAM)icon.hIcon);
    if (SUCCEEDED(SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICON | SHGSI_LARGEICON, &icon)))
        SendMessageW(m_hwnd, WM_SETICON, ICON_BIG, (LPARAM)icon.hIcon);
    m_Style = ShellDesktopStyle();
    CreateBands();
    InitializeUserFolders();
    CreateNavigationPane();
    ExtendFrame();
    if (m_Style != DesktopDefault)
        SetWindowPos(m_hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    SendMessageW(m_hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_INITIALIZE, 0), 0);
}

void
CCabinetWindow::ExtendFrame()
{
    CabinetPalette palette;
    BOOL composed = ClientCaption();
    CABINET_BANDS bands = MeasureBands();
    MARGINS margins = { 0, 0, composed ? bands.TabHeight : 0, 0 };
    DWORD backdrop = composed ? DWMSBT_TABBEDWINDOW : m_Style == DesktopDefault ? DWMSBT_NONE : DWMSBT_AUTO;
    DWORD mask = WTNCA_NODRAWICON | WTNCA_NODRAWCAPTION | WTNCA_NOSYSMENU;
    BOOL dark;

    CabinetGetPalette(&palette, m_Style);
    dark = m_Style == DesktopDefault && GetRValue(palette.Band) < 128;
    SetWindowThemeNonClientAttributes(m_hwnd, mask, CabinetAero(m_Style) ? mask : 0);
    DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmExtendFrameIntoClientArea(m_hwnd, &margins);
    DwmSetWindowAttribute(m_hwnd, DWMWA_SYSTEMBACKDROP_TYPE, &backdrop, sizeof(backdrop));
    m_AddressGlass = CLR_INVALID;
    if (m_TabBand)
    {
        COLORREF background = palette.Frame == CLR_INVALID ? GetSysColor(COLOR_ACTIVECAPTION) : palette.Frame;
        m_TabBand->SetOpaque(CabinetTabBackground(m_Style, background),
                             m_Style == DesktopDefault ? CLR_INVALID : palette.Band);
    }
    if (CabinetAero(m_Style) && !bands.TabHeight && palette.Frame == CLR_INVALID && CabinetComposedFrame())
    {
        HTHEME window = OpenThemeData(NULL, L"Window");
        if (window)
        {
            COLORREF key;
            if (SUCCEEDED(GetThemeColor(window, WP_CAPTION, FS_ACTIVE, TMT_FILLCOLORHINT, &key)) &&
                SetPropW(m_hwnd, DWM_PROP_BACKDROP_NC_EXTEND, (HANDLE)(ULONG_PTR)(bands.AddressHeight + 1)))
                m_AddressGlass = key;
            CloseThemeData(window);
        }
    }
}

BOOL
CCabinetWindow::ClientCaption()
{
    return m_Style == DesktopDefault && CabinetComposedFrame();
}

int
CCabinetWindow::CaptionButtonsWidth()
{
    RECT bounds;

    if (!ClientCaption())
        return 0;
    if (SUCCEEDED(DwmGetWindowAttribute(m_hwnd, DWMWA_CAPTION_BUTTON_BOUNDS, &bounds, sizeof(bounds))) &&
        bounds.right > bounds.left)
        return bounds.right - bounds.left;
    return GetSystemMetricsForDpi(SM_CXSIZE, GetDpiForWindow(m_hwnd)) * 3;
}

void
CCabinetWindow::DrawFooter(HDC dc, const RECT &footer)
{
    BOOL vista = m_Style == DesktopVista;
    RECT area = footer;
    WCHAR name[MAX_PATH] = {}, type[MAX_PATH] = {};
    int saved = SaveDC(dc);
    int height = area.bottom - area.top;
    int side = min(Scale(vista ? 60 : 48), height - Scale(6));
    int row = min(Scale(20), height / 2);
    UINT flags = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
    HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);

    if (!saved)
        return;
    IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
    area.bottom = area.top + 1;
    SetDCBrushColor(dc, RGB(149, 172, 199));
    FillRect(dc, &area, brush);
    area.top++;
    area.bottom = footer.bottom;
    if (vista)
    {
        RECT pane = area;
        pane.right = pane.left + (area.right - area.left) / 2;
        CabinetGradient(dc, pane, RGB(246, 254, 255), RGB(235, 250, 253), TRUE);
        pane.left = pane.right;
        pane.right = area.right;
        CabinetGradient(dc, pane, RGB(235, 250, 253), RGB(188, 216, 239), TRUE);
        pane = area;
        pane.bottom = min(pane.bottom, pane.top + Scale(5));
        CabinetGradient(dc, pane, RGB(171, 198, 218), RGB(226, 242, 249));
    }
    else
        CabinetGradient(dc, area, RGB(237, 243, 251), RGB(242, 245, 251));
    if (side > 0 && m_DetailsIconHandle)
        DrawIconEx(dc, Scale(15), footer.top + (height - side) / 2, m_DetailsIconHandle,
                   side, side, 0, NULL, DI_NORMAL);
    GetWindowTextW(m_DetailsName, name, _countof(name));
    GetWindowTextW(m_DetailsType, type, _countof(type));
    if (!type[0] && m_Status && LOWORD(SendMessageW(m_Status, SB_GETTEXTLENGTHW, 0, 0)) < _countof(type))
        SendMessageW(m_Status, SB_GETTEXTW, 0, (LPARAM)type);
    SetBkMode(dc, TRANSPARENT);
    area.left = Scale(vista ? 82 : 79);
    if (!m_HasSelection)
    {
        area.top = footer.top + Scale(5);
        area.bottom = min(footer.bottom, area.top + row);
        SelectObject(dc, m_Font);
        SetTextColor(dc, RGB(0, 51, 102));
        DrawTextW(dc, type, -1, &area, flags);
        RestoreDC(dc, saved);
        return;
    }
    area.right = min(footer.right - Scale(8), max(Scale(285), (int)footer.right / 3));
    area.top = footer.top + height / 2 - row;
    area.bottom = area.top + row;
    SelectObject(dc, m_TitleFont ? m_TitleFont : m_Font);
    SetTextColor(dc, RGB(0, 51, 102));
    DrawTextW(dc, name, -1, &area, flags);
    OffsetRect(&area, 0, row);
    SelectObject(dc, m_Font);
    SetTextColor(dc, RGB(74, 85, 100));
    DrawTextW(dc, type, -1, &area, flags);
    int count = min(4, ListView_GetItemCount(m_DetailsList));
    int left = area.right + Scale(16);
    int width = footer.right - left - Scale(6);
    int columns = width > Scale(476) ? 2 : 1;
    for (int i = 0; i < count && i < columns * 2 && width > Scale(120); ++i)
    {
        WCHAR label[96] = {}, value[MAX_PATH] = {};
        SIZE size;
        ListView_GetItemText(m_DetailsList, i, 0, label, _countof(label));
        ListView_GetItemText(m_DetailsList, i, 1, value, _countof(value));
        StringCchCatW(label, _countof(label), L": ");
        area.left = left + (i / 2) * (width / columns);
        area.right = area.left + width / columns - Scale(6);
        area.top = footer.top + height / 2 - row + (i % 2) * row;
        area.bottom = area.top + row;
        SetTextColor(dc, RGB(82, 102, 127));
        DrawTextW(dc, label, -1, &area, flags);
        if (GetTextExtentPoint32W(dc, label, lstrlenW(label), &size) && area.left + size.cx < area.right)
        {
            area.left += size.cx;
            SetTextColor(dc, RGB(25, 45, 70));
            DrawTextW(dc, value, -1, &area, flags);
        }
    }
    RestoreDC(dc, saved);
}

void
CCabinetWindow::PaintRibbonLabels(HDC dc, const CABINET_BANDS &bands, int width)
{
    CABINET_RIBBON layout = CabinetMeasureRibbon(&bands, width, 0, GetDpiForWindow(m_hwnd));
    int count = (int)SendMessageW(m_CommandBar, TB_BUTTONCOUNT, 0, 0);
    int saved = SaveDC(dc);
    RECT span = { 0, layout.Legend, 0, bands.AddressTop - 1 };
    UINT group = 0;
    SelectObject(dc, m_Font);
    SetTextColor(dc, RGB(90, 90, 90));
    SetBkMode(dc, TRANSPARENT);
    SetDCBrushColor(dc, RGB(213, 216, 219));
    for (int i = 0; i <= count; ++i)
    {
        TBBUTTON item = {};
        RECT rect = {};
        if (i < count && SendMessageW(m_CommandBar, TB_GETBUTTON, i, (LPARAM)&item) &&
            !(item.fsState & TBSTATE_HIDDEN) && SendMessageW(m_CommandBar, TB_GETITEMRECT, i, (LPARAM)&rect))
        {
            OffsetRect(&rect, Scale(8), 0);
            if (rect.right > width - Scale(8))
                i = count;
            else if (item.dwData)
            {
                if (!group)
                    span.left = rect.left;
                span.right = rect.right;
                group = (UINT)item.dwData;
                continue;
            }
        }
        if (group)
        {
            WCHAR text[128];
            LoadText(group, text, _countof(text));
            DrawTextW(dc, text, -1, &span, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS | DT_SINGLELINE | DT_NOPREFIX);
            if (i < count)
            {
                RECT line = { (rect.left + rect.right) / 2, layout.Legend - Scale(2), 0, span.bottom - Scale(4) };
                line.right = line.left + 1;
                FillRect(dc, &line, (HBRUSH)GetStockObject(DC_BRUSH));
            }
            group = 0;
        }
    }
    RestoreDC(dc, saved);
}

void
CCabinetWindow::PaintBackground(HDC dc)
{
    CabinetPalette palette;
    RECT client, clip, hit;
    CABINET_BANDS bands = MeasureBands();
    BOOL modern = m_Style == DesktopDefault;
    BOOL aero = CabinetAero(m_Style);
    BOOL vista = m_Style == DesktopVista;
    HBRUSH brush = (HBRUSH)GetStockObject(DC_BRUSH);

    CabinetGetPalette(&palette, m_Style);
    GetClientRect(m_hwnd, &client);
    if (GetClipBox(dc, &clip) == ERROR)
        clip = client;
    COLORREF old = SetDCBrushColor(dc, palette.Body);
    FillRect(dc, &client, brush);
    if (bands.TabHeight)
    {
        RECT tabs = { 0, 0, client.right, bands.TabHeight };
        SetDCBrushColor(dc, ClientCaption() ? RGB(0, 0, 0) :
                        (palette.Frame != CLR_INVALID ? palette.Frame :
                         GetSysColor(modern ? COLOR_3DFACE : COLOR_ACTIVECAPTION)));
        FillRect(dc, &tabs, brush);
    }
    RECT address = { 0, bands.AddressTop, client.right, bands.AddressTop + bands.AddressHeight - 1 };
    if (IntersectRect(&hit, &address, &clip))
    {
        if (modern && IsAppThemed())
        {
            address.top = 0;
            int saved = SaveDC(dc);
            IntersectClipRect(dc, hit.left, hit.top, hit.right, hit.bottom);
            CabinetGradient(dc, address, palette.Band, palette.BandShade);
            RestoreDC(dc, saved);
        }
        else
        {
            SetDCBrushColor(dc, CabinetAddressColor(m_Style, IsZoomed(m_hwnd), m_AddressGlass, palette.Band));
            FillRect(dc, &address, brush);
        }
    }
    RECT line = { 0, address.bottom, client.right, address.bottom + 1 };
    SetDCBrushColor(dc, palette.BandBottom);
    FillRect(dc, &line, brush);
    if (bands.CommandHeight)
    {
        RECT row = { 0, bands.CommandTop, client.right, bands.CommandTop + bands.CommandHeight - 1 };
        if (aero)
        {
            RECT upper = row, lower = row;
            upper.bottom = lower.top = row.top + bands.CommandHeight / 2;
            if (vista)
            {
                RECT edge = row;
                edge.bottom = edge.top + 1;
                SetDCBrushColor(dc, RGB(25, 68, 80));
                FillRect(dc, &edge, brush);
                OffsetRect(&edge, 0, 1);
                SetDCBrushColor(dc, RGB(183, 211, 217));
                FillRect(dc, &edge, brush);
                upper.top += 2;
                CabinetGradient(dc, upper, RGB(137, 183, 193), RGB(69, 141, 156));
                --lower.bottom;
                CabinetGradient(dc, lower, RGB(22, 102, 119), RGB(86, 164, 174));
                edge.bottom = row.bottom;
                edge.top = edge.bottom - 1;
                SetDCBrushColor(dc, RGB(153, 202, 207));
                FillRect(dc, &edge, brush);
            }
            else
            {
                CabinetGradient(dc, upper, RGB(252, 253, 255), RGB(232, 241, 252));
                CabinetGradient(dc, lower, RGB(220, 232, 248), RGB(229, 239, 251));
            }
        }
        else
        {
            SetDCBrushColor(dc, palette.Command);
            FillRect(dc, &row, brush);
            if (m_Style == DesktopMetro && IntersectRect(&hit, &row, &clip))
                PaintRibbonLabels(dc, bands, client.right);
        }
        line.top = row.bottom;
        line.bottom = line.top + 1;
        SetDCBrushColor(dc, palette.CommandBottom);
        FillRect(dc, &line, brush);
    }
    if (bands.RibbonHeight)
    {
        line.bottom = bands.CommandTop;
        line.top = line.bottom - 1;
        SetDCBrushColor(dc, palette.CommandBottom);
        FillRect(dc, &line, brush);
    }
    SetDCBrushColor(dc, old);
    if (aero && IntersectRect(&hit, &m_Footer, &clip))
        DrawFooter(dc, m_Footer);
    if (!modern && !IsRectEmpty(&m_PanelRect))
    {
        RECT edge = m_PanelRect;
        FillRect(dc, &m_PanelRect, GetSysColorBrush(COLOR_WINDOW));
        edge.right = edge.left + 1;
        SetDCBrushColor(dc, palette.PanelLine);
        FillRect(dc, &edge, brush);
        SetDCBrushColor(dc, old);
    }
    else if (IntersectRect(&hit, &m_PanelRect, &clip))
    {
        RECT outer = m_PanelRect;
        int radius = Scale(8), saved = SaveDC(dc);

        IntersectClipRect(dc, m_PanelRect.left, m_PanelRect.top, m_PanelRect.right, m_PanelRect.bottom);
        outer.right += radius;
        outer.bottom += radius;
        CabinetFillRound(dc, outer, radius, palette.PanelLine);
        InflateRect(&outer, -1, -1);
        CabinetFillRound(dc, outer, radius - 1, palette.Window);
        RestoreDC(dc, saved);
    }
    if (m_Status && IsWindowVisible(m_Status))
    {
        RECT status;
        GetWindowRect(m_Status, &status);
        MapWindowPoints(NULL, m_hwnd, (POINT *)&status, 2);
        if (IntersectRect(&hit, &status, &clip))
        {
            int saved = SaveDC(dc);
            OffsetWindowOrgEx(dc, -status.left, -status.top, NULL);
            IntersectClipRect(dc, 0, 0, status.right - status.left, status.bottom - status.top);
            SendMessageW(m_Status, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT | PRF_ERASEBKGND);
            RestoreDC(dc, saved);
        }
    }
    if ((m_DetailsPane || m_PreviewPane) && !IsRectEmpty(&m_PaneRect))
    {
        RECT line = { m_PaneRect.left, m_PaneRect.top, m_PaneRect.left + 1, m_PaneRect.bottom };
        HBRUSH brush = CreateSolidBrush(palette.BandLine);
        FillRect(dc, &line, brush);
        DeleteObject(brush);
    }
}

void
CCabinetWindow::FitCommandBar(int width)
{
    static const UINT Order[] =
    {
        IDC_COMMAND(CabinetCommand::View), IDC_COMMAND(CabinetCommand::Sort), IDC_SEPARATOR(2),
        IDC_COMMAND(CabinetCommand::Delete), IDC_COMMAND(CabinetCommand::Rename), IDC_COMMAND(CabinetCommand::Paste),
        IDC_COMMAND(CabinetCommand::Copy), IDC_COMMAND(CabinetCommand::Cut), IDC_SEPARATOR(1),
        IDC_COMMAND(CabinetCommand::NewItem), IDC_SEPARATOR(0)
    };

    SendMessageW(m_CommandBar, WM_SETREDRAW, FALSE, 0);
    for (UINT i = 0; i < _countof(Order); i++)
        SendMessageW(m_CommandBar, TB_HIDEBUTTON, Order[i], MAKELONG(FALSE, 0));
    for (UINT i = 0; i < _countof(Order); i++)
    {
        SIZE size = { 0, 0 };
        SendMessageW(m_CommandBar, TB_GETMAXSIZE, 0, (LPARAM)&size);
        if (size.cx <= width)
            break;
        SendMessageW(m_CommandBar, TB_HIDEBUTTON, Order[i], MAKELONG(TRUE, 0));
    }
    SendMessageW(m_CommandBar, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(m_CommandBar, NULL, TRUE);
}

void
CCabinetWindow::OnSize()
{
    RECT client, status;
    SIZE size;
    int top, bottom, left, right, pane, row, statusHeight;
    BOOL aero = CabinetAero(m_Style);
    BOOL modern = m_Style == DesktopDefault;
    CABINET_BANDS bands = MeasureBands();

    if (!m_TabBand || !m_TabBand->Window() || !m_AddressBand || !m_SearchBox || !m_Status)
        return;
    GetClientRect(m_hwnd, &client);
    ShowWindow(m_TabBand->Window(), bands.TabHeight ? SW_SHOWNOACTIVATE : SW_HIDE);
    if (bands.TabHeight)
    {
        MoveWindow(m_TabBand->Window(), 0, 0, max(0, (int)client.right - CaptionButtonsWidth() - Scale(8)),
                   bands.TabHeight, TRUE);
        m_TabBand->SetShadeBottom(bands.AddressTop + bands.AddressHeight - 1);
    }
    if (bands.RibbonHeight)
    {
        size = ToolbarSize(m_RibbonBar);
        CABINET_RIBBON layout = CabinetMeasureRibbon(&bands, client.right, size.cx, GetDpiForWindow(m_hwnd));
        MoveWindow(m_RibbonBar, 0, bands.TabHeight, layout.Tabs, bands.RibbonHeight, TRUE);
        MoveWindow(m_ToggleRibbon, client.right - layout.Toggle, bands.TabHeight, layout.Toggle,
                   bands.RibbonHeight - 1, TRUE);
    }
    size = ToolbarSize(m_NavBar);
    MoveWindow(m_NavBar, Scale(3), bands.AddressTop + (bands.AddressHeight - size.cy) / 2, size.cx, size.cy, TRUE);
    left = Scale(3) + size.cx + Scale(aero ? 11 : 6);
    CABINET_FIELDS fields = CabinetMeasureFields(m_Style, client.right, left, GetDpiForWindow(m_hwnd));
    row = bands.AddressTop + (bands.AddressHeight - bands.BoxHeight) / 2;
    if (m_SearchBox->Window())
    {
        MoveWindow(m_SearchBox->Window(), fields.SearchLeft, row, fields.SearchWidth, bands.BoxHeight, TRUE);
        ShowWindow(m_SearchBox->Window(), fields.SearchWidth ? SW_SHOWNOACTIVATE : SW_HIDE);
    }
    int refresh = modern ? 0 : min(fields.AddressWidth, Scale(25));
    if (m_AddressBand->Window())
        MoveWindow(m_AddressBand->Window(), left, row, fields.AddressWidth - refresh, bands.BoxHeight, TRUE);
    if (!modern)
        MoveWindow(m_RefreshBar, left + fields.AddressWidth - refresh, row, refresh, bands.BoxHeight, TRUE);
    right = max(0, (int)client.right - Scale(16));
    if (modern)
    {
        size = ToolbarSize(m_DetailsBar);
        row = bands.CommandTop + (bands.CommandHeight - 1 - (int)size.cy) / 2;
        MoveWindow(m_DetailsBar, client.right - Scale(8) - size.cx, row, size.cx, size.cy, TRUE);
        right = max(0, right - (int)size.cx - Scale(16));
    }
    if (bands.CommandHeight)
    {
        if (m_Style != DesktopMetro)
            FitCommandBar(right);
        size = ToolbarSize(m_CommandBar);
        row = bands.CommandTop + max(0, (bands.CommandHeight - 1 - (int)size.cy) / 2);
        if (m_Style == DesktopMetro)
            row = bands.CommandTop + Scale(5);
        MoveWindow(m_CommandBar, Scale(aero ? 4 : 8), row, right, min(size.cy, bands.CommandHeight - 1), TRUE);
    }
    ShowWindow(m_CommandBar, bands.CommandHeight ? SW_SHOWNOACTIVATE : SW_HIDE);

    SendMessageW(m_Status, WM_SIZE, 0, 0);
    GetWindowRect(m_Status, &status);
    statusHeight = (GetWindowLongW(m_Status, GWL_STYLE) & WS_VISIBLE) ? status.bottom - status.top : 0;
    if (aero)
        statusHeight = min(CabinetFooter(m_Style, GetDpiForWindow(m_hwnd)),
                           max(0, (int)client.bottom - bands.ViewTop) / 3);
    {
        /* The last pane ends past the window so the theme's pane separator is not drawn before the frame */
        int parts[2] = { Scale(180), (int)client.right + Scale(8) };
        SendMessageW(m_Status, SB_SETPARTS, _countof(parts), (LPARAM)parts);
    }
    size = ToolbarSize(m_ViewBar);
    SetWindowPos(m_ViewBar, HWND_TOP, client.right - Scale(8) - size.cx,
                 client.bottom - statusHeight + (statusHeight - size.cy) / 2, size.cx, size.cy, SWP_NOACTIVATE);
    top = bands.ViewTop;
    bottom = max(top, (int)client.bottom - statusHeight);
    SetRect(&m_Footer, 0, bottom, client.right, client.bottom);
    left = 0;
    if (m_NavigationWindow)
    {
        if (m_NavigationVisible)
            left = min(Scale(m_Style == DesktopVista ? 180 : modern ? 160 : 158), (int)client.right / 2);
        m_PlaceLayout = CabinetMeasurePlaces(m_Style, m_QuickAccess && left, m_FavoritesExpanded,
                                              m_FoldersExpanded, max(0, bottom - top), GetDpiForWindow(m_hwnd));
        PositionPlaces(left, top);
        bool show = left && m_PlaceLayout.TreeHeight;
        if (show)
        {
            MoveWindow(m_NavigationWindow, Scale(2), top + m_PlaceLayout.TreeTop,
                       max(0, left - Scale(modern ? 6 : 3)), m_PlaceLayout.TreeHeight, TRUE);
        }
        ShowWindow(m_NavigationWindow, show ? SW_SHOWNOACTIVATE : SW_HIDE);
    }
    SetRect(&m_PanelRect, left ? left : -Scale(8), top, client.right, bottom);
    if (left)
        left += modern ? Scale(4) : 1;
    if (modern)
        top += Scale(4);
    pane = m_DetailsPane || m_PreviewPane ? Scale(300) : 0;
    right = client.right - pane;
    SetRect(&m_ViewRect, left, top, max(left, right), max(top, bottom));
    SetRect(&m_PaneRect, max(left, right), top, client.right, bottom);
    PlaceBrowsers();
    PlacePanes();
    {
        RECT chrome = { 0, 0, client.right, bands.ViewTop };
        RECT footer = { 0, bottom, client.right, client.bottom };
        RedrawWindow(m_hwnd, &chrome, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        RedrawWindow(m_hwnd, &footer, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        RedrawWindow(m_hwnd, &m_PanelRect, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
        if (!IsRectEmpty(&m_PaneRect))
            RedrawWindow(m_hwnd, &m_PaneRect, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
    }
}

void
CCabinetWindow::PlacePanes()
{
    RECT rc = m_PaneRect;
    int margin = Scale(10), icon = Scale(160);
    BOOL details = m_DetailsPane && !IsRectEmpty(&rc), preview = m_PreviewPane && !IsRectEmpty(&rc);

    InflateRect(&rc, -margin, -margin);
    ShowWindow(m_DetailsIcon, details ? SW_SHOW : SW_HIDE);
    ShowWindow(m_DetailsName, details ? SW_SHOW : SW_HIDE);
    ShowWindow(m_DetailsType, details ? SW_SHOW : SW_HIDE);
    ShowWindow(m_DetailsList, details ? SW_SHOW : SW_HIDE);
    if (details)
    {
        RECT inner = rc;
        int width, y = rc.top + Scale(8);
        inner.left += Scale(4);
        width = inner.right - inner.left - GetSystemMetrics(SM_CXVSCROLL);
        ListView_SetColumnWidth(m_DetailsList, 0, width * 2 / 5);
        ListView_SetColumnWidth(m_DetailsList, 1, width - width * 2 / 5);
        MoveWindow(m_DetailsIcon, inner.left, y, inner.right - inner.left, icon, TRUE);
        y += icon + Scale(12);
        MoveWindow(m_DetailsName, inner.left, y, inner.right - inner.left, Scale(26), TRUE);
        y += Scale(26);
        MoveWindow(m_DetailsType, inner.left, y, inner.right - inner.left, Scale(20), TRUE);
        y += Scale(20) + Scale(16);
        MoveWindow(m_DetailsList, inner.left, y, inner.right - inner.left, max(0, (int)inner.bottom - y), TRUE);
    }
    if (!preview)
    {
        ShowWindow(m_PreviewHost, SW_HIDE);
        ShowWindow(m_PreviewText, SW_HIDE);
        ShowWindow(m_PreviewImage, SW_HIDE);
        ShowWindow(m_PreviewLabel, SW_HIDE);
        return;
    }
    MoveWindow(m_PreviewHost, m_PaneRect.left, m_PaneRect.top, m_PaneRect.right - m_PaneRect.left,
               m_PaneRect.bottom - m_PaneRect.top, TRUE);
    MoveWindow(m_PreviewText, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, TRUE);
    MoveWindow(m_PreviewImage, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, TRUE);
    MoveWindow(m_PreviewLabel, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, TRUE);
    if (m_PreviewHandler)
    {
        RECT client;
        GetClientRect(m_PreviewHost, &client);
        m_PreviewHandler->SetRect(&client);
    }
}

static BOOL
IsImageFile(PCWSTR path)
{
    PERCEIVED type = PERCEIVED_TYPE_UNSPECIFIED;
    PERCEIVEDFLAG flags = 0;
    PCWSTR extension = path ? PathFindExtensionW(path) : NULL;

    return extension && extension[0] && SUCCEEDED(AssocGetPerceivedType(extension, &type, &flags, NULL)) &&
           type == PERCEIVED_TYPE_IMAGE;
}

static HBITMAP
CreateImageBitmap(PCWSTR path, UINT maxWidth, UINT maxHeight, COLORREF back)
{
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapScaler *scaler = NULL;
    IWICFormatConverter *converter = NULL;
    UINT width = 0, height = 0;
    HBITMAP bitmap = NULL, result = NULL;

    if (!path || !maxWidth || !maxHeight ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARG(IWICImagingFactory, &factory))))
        return NULL;
    if (SUCCEEDED(factory->CreateDecoderFromFilename(path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                     &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&width, &height)) && width && height)
    {
        if (width > maxWidth)
        {
            height = max(1u, (UINT)((ULONGLONG)height * maxWidth / width));
            width = maxWidth;
        }
        if (height > maxHeight)
        {
            width = max(1u, (UINT)((ULONGLONG)width * maxHeight / height));
            height = maxHeight;
        }
        if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
            SUCCEEDED(scaler->Initialize(frame, width, height, WICBitmapInterpolationModeFant)) &&
            SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
            SUCCEEDED(converter->Initialize(scaler, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, NULL, 0,
                                            WICBitmapPaletteTypeCustom)))
        {
            BITMAPINFO info = { { sizeof(BITMAPINFOHEADER) } };
            BYTE *bits = NULL;
            info.bmiHeader.biWidth = (LONG)width;
            info.bmiHeader.biHeight = -(LONG)height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
            if (bitmap && SUCCEEDED(converter->CopyPixels(NULL, width * 4, width * height * 4, bits)))
            {
                for (UINT i = 0; i < width * height; i++)
                {
                    BYTE *pixel = bits + i * 4;
                    UINT inverse = 255 - pixel[3];
                    pixel[0] = (BYTE)(pixel[0] + GetBValue(back) * inverse / 255);
                    pixel[1] = (BYTE)(pixel[1] + GetGValue(back) * inverse / 255);
                    pixel[2] = (BYTE)(pixel[2] + GetRValue(back) * inverse / 255);
                    pixel[3] = 255;
                }
                result = bitmap;
                bitmap = NULL;
            }
        }
    }
    if (bitmap)
        DeleteObject(bitmap);
    if (converter)
        converter->Release();
    if (scaler)
        scaler->Release();
    if (frame)
        frame->Release();
    if (decoder)
        decoder->Release();
    factory->Release();
    return result;
}

static void
AddDetailsRow(HWND list, LPCWSTR label, LPCWSTR text)
{
    LVFINDINFOW find = { LVFI_STRING };
    LVITEMW row = { LVIF_TEXT };

    find.psz = label;
    if (!label || !label[0] || !text || !text[0] || ListView_FindItem(list, -1, &find) >= 0)
        return;
    row.iItem = ListView_GetItemCount(list);
    row.pszText = (LPWSTR)label;
    row.iItem = ListView_InsertItem(list, &row);
    ListView_SetItemText(list, row.iItem, 1, (LPWSTR)text);
}

static void
AddDetailsKeyRow(HWND list, REFPROPERTYKEY key, LPCWSTR text)
{
    IPropertyDescription *desc = NULL;
    PWSTR label = NULL;

    if (SUCCEEDED(PSGetPropertyDescription(key, IID_PPV_ARG(IPropertyDescription, &desc))) &&
        SUCCEEDED(desc->GetDisplayName(&label)))
        AddDetailsRow(list, label, text);
    CoTaskMemFree(label);
    if (desc)
        desc->Release();
}

static void
AddImageDetails(HWND list, PCWSTR path)
{
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICComponentInfo *component = NULL;
    IWICPixelFormatInfo *format = NULL;
    WICPixelFormatGUID pixelFormat;
    UINT width = 0, height = 0, bits = 0;
    double dpiX = 0.0, dpiY = 0.0;
    WCHAR text[64];

    if (!IsImageFile(path) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARG(IWICImagingFactory, &factory))))
        return;
    if (SUCCEEDED(factory->CreateDecoderFromFilename(path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                     &decoder)) &&
        SUCCEEDED(decoder->GetFrame(0, &frame)))
    {
        if (SUCCEEDED(frame->GetSize(&width, &height)) && width && height)
        {
            StringCchPrintfW(text, _countof(text), L"%u x %u", width, height);
            AddDetailsKeyRow(list, PKEY_Image_Dimensions, text);
        }
        if (SUCCEEDED(frame->GetPixelFormat(&pixelFormat)) &&
            SUCCEEDED(factory->CreateComponentInfo(pixelFormat, &component)) &&
            SUCCEEDED(component->QueryInterface(IID_PPV_ARG(IWICPixelFormatInfo, &format))) &&
            SUCCEEDED(format->GetBitsPerPixel(&bits)) && bits)
        {
            StringCchPrintfW(text, _countof(text), L"%u", bits);
            AddDetailsKeyRow(list, PKEY_Image_BitDepth, text);
        }
        if (SUCCEEDED(frame->GetResolution(&dpiX, &dpiY)) && dpiX > 0.0 && dpiY > 0.0)
        {
            StringCchPrintfW(text, _countof(text), L"%u dpi", (UINT)(dpiX + 0.5));
            AddDetailsKeyRow(list, PKEY_Image_HorizontalResolution, text);
            StringCchPrintfW(text, _countof(text), L"%u dpi", (UINT)(dpiY + 0.5));
            AddDetailsKeyRow(list, PKEY_Image_VerticalResolution, text);
        }
    }
    if (format)
        format->Release();
    if (component)
        component->Release();
    if (frame)
        frame->Release();
    if (decoder)
        decoder->Release();
    factory->Release();
}

static void
AddVersionDetails(HWND list, PCWSTR path)
{
    static const struct { LPCWSTR Name; const PROPERTYKEY *Key; } Strings[] =
    {
        { L"FileDescription", &PKEY_FileDescription },
        { L"FileVersion", &PKEY_FileVersion },
        { L"ProductName", &PKEY_Software_ProductName },
        { L"CompanyName", &PKEY_Company },
        { L"LegalCopyright", &PKEY_Copyright },
    };
    DWORD handle = 0, size;
    BYTE *data;
    struct { WORD Language; WORD CodePage; } *translation = NULL;
    UINT length = 0;

    if (!path || !(size = GetFileVersionInfoSizeW(path, &handle)))
        return;
    data = (BYTE *)HeapAlloc(GetProcessHeap(), 0, size);
    if (!data)
        return;
    if (GetFileVersionInfoW(path, 0, size, data) &&
        VerQueryValueW(data, L"\\VarFileInfo\\Translation", (void **)&translation, &length) &&
        length >= sizeof(*translation))
    {
        for (UINT i = 0; i < _countof(Strings); i++)
        {
            WCHAR query[96];
            PWSTR value = NULL;
            UINT valueLength = 0;

            StringCchPrintfW(query, _countof(query), L"\\StringFileInfo\\%04x%04x\\%s", translation->Language,
                             translation->CodePage, Strings[i].Name);
            if (VerQueryValueW(data, query, (void **)&value, &valueLength) && value && valueLength > 1)
                AddDetailsKeyRow(list, *Strings[i].Key, value);
        }
    }
    HeapFree(GetProcessHeap(), 0, data);
}

static void
AddDetailsProperty(HWND list, IShellItem2 *item, IPropertyDescription *desc)
{
    PROPERTYKEY key;
    PROPVARIANT value;
    PWSTR label = NULL, text = NULL;

    PropVariantInit(&value);
    if (SUCCEEDED(desc->GetPropertyKey(&key)) && SUCCEEDED(item->GetProperty(key, &value)) &&
        value.vt != VT_EMPTY && SUCCEEDED(desc->FormatForDisplay(value, PDFF_DEFAULT, &text)) &&
        SUCCEEDED(desc->GetDisplayName(&label)))
        AddDetailsRow(list, label, text);
    CoTaskMemFree(label);
    CoTaskMemFree(text);
    PropVariantClear(&value);
}

static PWSTR
DetailsPropertyText(IShellItem2 *item, REFPROPERTYKEY key)
{
    IPropertyDescription *desc = NULL;
    PROPVARIANT value;
    PWSTR text = NULL;

    if (FAILED(PSGetPropertyDescription(key, IID_PPV_ARG(IPropertyDescription, &desc))))
        return NULL;
    PropVariantInit(&value);
    if (FAILED(item->GetProperty(key, &value)) || value.vt == VT_EMPTY ||
        FAILED(desc->FormatForDisplay(value, PDFF_DEFAULT, &text)))
        text = NULL;
    PropVariantClear(&value);
    desc->Release();
    return text;
}

static BOOL
GetSelectionItemSize(IShellItem *item, ULONGLONG *size)
{
    PWSTR path = NULL;
    WIN32_FILE_ATTRIBUTE_DATA data;
    IShellItem2 *item2 = NULL;
    BOOL found = FALSE;

    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
    {
        if (GetFileAttributesExW(path, GetFileExInfoStandard, &data) &&
            !(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        {
            *size = ((ULONGLONG)data.nFileSizeHigh << 32) | data.nFileSizeLow;
            found = TRUE;
        }
        CoTaskMemFree(path);
    }
    if (!found && SUCCEEDED(item->QueryInterface(IID_PPV_ARG(IShellItem2, &item2))))
    {
        found = SUCCEEDED(item2->GetUInt64(PKEY_Size, size));
        item2->Release();
    }
    return found;
}

void
CCabinetWindow::UpdateDetails()
{
    static const PROPERTYKEY *Fallback[] =
    {
        &PKEY_ItemTypeText, &PKEY_Size, &PKEY_DateModified, &PKEY_DateCreated, &PKEY_DateAccessed,
        &PKEY_FileAttributes, &PKEY_Capacity, &PKEY_FreeSpace, &PKEY_Volume_FileSystem,
        &PKEY_ItemFolderPathDisplay
    };
    CabinetTab *tab = ActiveTab();
    IShellView *view;
    IFolderView *folderView = NULL;
    IShellItem2 *item = NULL;
    IPropertyDescriptionList *list = NULL;
    PIDLIST_ABSOLUTE pidl = NULL;
    int selected = 0, total = 0;
    UINT count = 0;
    WCHAR name[MAX_PATH] = L"", subtitle[MAX_PATH] = L"", format[64];

    ListView_DeleteAllItems(m_DetailsList);
    if (m_DetailsIconHandle)
        DestroyIcon(m_DetailsIconHandle);
    m_DetailsIconHandle = NULL;
    if (m_DetailsBitmap)
        DeleteObject(m_DetailsBitmap);
    m_DetailsBitmap = NULL;
    BOOL footer = CabinetAero(m_Style);
    m_HasSelection = FALSE;
    if (footer)
    {
        SetWindowTextW(m_DetailsName, L"");
        SetWindowTextW(m_DetailsType, L"");
        InvalidateRect(m_hwnd, &m_Footer, TRUE);
    }
    if ((!m_DetailsPane && !footer) || !tab || !tab->Pidl)
        return;
    view = CurrentView();
    if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))))
    {
        folderView->ItemCount(SVGIO_SELECTION, &selected);
        folderView->ItemCount(SVGIO_ALLVIEW, &total);
    }
    m_HasSelection = selected != 0;
    if (selected > 1)
    {
        ULONGLONG size = m_SelectionSize;
        BOOL haveSize = m_SelectionSizeReady && m_SelectionSizeCount == selected && m_SelectionSizeHaveSize;

        LoadText(IDS_CAB_SELECTED, format, _countof(format));
        StringCchPrintfW(name, _countof(name), format, selected);
        m_DetailsIconHandle = JumboIcon(tab->Pidl);
        if (haveSize)
        {
            IPropertyDescription *desc = NULL;
            PWSTR label = NULL;
            WCHAR text[64];
            if (SUCCEEDED(PSGetPropertyDescription(PKEY_Size, IID_PPV_ARG(IPropertyDescription, &desc))) &&
                SUCCEEDED(desc->GetDisplayName(&label)) && StrFormatByteSizeW((LONGLONG)size, text, _countof(text)))
                AddDetailsRow(m_DetailsList, label, text);
            CoTaskMemFree(label);
            if (desc)
                desc->Release();
        }
    }
    else
    {
        if (selected == 1)
        {
            IShellItemArray *items = NULL;
            if (SUCCEEDED(folderView->Items(SVGIO_SELECTION, IID_PPV_ARG(IShellItemArray, &items))))
            {
                IShellItem *first = NULL;
                if (SUCCEEDED(items->GetItemAt(0, &first)))
                {
                    first->QueryInterface(IID_PPV_ARG(IShellItem2, &item));
                    first->Release();
                }
                items->Release();
            }
        }
        else if (total == 1)
            LoadText(IDS_CAB_ITEM, subtitle, _countof(subtitle));
        else
        {
            LoadText(IDS_CAB_ITEMS, format, _countof(format));
            StringCchPrintfW(subtitle, _countof(subtitle), format, total);
        }
        if (!item)
            SHCreateItemFromIDList(tab->Pidl, IID_PPV_ARG(IShellItem2, &item));
        if (item && SUCCEEDED(SHGetIDListFromObject(item, &pidl)))
        {
            PWSTR display = NULL;
            m_DetailsIconHandle = JumboIcon(pidl);
            if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &display)))
            {
                StringCchCopyW(name, _countof(name), display);
                CoTaskMemFree(display);
            }
            ILFree(pidl);
        }
        if (m_DetailsPane && item && selected == 1)
        {
            PWSTR path = NULL;
            IShellItemImageFactory *factory = NULL;
            RECT header;
            GetClientRect(m_DetailsIcon, &header);
            if (header.right > 0 && header.bottom > 0 &&
                SUCCEEDED(item->QueryInterface(IID_PPV_ARG(IShellItemImageFactory, &factory))))
            {
                SIZE size = { header.right, header.bottom };
                if (FAILED(factory->GetImage(size, SIIGBF_THUMBNAILONLY, &m_DetailsBitmap)))
                    m_DetailsBitmap = NULL;
                factory->Release();
            }
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            {
                AddImageDetails(m_DetailsList, path);
                AddVersionDetails(m_DetailsList, path);
                CoTaskMemFree(path);
            }
        }
        if (item && selected == 1)
        {
            PWSTR type = DetailsPropertyText(item, PKEY_ItemTypeText);
            if (type)
            {
                StringCchCopyW(subtitle, _countof(subtitle), type);
                CoTaskMemFree(type);
            }
        }
        if (m_DetailsPane && item && SUCCEEDED(item->GetPropertyDescriptionList(PKEY_PropList_PreviewDetails,
                                                                IID_PPV_ARG(IPropertyDescriptionList, &list))))
        {
            list->GetCount(&count);
            for (UINT i = 0; i < count; i++)
            {
                IPropertyDescription *desc = NULL;
                if (SUCCEEDED(list->GetAt(i, IID_PPV_ARG(IPropertyDescription, &desc))))
                {
                    AddDetailsProperty(m_DetailsList, item, desc);
                    desc->Release();
                }
            }
            list->Release();
        }
        UINT limit = m_DetailsPane ? _countof(Fallback) : selected == 1 ? 3 : 0;
        for (UINT i = m_DetailsPane ? 0 : 1; item && i < limit; i++)
        {
            IPropertyDescription *desc = NULL;
            if (SUCCEEDED(PSGetPropertyDescription(*Fallback[i], IID_PPV_ARG(IPropertyDescription, &desc))))
            {
                AddDetailsProperty(m_DetailsList, item, desc);
                desc->Release();
            }
        }
        if (item)
            item->Release();
    }
    if (folderView)
        folderView->Release();
    if (view)
        view->Release();
    SetWindowTextW(m_DetailsName, name);
    SetWindowTextW(m_DetailsType, subtitle);
    InvalidateRect(m_DetailsIcon, NULL, TRUE);
    if (footer)
        InvalidateRect(m_hwnd, &m_Footer, TRUE);
}

void
CCabinetWindow::SetPane(BOOL details, BOOL preview)
{
    m_DetailsPane = details;
    m_PreviewPane = preview;
    if (m_DetailsBar)
        SendMessageW(m_DetailsBar, TB_CHECKBUTTON, IDC_COMMAND(CabinetCommand::Details), MAKELONG(details, 0));
    OnSize();
    UpdateStatus();
    UpdateDetails();
    UpdatePreview();
}

void
CCabinetWindow::ClearPreview()
{
    if (m_PreviewHandler)
    {
        m_PreviewHandler->Unload();
        m_PreviewHandler->Release();
        m_PreviewHandler = NULL;
    }
    if (m_PreviewHost)
        ShowWindow(m_PreviewHost, SW_HIDE);
    if (m_PreviewText)
    {
        ShowWindow(m_PreviewText, SW_HIDE);
        SetWindowTextW(m_PreviewText, L"");
    }
    if (m_PreviewLabel)
        ShowWindow(m_PreviewLabel, SW_HIDE);
    SetPreviewBitmap(NULL);
    FreeIdList(&m_PreviewPidl);
}

void
CCabinetWindow::SetPreviewBitmap(HBITMAP bitmap)
{
    HBITMAP old;

    if (!m_PreviewImage)
        return;
    old = (HBITMAP)SendMessageW(m_PreviewImage, STM_SETIMAGE, IMAGE_BITMAP, (LPARAM)bitmap);
    if (old && old != bitmap)
        DeleteObject(old);
    if (m_PreviewBitmap && m_PreviewBitmap != bitmap && m_PreviewBitmap != old)
        DeleteObject(m_PreviewBitmap);
    m_PreviewBitmap = bitmap;
    ShowWindow(m_PreviewImage, bitmap && m_PreviewPane ? SW_SHOW : SW_HIDE);
}

void
CCabinetWindow::ShowPreviewMessage(UINT id)
{
    WCHAR text[96];

    LoadText(id, text, _countof(text));
    SetWindowTextW(m_PreviewLabel, text);
    ShowWindow(m_PreviewLabel, m_PreviewPane ? SW_SHOW : SW_HIDE);
}

BOOL
CCabinetWindow::ShowPreviewHandler(IShellItem *item, PCWSTR path)
{
    WCHAR text[64];
    DWORD length = _countof(text);
    CLSID clsid;
    IPreviewHandler *handler = NULL;
    IInitializeWithStream *withStream = NULL;
    IInitializeWithItem *withItem = NULL;
    IInitializeWithFile *withFile = NULL;
    HRESULT hr = E_NOINTERFACE;
    RECT client;
    PCWSTR extension = path ? PathFindExtensionW(path) : NULL;

    if (!extension || !extension[0] ||
        FAILED(AssocQueryStringW(ASSOCF_INIT_DEFAULTTOSTAR, ASSOCSTR_SHELLEXTENSION, extension,
                                 L"{8895b1c6-b41f-4c1c-a562-0d564250836f}", text, &length)) ||
        FAILED(CLSIDFromString(text, &clsid)) ||
        FAILED(CoCreateInstance(clsid, NULL, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER,
                                IID_PPV_ARG(IPreviewHandler, &handler))))
        return FALSE;
    if (SUCCEEDED(handler->QueryInterface(IID_PPV_ARG(IInitializeWithStream, &withStream))))
    {
        IStream *stream = NULL;
        hr = SHCreateStreamOnFileEx(path, STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, NULL, &stream);
        if (SUCCEEDED(hr))
        {
            hr = withStream->Initialize(stream, STGM_READ);
            stream->Release();
        }
        withStream->Release();
    }
    else if (SUCCEEDED(handler->QueryInterface(IID_PPV_ARG(IInitializeWithItem, &withItem))))
    {
        hr = withItem->Initialize(item, STGM_READ);
        withItem->Release();
    }
    else if (SUCCEEDED(handler->QueryInterface(IID_PPV_ARG(IInitializeWithFile, &withFile))))
    {
        hr = withFile->Initialize(path, STGM_READ);
        withFile->Release();
    }
    if (FAILED(hr))
    {
        handler->Release();
        return FALSE;
    }
    ShowWindow(m_PreviewHost, SW_SHOW);
    PlacePanes();
    GetClientRect(m_PreviewHost, &client);
    if (FAILED(handler->SetWindow(m_PreviewHost, &client)) || FAILED(handler->DoPreview()))
    {
        handler->Unload();
        handler->Release();
        ShowWindow(m_PreviewHost, SW_HIDE);
        return FALSE;
    }
    m_PreviewHandler = handler;
    return TRUE;
}

BOOL
CCabinetWindow::ShowPreviewThumbnail(IShellItem *item)
{
    IShellItemImageFactory *factory = NULL;
    SIZE size;
    HBITMAP bitmap = NULL;
    HRESULT hr;

    size.cx = max(m_PaneRect.right - m_PaneRect.left - Scale(20), Scale(64));
    size.cy = max(m_PaneRect.bottom - m_PaneRect.top - Scale(20), Scale(64));
    if (FAILED(item->QueryInterface(IID_PPV_ARG(IShellItemImageFactory, &factory))))
        return FALSE;
    hr = factory->GetImage(size, SIIGBF_THUMBNAILONLY | SIIGBF_BIGGERSIZEOK, &bitmap);
    factory->Release();
    if (FAILED(hr) || !bitmap)
        return FALSE;
    SetPreviewBitmap(bitmap);
    return TRUE;
}

BOOL
CCabinetWindow::ShowPreviewImage(PCWSTR path)
{
    HBITMAP bitmap;

    if (!IsImageFile(path))
        return FALSE;
    bitmap = CreateImageBitmap(path, (UINT)max(m_PaneRect.right - m_PaneRect.left - Scale(20), Scale(64)),
                               (UINT)max(m_PaneRect.bottom - m_PaneRect.top - Scale(20), Scale(64)),
                               GetSysColor(COLOR_WINDOW));
    if (!bitmap)
        return FALSE;
    SetPreviewBitmap(bitmap);
    return TRUE;
}

BOOL
CCabinetWindow::ShowPreviewText(PCWSTR path)
{
    PERCEIVED type = PERCEIVED_TYPE_UNSPECIFIED;
    PERCEIVEDFLAG flags = 0;
    HANDLE file;
    BYTE *data;
    DWORD read = 0;
    PWSTR text = NULL, lines;
    int count = 0, offset = 0, out = 0;
    UINT codePage = CP_UTF8;
    PCWSTR extension = path ? PathFindExtensionW(path) : NULL;

    if (!extension || !extension[0] || FAILED(AssocGetPerceivedType(extension, &type, &flags, NULL)) ||
        type != PERCEIVED_TYPE_TEXT)
        return FALSE;
    file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                       OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return FALSE;
    data = (BYTE *)HeapAlloc(GetProcessHeap(), 0, 65536);
    if (!data || !ReadFile(file, data, 65536, &read, NULL))
    {
        CloseHandle(file);
        if (data)
            HeapFree(GetProcessHeap(), 0, data);
        return FALSE;
    }
    CloseHandle(file);
    if (read >= 2 && data[0] == 0xFF && data[1] == 0xFE)
    {
        count = (int)(read - 2) / (int)sizeof(WCHAR);
        text = (PWSTR)HeapAlloc(GetProcessHeap(), 0, (count + 1) * sizeof(WCHAR));
        if (text)
        {
            CopyMemory(text, data + 2, count * sizeof(WCHAR));
            text[count] = UNICODE_NULL;
        }
    }
    else
    {
        if (read >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
            offset = 3;
        else if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (LPCCH)data, (int)read, NULL, 0))
            codePage = CP_ACP;
        count = MultiByteToWideChar(codePage, 0, (LPCCH)data + offset, (int)read - offset, NULL, 0);
        text = (PWSTR)HeapAlloc(GetProcessHeap(), 0, (count + 1) * sizeof(WCHAR));
        if (text)
        {
            MultiByteToWideChar(codePage, 0, (LPCCH)data + offset, (int)read - offset, text, count);
            text[count] = UNICODE_NULL;
        }
    }
    HeapFree(GetProcessHeap(), 0, data);
    if (!text)
        return FALSE;
    lines = (PWSTR)HeapAlloc(GetProcessHeap(), 0, (count * 2 + 1) * sizeof(WCHAR));
    if (!lines)
    {
        HeapFree(GetProcessHeap(), 0, text);
        return FALSE;
    }
    for (int i = 0; i < count && text[i]; i++)
    {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r'))
            lines[out++] = L'\r';
        lines[out++] = text[i];
    }
    lines[out] = UNICODE_NULL;
    HeapFree(GetProcessHeap(), 0, text);
    SetWindowTextW(m_PreviewText, lines);
    HeapFree(GetProcessHeap(), 0, lines);
    ShowWindow(m_PreviewText, SW_SHOW);
    return TRUE;
}

void
CCabinetWindow::UpdatePreview()
{
    IShellView *view = NULL;
    IFolderView *folderView = NULL;
    IShellItemArray *items = NULL;
    IShellItem *item = NULL;
    PIDLIST_ABSOLUTE pidl = NULL;
    DWORD count = 0;
    SFGAOF attributes = 0;
    PWSTR path = NULL;

    if (!m_PreviewPane)
    {
        ClearPreview();
        return;
    }
    view = CurrentView();
    if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))) &&
        SUCCEEDED(folderView->Items(SVGIO_SELECTION, IID_PPV_ARG(IShellItemArray, &items))))
    {
        items->GetCount(&count);
        if (count == 1)
            items->GetItemAt(0, &item);
    }
    if (items)
        items->Release();
    if (folderView)
        folderView->Release();
    if (view)
        view->Release();
    if (item && FAILED(SHGetIDListFromObject(item, &pidl)))
        pidl = NULL;
    if (pidl && m_PreviewPidl && ILIsEqual(pidl, m_PreviewPidl))
    {
        ILFree(pidl);
        item->Release();
        return;
    }
    ClearPreview();
    if (!item || !pidl)
    {
        ShowPreviewMessage(count ? IDS_CAB_PREVIEW_NONE : IDS_CAB_PREVIEW_SELECT);
        if (pidl)
            ILFree(pidl);
        if (item)
            item->Release();
        return;
    }
    m_PreviewPidl = pidl;
    item->GetAttributes(SFGAO_FOLDER | SFGAO_STREAM, &attributes);
    if ((attributes & SFGAO_FOLDER) && !(attributes & SFGAO_STREAM))
        ShowPreviewMessage(IDS_CAB_PREVIEW_NONE);
    else
    {
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            path = NULL;
        if (!ShowPreviewHandler(item, path) && !ShowPreviewThumbnail(item) && !ShowPreviewImage(path) &&
            !ShowPreviewText(path))
            ShowPreviewMessage(IDS_CAB_PREVIEW_NONE);
        if (path)
            CoTaskMemFree(path);
    }
    item->Release();
}

void
CCabinetWindow::SyncTabs()
{
    CabinetTabItem items[CABINET_MAX_TABS];

    if (!m_TabBand)
        return;
    for (int i = 0; i < m_TabCount; i++)
    {
        items[i].Title = m_Tabs[i].Title;
        items[i].IconIndex = m_Tabs[i].IconIndex;
    }
    m_TabBand->SetTabs(items, m_TabCount, m_ActiveTab);
    BOOL visible = (GetWindowLongW(m_TabBand->Window(), GWL_STYLE) & WS_VISIBLE) != 0;
    if (visible != (MeasureBands().TabHeight > 0) && m_TabCount)
    {
        ExtendFrame();
        OnSize();
    }
}

void
CCabinetWindow::MoveTab(int from, int to)
{
    CabinetTab moved;

    if (from == to || from < 0 || to < 0 || from >= m_TabCount || to >= m_TabCount)
        return;
    moved = m_Tabs[from];
    if (from < to)
        MoveMemory(&m_Tabs[from], &m_Tabs[from + 1], (to - from) * sizeof(m_Tabs[0]));
    else
        MoveMemory(&m_Tabs[to + 1], &m_Tabs[to], (from - to) * sizeof(m_Tabs[0]));
    m_Tabs[to] = moved;
    if (m_ActiveTab == from)
        m_ActiveTab = to;
    else if (from < m_ActiveTab && m_ActiveTab <= to)
        m_ActiveTab--;
    else if (to <= m_ActiveTab && m_ActiveTab < from)
        m_ActiveTab++;
    SyncTabs();
}

void
CCabinetWindow::FocusView()
{
    IShellView *view = CurrentView();

    if (view)
    {
        HWND window = NULL;
        view->UIActivate(SVUIA_ACTIVATE_FOCUS);
        if (SUCCEEDED(view->GetWindow(&window)) && window)
        {
            HWND focus = GetFocus();
            if (focus != window && !IsChild(window, focus))
                SetFocus(window);
        }
        view->Release();
    }
}

void
CCabinetWindow::RestoreFocus()
{
    if (m_FocusSave && IsWindow(m_FocusSave) && IsChild(m_hwnd, m_FocusSave) && IsWindowVisible(m_FocusSave))
        SetFocus(m_FocusSave);
    else
        FocusView();
}

void
CCabinetWindow::CycleFocus()
{
    HWND focus = GetFocus(), view = NULL;
    IShellView *shellView = CurrentView();

    if (shellView)
    {
        shellView->GetWindow(&view);
        shellView->Release();
    }
    if (focus == m_AddressEdit)
    {
        m_AddressBand->EndEdit();
        SetFocus(m_SearchEdit);
    }
    else if (focus == m_SearchEdit && m_NavigationVisible && m_NavigationWindow)
        SetFocus(FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) ?
                 FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : m_NavigationWindow);
    else if (view && (focus == m_SearchEdit || (m_NavigationWindow && (focus == m_NavigationWindow ||
                                                                       IsChild(m_NavigationWindow, focus)))))
        SetFocus(view);
    else
        EditAddress();
}

void
CCabinetWindow::FitToMonitor(BOOL saved, WINDOWPLACEMENT *placement)
{
    MONITORINFO info = { sizeof(info) };
    RECT initial;

    if (placement)
        initial = placement->rcNormalPosition;
    else if (!GetWindowRect(m_hwnd, &initial))
        return;

    HMONITOR monitor = MonitorFromRect(&initial, MONITOR_DEFAULTTONEAREST);
    if (!monitor || !GetMonitorInfoW(monitor, &info))
        return;
    if (placement)
        OffsetRect(&info.rcWork, info.rcMonitor.left - info.rcWork.left, info.rcMonitor.top - info.rcWork.top);
    RECT result = CabinetFitWindow(m_Style, &initial, &info.rcWork, GetDpiForWindow(m_hwnd), saved);
    if (placement)
        placement->rcNormalPosition = result;
    else if (!EqualRect(&initial, &result))
        SetWindowPos(m_hwnd, NULL, result.left, result.top, result.right - result.left, result.bottom - result.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
}

void
CCabinetWindow::SavePlacement()
{
    WINDOWPLACEMENT placement = { sizeof(placement) };
    WCHAR name[32];
    HKEY key;

    if (!GetWindowPlacement(m_hwnd, &placement))
        return;
    StringCchPrintfW(name, _countof(name), L"Placement%u", GetDpiForWindow(m_hwnd));
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", 0, NULL, 0, KEY_SET_VALUE, NULL, &key,
                        NULL) == ERROR_SUCCESS)
    {
        DWORD pane = m_PreviewPane ? 2 : m_DetailsPane ? 1 : 0;
        RegSetValueExW(key, name, 0, REG_BINARY, (const BYTE *)&placement, sizeof(placement));
        RegSetValueExW(key, L"Pane", 0, REG_DWORD, (const BYTE *)&pane, sizeof(pane));
        RegCloseKey(key);
    }
}

void
CCabinetWindow::RefreshAllViews()
{
    for (int i = 0; i < m_TabCount; i++)
    {
        IShellView *view = NULL;
        if (m_Tabs[i].Browser && SUCCEEDED(m_Tabs[i].Browser->GetCurrentView(IID_PPV_ARG(IShellView, &view))))
        {
            view->Refresh();
            view->Release();
        }
    }
}

void
CCabinetWindow::StartSearch()
{
    static const WCHAR FindFolder[] = L"shell:::{E17D4FC0-5564-11D1-83F2-00A0C90DC849}";
    CabinetTab *tab = ActiveTab();
    PIDLIST_ABSOLUTE find = NULL;
    WCHAR query[MAX_PATH], path[MAX_PATH];

    if (!tab || !tab->Pidl)
        return;
    GetWindowTextW(m_SearchEdit, query, _countof(query));
    StrTrimW(query, L" \t");
    if (!query[0])
        return;
    if (!m_SearchActive || tab->Browser != m_SearchBrowser)
    {
        m_SearchPathCount = 0;
        if (SHGetPathFromIDListW(tab->Pidl, path))
        {
            StringCchCopyW(m_SearchPaths[m_SearchPathCount++], MAX_PATH, path);
        }
        else
        {
            WCHAR drives[128];
            DWORD length = GetLogicalDriveStringsW(_countof(drives), drives);
            for (PWSTR drive = drives; length && *drive && m_SearchPathCount < 26; drive += lstrlenW(drive) + 1)
            {
                UINT type = GetDriveTypeW(drive);
                if (type == DRIVE_FIXED || type == DRIVE_REMOVABLE)
                    StringCchCopyW(m_SearchPaths[m_SearchPathCount++], MAX_PATH, drive);
            }
        }
    }
    if (!m_SearchPathCount)
        return;
    StringCchCopyW(m_SearchQuery, _countof(m_SearchQuery), query);
    m_SearchBrowser = tab->Browser;
    if (m_SearchActive)
    {
        RunPendingSearch(tab);
        return;
    }
    if (SUCCEEDED(SHParseDisplayName(FindFolder, NULL, &find, 0, NULL)))
    {
        Navigate(find);
        ILFree(find);
    }
}

void
CCabinetWindow::RunPendingSearch(CabinetTab *tab)
{
    IShellView *view = NULL;
    HWND window = NULL;
    PCWSTR paths[26];

    if (!m_SearchQuery[0] || !tab || tab->Browser != m_SearchBrowser)
        return;
    if (SUCCEEDED(tab->Browser->GetCurrentView(IID_PPV_ARG(IShellView, &view))))
    {
        if (SUCCEEDED(view->GetWindow(&window)) && window)
        {
            for (int i = 0; i < m_SearchPathCount; i++)
                paths[i] = m_SearchPaths[i];
            if (SUCCEEDED(ShellFind_StartSearch(window, paths, m_SearchPathCount, m_SearchQuery)))
            {
                m_SearchActive = TRUE;
                SetTimer(m_hwnd, IDT_CABINET_SEARCH, 500, NULL);
            }
        }
        view->Release();
    }
    m_SearchQuery[0] = UNICODE_NULL;
}

void
CCabinetWindow::ShowTabMenu(int index, POINT screen)
{
    HMENU popup = CreatePopupMenu();
    WCHAR text[64];
    UINT command;

    LoadText(IDS_CAB_OPEN_NEW_TAB, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 1, text);
    LoadText(IDS_CAB_OPEN_NEW_WINDOW, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 2, text);
    AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
    LoadText(IDS_CAB_CLOSE_TAB, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 3, text);
    LoadText(IDS_CAB_CLOSE_OTHER_TABS, text, _countof(text));
    AppendMenuW(popup, MF_STRING | (m_TabCount > 1 ? 0 : MF_GRAYED), 4, text);
    command = TrackPopupMenuEx(popup, TPM_RETURNCMD, screen.x, screen.y, m_hwnd, NULL);
    DestroyMenu(popup);
    switch (command)
    {
        case 1:
            if (m_Tabs[index].Pidl)
                AddTab(m_Tabs[index].Pidl, TRUE);
            break;
        case 2:
            if (m_Tabs[index].Pidl)
                Cabinet_OpenWindow(m_Tabs[index].Pidl, NULL, SW_SHOWNORMAL);
            break;
        case 3:
            CloseTab(index);
            break;
        case 4:
            for (int i = m_TabCount - 1; i >= 0; i--)
            {
                if (i != index)
                {
                    CloseTab(i);
                    if (i < index)
                        index--;
                }
            }
            ActivateTab(index);
            break;
    }
}

HRESULT
CCabinetWindow::Open(PCIDLIST_ABSOLUTE pidl, PCUITEMID_CHILD select, int showCmd, PCWSTR readyEvent)
{
    WNDCLASSEXW wc = { sizeof(wc) };
    WINDOWPLACEMENT placement = { sizeof(placement) };
    DWORD size = sizeof(placement);
    WCHAR name[32], title[64];

    if (!GetClassInfoExW(g_hInstance, CABINET_CLASS, &wc))
    {
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = WindowProc;
        wc.hInstance = g_hInstance;
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.lpszClassName = CABINET_CLASS;
        if (!RegisterClassExW(&wc))
            return HRESULT_FROM_WIN32(GetLastError());
    }
    LoadText(IDS_CAB_TITLE, title, _countof(title));
    if (!CreateWindowExW(WS_EX_WINDOWEDGE, CABINET_CLASS, title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                         CW_USEDEFAULT, CW_USEDEFAULT, Scale(1000), Scale(680), NULL, NULL, g_hInstance, this))
        return HRESULT_FROM_WIN32(GetLastError());
    StringCchPrintfW(name, _countof(name), L"Placement%u", GetDpiForWindow(m_hwnd));
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", name, RRF_RT_REG_BINARY, NULL,
                     &placement, &size) == ERROR_SUCCESS && size == sizeof(placement) &&
        placement.length == sizeof(placement))
    {
        if (showCmd == SW_SHOWNORMAL || showCmd == SW_SHOWDEFAULT || showCmd == SW_SHOW)
            placement.showCmd = placement.showCmd == SW_SHOWMAXIMIZED ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        else
            placement.showCmd = showCmd;
        placement.flags = 0;
        FitToMonitor(TRUE, &placement);
        SetWindowPlacement(m_hwnd, &placement);
    }
    else
    {
        FitToMonitor(FALSE);
        ShowWindow(m_hwnd, showCmd);
    }
    {
        DWORD pane = 0;
        size = sizeof(pane);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\LiberNT\\Explorer", L"Pane", RRF_RT_REG_DWORD, NULL, &pane,
                         &size) == ERROR_SUCCESS)
            SetPane(pane == 1, pane == 2);
    }
    if (readyEvent)
        StringCchCopyW(m_ReadyEvent, _countof(m_ReadyEvent), readyEvent);
    if (AddTab(pidl, TRUE) < 0)
    {
        DestroyWindow(m_hwnd);
        return E_FAIL;
    }
    CabinetTab *tab = ActiveTab();
    if (select && pidl && tab)
    {
        FreeViewState(&tab->PendingView);
        tab->PendingView.Focus = ILCombine(pidl, select);
        if (!tab->Enumerated || tab->NavigationPending)
            return S_OK;
        if (!RestoreViewState(tab))
            FreeViewState(&tab->PendingView);
    }
    SignalReady();
    return S_OK;
}

void
CCabinetWindow::SignalReady()
{
    HANDLE ready;

    if (!m_ReadyEvent[0])
        return;
    ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, m_ReadyEvent);
    m_ReadyEvent[0] = UNICODE_NULL;
    if (ready)
    {
        SetEvent(ready);
        CloseHandle(ready);
    }
}

HRESULT
Cabinet_GetDefaultFolder(PIDLIST_ABSOLUTE *pidl)
{
    *pidl = NULL;
    if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_ComputerFolder, 0, NULL, pidl)) && *pidl)
        return S_OK;
    return SHGetSpecialFolderLocation(NULL, CSIDL_DRIVES, pidl);
}

void
CCabinetWindow::WatchFolder()
{
    CabinetTab *tab = ActiveTab();
    SHChangeNotifyEntry entry;

    if (m_ChangeNotify)
        SHChangeNotifyDeregister(m_ChangeNotify);
    m_ChangeNotify = 0;
    if (!tab || !tab->Pidl)
        return;
    entry.pidl = tab->Pidl;
    entry.fRecursive = FALSE;
    m_ChangeNotify = SHChangeNotifyRegister(m_hwnd, SHCNRF_ShellLevel | SHCNRF_InterruptLevel,
                                            SHCNE_CREATE | SHCNE_DELETE | SHCNE_MKDIR | SHCNE_RMDIR |
                                            SHCNE_RENAMEITEM | SHCNE_RENAMEFOLDER | SHCNE_UPDATEDIR |
                                            SHCNE_UPDATEITEM, WM_CABINET_CHANGED, 1, &entry);
}

static BOOL
QuickAccessEnabled()
{
    DWORD hubMode = 0, size = sizeof(hubMode);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer", L"HubMode",
                     RRF_RT_REG_DWORD, NULL, &hubMode, &size) != ERROR_SUCCESS)
        return TRUE;
    return hubMode != 1;
}

LRESULT CALLBACK
CCabinetWindow::PlaceProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR index, DWORD_PTR data)
{
    CCabinetWindow *window = (CCabinetWindow *)data;
    if (msg == WM_MOUSEMOVE && window->m_HotPlace != (int)index)
    {
        TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, hwnd };
        TrackMouseEvent(&track);
        window->m_HotPlace = (int)index;
        InvalidateRect(hwnd, NULL, FALSE);
    }
    else if (msg == WM_MOUSELEAVE)
    {
        if (window->m_HotPlace == (int)index)
            window->m_HotPlace = -1;
        InvalidateRect(hwnd, NULL, FALSE);
    }
    else if (msg == WM_MBUTTONUP || (msg == WM_KEYDOWN && wParam == VK_RETURN))
    {
        window->SelectPlace((UINT)index, msg == WM_MBUTTONUP || GetKeyState(VK_CONTROL) < 0);
        return 0;
    }
    else if (msg == WM_KEYDOWN && (wParam == VK_UP || wParam == VK_DOWN))
    {
        int step = wParam == VK_UP ? -1 : 1;
        for (int i = (int)index + step; i >= 0 && i < CAB_PLACE_COUNT; i += step)
        {
            if (IsWindowVisible(window->m_Places[i].Button))
            {
                SetFocus(window->m_Places[i].Button);
                break;
            }
        }
        return 0;
    }
    else if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, PlaceProc, index);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void
CCabinetWindow::CreatePlaces()
{
    static const KNOWNFOLDERID *Vista[] = {
        NULL, &FOLDERID_Documents, &FOLDERID_Pictures, &FOLDERID_Music, NULL, NULL
    };
    static const KNOWNFOLDERID *Places[] = {
        &FOLDERID_Favorites, &FOLDERID_Desktop, &FOLDERID_Downloads, &FOLDERID_Recent, NULL, &FOLDERID_Libraries,
        &FOLDERID_Documents, &FOLDERID_Music, &FOLDERID_Pictures, &FOLDERID_Videos
    };
    C_ASSERT(_countof(Places) == CAB_PLACE_COUNT);

    BOOL vista = m_Style == DesktopVista;
    m_HotPlace = -1;
    for (UINT i = 0; i < CAB_PLACE_COUNT; ++i)
    {
        CabinetPlace &place = m_Places[i];
        if (place.Button)
            DestroyWindow(place.Button);
        FreeIdList(&place.Pidl);
        if (place.Icon)
            DestroyIcon(place.Icon);
        place = {};
        if (m_Style == DesktopDefault || !m_QuickAccess || (vista && i >= _countof(Vista)) ||
            (!vista && i == CAB_MORE))
            continue;

        WCHAR text[MAX_PATH] = {};
        const KNOWNFOLDERID *id = vista ? Vista[i] : Places[i];
        if (id && SUCCEEDED(SHGetKnownFolderIDList(*id, KF_FLAG_DEFAULT, NULL, &place.Pidl)))
        {
            SHFILEINFOW info = {};
            if (SHGetFileInfoW((PCWSTR)place.Pidl, 0, &info, sizeof(info),
                               SHGFI_PIDL | SHGFI_DISPLAYNAME | SHGFI_ICON | SHGFI_SMALLICON))
            {
                place.Icon = info.hIcon;
                StringCchCopyW(text, _countof(text), info.szDisplayName);
            }
        }
        if (i == CAB_FAVORITES)
            LoadText(vista ? IDS_CAB_FAVLINKS : IDS_CAB_FAVORITES, text, _countof(text));
        else if (i == CAB_FOLDERS)
            LoadText(vista ? IDS_CAB_FOLDERS : IDS_CAB_LIBRARIES, text, _countof(text));
        else if (i == CAB_MORE)
            LoadText(IDS_CAB_MORE, text, _countof(text));
        else if (!vista && i == CAB_THIRD && place.Pidl)
            LoadText(IDS_CAB_RECENT, text, _countof(text));
        if (!text[0])
            continue;
        if (!vista && !place.Icon)
            place.Icon = ShellFrame::CreateGlyphIcon(L"folder_20_regular", Scale(16), RGB(208, 146, 18));
        place.Button = CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_TABSTOP | BS_OWNERDRAW | BS_NOTIFY,
                                       0, 0, 0, 0, m_hwnd, (HMENU)(UINT_PTR)IDC_PLACE(i), g_hInstance, NULL);
        if (place.Button)
            SetWindowSubclass(place.Button, PlaceProc, i, (DWORD_PTR)this);
    }
}

void
CCabinetWindow::PositionPlaces(int width, int top)
{
    for (UINT i = 0; i < CAB_PLACE_COUNT; ++i)
    {
        HWND button = m_Places[i].Button;
        if (!button)
            continue;
        INT height = m_PlaceLayout.Height[i];
        SetWindowPos(button, NULL, 0, top + m_PlaceLayout.Top[i], max(0, width - 1), height,
                     SWP_NOZORDER | SWP_NOACTIVATE | (height ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
        if (height)
            InvalidateRect(button, NULL, FALSE);
    }
}

void
CCabinetWindow::PaintPlace(UINT index, const DRAWITEMSTRUCT *draw)
{
    BOOL header = index == CAB_FAVORITES || index == CAB_FOLDERS;
    BOOL vista = m_Style == DesktopVista;
    BOOL hot = m_HotPlace == (int)index || (draw->itemState & ODS_SELECTED);
    CabinetPlace &place = m_Places[index];
    CabinetTab *tab = ActiveTab();
    BOOL selected = !header && place.Pidl && tab && tab->Pidl && ILIsEqual(place.Pidl, tab->Pidl);
    WCHAR text[MAX_PATH];
    HDC dc = draw->hDC;
    RECT rect = draw->rcItem;
    int saved = SaveDC(dc);
    int middle = (rect.bottom - rect.top) / 2;
    int size = Scale(16);
    CabinetPalette palette;
    CabinetGetPalette(&palette, m_Style);
    SetDCBrushColor(dc, palette.Body);
    FillRect(dc, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
    if (hot || selected)
    {
        CabinetGradient(dc, rect, selected ? RGB(220, 236, 252) : RGB(244, 250, 255),
                        selected ? RGB(193, 221, 250) : RGB(226, 242, 255));
        SetDCBrushColor(dc, selected ? RGB(122, 182, 232) : RGB(187, 220, 247));
        FrameRect(dc, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
    }
    else if (vista && index == CAB_FOLDERS)
    {
        RECT line = { 0, 0, rect.right, 1 };
        SetDCBrushColor(dc, RGB(224, 228, 232));
        FillRect(dc, &line, (HBRUSH)GetStockObject(DC_BRUSH));
        OffsetRect(&line, 0, rect.bottom - 1);
        FillRect(dc, &line, (HBRUSH)GetStockObject(DC_BRUSH));
    }

    rect.left += Scale(vista ? (header ? 11 : 30) : (header ? 40 : 51));
    if (place.Icon && (!vista || !header))
        DrawIconEx(dc, rect.left - Scale(vista ? 24 : 20), middle - size / 2, place.Icon,
                   size, size, 0, NULL, DI_NORMAL);
    GetWindowTextW(draw->hwndItem, text, _countof(text));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, vista ? (index == CAB_FAVORITES && !hot ? RGB(110, 125, 141) : RGB(0, 51, 153)) :
                            GetSysColor(COLOR_WINDOWTEXT));
    SelectObject(dc, m_Font);
    if (index == CAB_MORE || (header && (hot || (vista && index == CAB_FOLDERS) || m_PlaceLayout.Compact)))
    {
        BOOL expanded = index == CAB_FAVORITES ? m_FavoritesExpanded : m_FoldersExpanded;
        int x = vista ? rect.right - Scale(18) : Scale(4);
        LPCWSTR glyph = L"chevron_right_12_regular";
        if (index == CAB_MORE)
        {
            SIZE extent;
            GetTextExtentPoint32W(dc, text, lstrlenW(text), &extent);
            x = min(rect.right - Scale(16), rect.left + extent.cx + Scale(3));
        }
        else if (vista)
            glyph = expanded ? L"chevron_down_12_regular" : L"chevron_up_12_regular";
        else if (expanded && !m_PlaceLayout.Compact)
            glyph = L"chevron_down_12_regular";
        HICON arrow = ShellFrame::CreateGlyphIcon(glyph, Scale(12), RGB(24, 58, 110));
        if (arrow)
        {
            DrawIconEx(dc, x, middle - Scale(6), arrow, Scale(12), Scale(12), 0, NULL, DI_NORMAL);
            DestroyIcon(arrow);
        }
        if (vista)
            rect.right = x;
    }
    DrawTextW(dc, text, -1, &rect, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (draw->itemState & ODS_FOCUS)
        DrawFocusRect(dc, &draw->rcItem);
    RestoreDC(dc, saved);
}

void
CCabinetWindow::SelectPlace(UINT index, BOOL newTab)
{
    BOOL vista = m_Style == DesktopVista;
    if (index >= CAB_PLACE_COUNT || !m_Places[index].Button)
        return;

    if (index == CAB_MORE || (m_PlaceLayout.Compact && (index == CAB_FAVORITES || (index == CAB_FOLDERS && !vista))))
    {
        static const KNOWNFOLDERID *Extra[] = {
            &FOLDERID_Desktop, &FOLDERID_Downloads, &FOLDERID_Recent, &FOLDERID_Videos, &FOLDERID_Favorites
        };
        HMENU menu = CreatePopupMenu();
        if (!menu)
            return;
        PIDLIST_ABSOLUTE extra[_countof(Extra)] = {};
        if (index != CAB_MORE)
        {
            UINT first = index == CAB_FOLDERS ? CAB_DOCUMENTS : CAB_FIRST;
            UINT last = index == CAB_FOLDERS ? CAB_VIDEOS : CAB_THIRD;
            for (UINT i = first; i <= last; ++i)
            {
                WCHAR text[MAX_PATH];
                if (m_Places[i].Pidl && GetWindowTextW(m_Places[i].Button, text, _countof(text)))
                    AppendMenuW(menu, MF_STRING, i, text);
            }
        }
        if (vista)
        {
            for (UINT i = 0; i < _countof(Extra); ++i)
            {
                PWSTR name = NULL;
                if (SUCCEEDED(SHGetKnownFolderIDList(*Extra[i], KF_FLAG_DEFAULT, NULL, &extra[i])) &&
                    SUCCEEDED(SHGetNameFromIDList(extra[i], SIGDN_NORMALDISPLAY, &name)))
                {
                    AppendMenuW(menu, MF_STRING, CAB_PLACE_COUNT + i, name);
                    CoTaskMemFree(name);
                }
            }
        }
        RECT anchor;
        GetWindowRect(m_Places[index].Button, &anchor);
        UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_RIGHTBUTTON,
                                      anchor.left, anchor.bottom, 0, m_hwnd, NULL);
        DestroyMenu(menu);
        PCIDLIST_ABSOLUTE pidl = command && command < CAB_PLACE_COUNT ? m_Places[command].Pidl :
                                command >= CAB_PLACE_COUNT && command < CAB_PLACE_COUNT + _countof(extra) ?
                                extra[command - CAB_PLACE_COUNT] : NULL;
        if (pidl)
        {
            if (newTab)
                AddTab(pidl, FALSE);
            else
                Navigate(pidl);
        }
        for (UINT i = 0; i < _countof(extra); ++i)
            FreeIdList(&extra[i]);
        return;
    }
    if (index == CAB_FAVORITES || index == CAB_FOLDERS)
    {
        BOOL &flag = index == CAB_FAVORITES ? m_FavoritesExpanded : m_FoldersExpanded;
        flag = !flag;
        OnSize();
        RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        return;
    }
    if (!m_Places[index].Pidl)
        return;
    if (newTab)
        AddTab(m_Places[index].Pidl, FALSE);
    else
        Navigate(m_Places[index].Pidl);
}

void
CCabinetWindow::LoadNavigationRoots()
{
    static const KNOWNFOLDERID *QuickAccess[] =
    {
        &FOLDERID_Desktop, &FOLDERID_Downloads, &FOLDERID_Documents, &FOLDERID_Pictures, &FOLDERID_Music,
        &FOLDERID_Videos
    };
    static const KNOWNFOLDERID *Locations[] = { &FOLDERID_ComputerFolder, &FOLDERID_NetworkFolder };

    C_ASSERT(_countof(QuickAccess) + _countof(Locations) <= _countof(m_NavigationRoots));
    m_QuickAccess = QuickAccessEnabled();
    CreatePlaces();
    if (m_Style == DesktopVista)
    {
        IShellItem *desktop;
        if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_Desktop, KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &desktop))))
        {
            if (SUCCEEDED(m_Navigation->AppendRoot(desktop, SHCONTF_FOLDERS, NSTCRS_EXPANDED, NULL)))
            {
                m_NavigationRoots[m_NavigationRootCount++] = desktop;
                return;
            }
            desktop->Release();
        }
    }
    for (UINT i = 0; m_QuickAccess && m_Style == DesktopDefault && i < _countof(QuickAccess); i++)
    {
        IShellItem *item;
        if (SUCCEEDED(SHGetKnownFolderItem(*QuickAccess[i], KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &item))))
        {
            if (SUCCEEDED(m_Navigation->AppendRoot(item, 0, NSTCRS_VISIBLE, NULL)))
                m_NavigationRoots[m_NavigationRootCount++] = item;
            else
                item->Release();
        }
    }
    m_PinnedCount = m_NavigationRootCount;
    for (UINT i = 0; i < _countof(Locations); i++)
    {
        IShellItem *item;
        if (SUCCEEDED(SHGetKnownFolderItem(*Locations[i], KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &item))))
        {
            if (SUCCEEDED(m_Navigation->AppendRoot(item, SHCONTF_FOLDERS, NSTCRS_VISIBLE, NULL)))
                m_NavigationRoots[m_NavigationRootCount++] = item;
            else
                item->Release();
        }
    }
}

void
CCabinetWindow::ReloadNavigationRoots(BOOL force)
{
    if (!m_Navigation || (!force && m_QuickAccess == QuickAccessEnabled()))
        return;
    m_Navigation->RemoveAllRoots();
    for (UINT i = 0; i < m_NavigationRootCount; i++)
        m_NavigationRoots[i]->Release();
    m_NavigationRootCount = 0;
    m_PinnedCount = 0;
    LoadNavigationRoots();
    SyncNavigationPane();
    OnSize();
}

void
CCabinetWindow::CreateNavigationPane()
{
    IUnknown *events = NULL;
    DWORD cookie = 0;
    IOleWindow *window = NULL;
    RECT rc = { 0, 0, 0, 0 };

    if (FAILED(CoCreateInstance(CLSID_NamespaceTreeControl, NULL, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARG(INameSpaceTreeControl, &m_Navigation))))
        return;
    if (FAILED(m_Navigation->Initialize(m_hwnd, &rc, NSTCS_HASEXPANDOS | NSTCS_ROOTHASEXPANDO |
                                        NSTCS_SINGLECLICKEXPAND | NSTCS_FULLROWSELECT |
                                        NSTCS_SHOWSELECTIONALWAYS | NSTCS_AUTOHSCROLL)))
    {
        m_Navigation->Release();
        m_Navigation = NULL;
        return;
    }
    m_Navigation->SetTheme(L"Explorer");
    LoadNavigationRoots();
    if (SUCCEEDED(CabinetNavigation_Create(this, &events)))
    {
        m_Navigation->TreeAdvise(events, &cookie);
        events->Release();
    }
    if (SUCCEEDED(m_Navigation->QueryInterface(IID_PPV_ARG(IOleWindow, &window))))
    {
        window->GetWindow(&m_NavigationWindow);
        window->Release();
    }
    if (m_NavigationWindow)
    {
        HWND tree = FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL);
        CabinetPalette palette;

        if (tree)
            TreeView_SetItemHeight(tree, Scale(m_Style == DesktopDefault ? 26 : 20));
        CabinetGetPalette(&palette, m_Style);
        SetNavigationBackground(palette.Body);
    }
}

void
CCabinetWindow::SetNavigationBackground(COLORREF color)
{
    HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;

    if (tree)
        TreeView_SetBkColor(tree, color);
}

int
CCabinetWindow::AddTab(PCIDLIST_ABSOLUTE pidl, BOOL activate)
{
    CabinetTab *tab;
    FOLDERSETTINGS settings = { (UINT)FVM_AUTO, FWF_NOWEBVIEW | FWF_AUTOARRANGE };
    IObjectWithSite *withSite = NULL;
    RECT rc = { 0, 0, 0, 0 };
    int index;

    if (m_TabCount >= CABINET_MAX_TABS)
        return -1;
    index = m_TabCount;
    tab = &m_Tabs[index];
    ZeroMemory(tab, sizeof(*tab));
    tab->IconIndex = -1;
    if (FAILED(CoCreateInstance(CLSID_ExplorerBrowser, NULL, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARG(IExplorerBrowser, &tab->Browser))))
        return -1;
    tab->Browser->SetOptions((EXPLORER_BROWSER_OPTIONS)(EBO_NOBORDER | EBO_NOTRAVELLOG));
    if (FAILED(CabinetSite_Create(this, tab->Browser, &tab->Site)) ||
        FAILED(tab->Browser->Initialize(m_hwnd, &rc, &settings)))
    {
        if (tab->Site)
            tab->Site->Release();
        tab->Browser->Release();
        ZeroMemory(tab, sizeof(*tab));
        return -1;
    }
    if (SUCCEEDED(tab->Browser->QueryInterface(IID_PPV_ARG(IObjectWithSite, &withSite))))
    {
        withSite->SetSite(tab->Site);
        withSite->Release();
    }
    {
        IExplorerBrowserEvents *events = NULL;
        if (SUCCEEDED(tab->Site->QueryInterface(IID_PPV_ARG(IExplorerBrowserEvents, &events))))
        {
            tab->Browser->Advise(events, &tab->EventsCookie);
            events->Release();
        }
    }
    tab->HistoryIndex = -1;
    m_TabCount++;
    if (activate || m_ActiveTab < 0)
        m_ActiveTab = index;
    SyncTabs();
    PlaceBrowsers();
    if (FAILED(BrowseTab(tab, pidl)))
    {
        CloseTab(index);
        return -1;
    }
    {
        IExplorerBrowser *browser = m_Tabs[index].Browser;

        RegisterTab(browser);
        for (int i = 0; i < m_TabCount; i++)
        {
            if (m_Tabs[i].Browser == browser)
                return i;
        }
    }
    return -1;
}

void
CCabinetWindow::CloseTab(int index)
{
    CabinetTab *tab;
    IWebBrowser2 *automation;
    IShellWindows *windows;
    LONG cookie;

    if (index < 0 || index >= m_TabCount)
        return;
    if (index == m_ActiveTab)
        CancelSelectionSize();
    tab = &m_Tabs[index];
    automation = tab->Automation;
    windows = tab->ShellWindows;
    cookie = tab->ShellWindowsCookie;
    tab->Automation = NULL;
    tab->ShellWindows = NULL;
    tab->ShellWindowsCookie = 0;
    if (tab->ViewEvents)
    {
        tab->ViewEvents->Unadvise(tab->ViewEventsCookie);
        tab->ViewEvents->Release();
        tab->ViewEvents = NULL;
    }
    if (tab->Browser)
    {
        IObjectWithSite *withSite;
        tab->Browser->Unadvise(tab->EventsCookie);
        if (SUCCEEDED(tab->Browser->QueryInterface(IID_PPV_ARG(IObjectWithSite, &withSite))))
        {
            withSite->SetSite(NULL);
            withSite->Release();
        }
        tab->Browser->Destroy();
        tab->Browser->Release();
    }
    if (tab->Site)
        tab->Site->Release();
    for (int i = 0; i < tab->HistoryCount; i++)
    {
        FreeIdList(&tab->History[i]);
        FreeViewState(&tab->HistoryView[i]);
    }
    FreeViewState(&tab->PendingView);
    FreeIdList(&tab->Pidl);
    MoveMemory(&m_Tabs[index], &m_Tabs[index + 1], (m_TabCount - index - 1) * sizeof(CabinetTab));
    m_TabCount--;
    ZeroMemory(&m_Tabs[m_TabCount], sizeof(CabinetTab));
    if (!m_TabCount)
    {
        m_ActiveTab = -1;
        DestroyWindow(m_hwnd);
    }
    else
    {
        if (m_ActiveTab >= m_TabCount || m_ActiveTab > index)
            m_ActiveTab--;
        if (m_ActiveTab < 0)
            m_ActiveTab = 0;
        SyncTabs();
        ActivateTab(m_ActiveTab);
    }
    if (automation || windows)
    {
        BeginShellCall();
        CabinetAutomation_Revoke(automation, windows, cookie);
        EndShellCall();
    }
}

void
CCabinetWindow::ActivateTab(int index)
{
    if (index < 0 || index >= m_TabCount)
        return;
    CancelSelectionSize();
    m_ViewWheelDelta = 0;
    m_ActiveTab = index;
    SyncTabs();
    PlaceBrowsers();
    UpdateTitle(ActiveTab());
    UpdateAddress();
    UpdateStatus();
    UpdateCommands();
    UpdateDetails();
    UpdatePreview();
    SyncNavigationPane();
    WatchFolder();
    if (GetActiveWindow() == m_hwnd)
        PostMessageW(m_hwnd, WM_CABINET_FOCUSVIEW, 0, 0);
    NotifyTabActivated(m_Tabs[index].Browser);
}

void
CCabinetWindow::PlaceBrowsers()
{
    RECT empty = { 0, 0, 0, 0 };

    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser)
            m_Tabs[i].Browser->SetRect(NULL, i == m_ActiveTab ? m_ViewRect : empty);
    }
}

IShellView *
CCabinetWindow::CurrentView()
{
    CabinetTab *tab = ActiveTab();
    IShellView *view = NULL;

    if (tab && tab->Browser)
        tab->Browser->GetCurrentView(IID_PPV_ARG(IShellView, &view));
    return view;
}

void
CCabinetWindow::Navigate(PCIDLIST_ABSOLUTE pidl)
{
    CabinetTab *tab = ActiveTab();

    if (tab && tab->Browser && pidl)
        BrowseTab(tab, pidl);
}

PCIDLIST_ABSOLUTE
CCabinetWindow::TabLocation(IExplorerBrowser *browser)
{
    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser)
            return m_Tabs[i].Pidl;
    }
    return NULL;
}

HRESULT
CCabinetWindow::NavigateBrowser(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl)
{
    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser)
            return BrowseTab(&m_Tabs[i], pidl);
    }
    return E_FAIL;
}

void
CCabinetWindow::BeginShellCall()
{
    m_NavigationDepth++;
}

void
CCabinetWindow::EndShellCall()
{
    m_NavigationDepth--;
    if (!m_NavigationDepth && m_ClosePending && m_hwnd)
    {
        m_ClosePending = FALSE;
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
    }
}

void
CCabinetWindow::RegisterTab(IExplorerBrowser *browser)
{
    IWebBrowser2 *automation;
    IShellWindows *windows;
    LONG cookie;
    HRESULT hr;

    BeginShellCall();
    hr = CabinetAutomation_Register(this, browser, &automation, &windows, &cookie);
    EndShellCall();
    if (FAILED(hr))
        return;
    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser && !m_Tabs[i].Automation)
        {
            m_Tabs[i].Automation = automation;
            m_Tabs[i].ShellWindows = windows;
            m_Tabs[i].ShellWindowsCookie = cookie;
            NotifyTabLocation(browser);
            if (ActiveTab() && ActiveTab()->Browser == browser)
                NotifyTabActivated(browser);
            return;
        }
    }
    BeginShellCall();
    CabinetAutomation_Revoke(automation, windows, cookie);
    EndShellCall();
}

void
CCabinetWindow::NotifyTabLocation(IExplorerBrowser *browser)
{
    IShellWindows *windows = NULL;
    PIDLIST_ABSOLUTE pidl = NULL;
    LONG cookie = 0;

    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser && m_Tabs[i].ShellWindows && m_Tabs[i].Pidl)
        {
            windows = m_Tabs[i].ShellWindows;
            cookie = m_Tabs[i].ShellWindowsCookie;
            pidl = ILClone(m_Tabs[i].Pidl);
            break;
        }
    }
    if (!windows || !pidl)
    {
        if (pidl)
            ILFree(pidl);
        return;
    }
    windows->AddRef();
    BeginShellCall();
    CabinetAutomation_OnNavigate(windows, cookie, pidl);
    EndShellCall();
    windows->Release();
    ILFree(pidl);
}

void
CCabinetWindow::NotifyTabActivated(IExplorerBrowser *browser)
{
    IShellWindows *windows = NULL;
    LONG cookie = 0;

    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser && m_Tabs[i].ShellWindows)
        {
            windows = m_Tabs[i].ShellWindows;
            cookie = m_Tabs[i].ShellWindowsCookie;
            break;
        }
    }
    if (!windows)
        return;
    windows->AddRef();
    BeginShellCall();
    windows->OnActivated(cookie, VARIANT_TRUE);
    EndShellCall();
    windows->Release();
}

void
CCabinetWindow::RevokeTab(CabinetTab *tab)
{
    IWebBrowser2 *automation = tab->Automation;
    IShellWindows *windows = tab->ShellWindows;
    LONG cookie = tab->ShellWindowsCookie;

    tab->Automation = NULL;
    tab->ShellWindows = NULL;
    tab->ShellWindowsCookie = 0;
    if (automation || windows)
    {
        BeginShellCall();
        CabinetAutomation_Revoke(automation, windows, cookie);
        EndShellCall();
    }
}

HRESULT
CCabinetWindow::BrowseTab(CabinetTab *tab, PCIDLIST_ABSOLUTE pidl)
{
    HRESULT hr;

    if (tab == ActiveTab())
        m_ViewWheelDelta = 0;
    m_NavigationDepth++;
    hr = tab->Browser->BrowseToIDList(pidl, SBSP_ABSOLUTE);
    m_NavigationDepth--;
    if (!m_NavigationDepth && m_ClosePending && m_hwnd)
    {
        m_ClosePending = FALSE;
        PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
    }
    return hr;
}

void
CCabinetWindow::NavigateHistory(int delta)
{
    CabinetTab *tab = ActiveTab();
    int target;

    if (!tab)
        return;
    target = tab->HistoryIndex + delta;
    if (target < 0 || target >= tab->HistoryCount)
        return;
    FreeViewState(&tab->PendingView);
    if (tab->HistoryView[target].Focus)
        tab->PendingView.Focus = ILClone(tab->HistoryView[target].Focus);
    tab->PendingView.Scroll = tab->HistoryView[target].Scroll;
    tab->PendingView.HasScroll = tab->HistoryView[target].HasScroll;
    m_InHistoryNavigation = TRUE;
    if (SUCCEEDED(BrowseTab(tab, tab->History[target])))
        tab->HistoryIndex = target;
    else
        FreeViewState(&tab->PendingView);
    m_InHistoryNavigation = FALSE;
    UpdateCommands();
}

void
CCabinetWindow::NavigateUp()
{
    CabinetTab *tab = ActiveTab();
    PIDLIST_ABSOLUTE parent;

    if (!tab || !tab->Pidl || ILIsEmpty(tab->Pidl))
        return;
    parent = ILClone(tab->Pidl);
    if (parent && ILRemoveLastID(parent))
    {
        FreeViewState(&tab->PendingView);
        tab->PendingView.Focus = ILClone(tab->Pidl);
        Navigate(parent);
    }
    if (parent)
        ILFree(parent);
}

void
CCabinetWindow::SaveViewState(CabinetTab *tab)
{
    CabinetViewState *state;
    IShellView *view = NULL;
    IFolderView *folderView = NULL;
    PITEMID_CHILD child = NULL;
    HWND list;
    int focused = -1;

    if (tab->HistoryIndex < 0 || tab->HistoryIndex >= tab->HistoryCount || !tab->Pidl ||
        !ILIsEqual(tab->Pidl, tab->History[tab->HistoryIndex]))
        return;
    state = &tab->HistoryView[tab->HistoryIndex];
    FreeViewState(state);
    if (FAILED(tab->Browser->GetCurrentView(IID_PPV_ARG(IShellView, &view))) || !view)
        return;
    if (SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))) &&
        folderView->GetFocusedItem(&focused) == S_OK && focused >= 0 &&
        SUCCEEDED(folderView->Item(focused, &child)) && child)
    {
        state->Focus = ILCombine(tab->Pidl, child);
        ILFree(child);
    }
    list = ViewListWindow(view);
    if (list)
    {
        state->Scroll = ListScrollPixels(list);
        state->HasScroll = TRUE;
    }
    if (folderView)
        folderView->Release();
    view->Release();
}

BOOL
CCabinetWindow::RestoreViewState(CabinetTab *tab)
{
    CabinetViewState *state = &tab->PendingView;
    IShellView *view = NULL;
    IFolderView *folderView = NULL;
    IShellFolder *folder = NULL;
    PITEMID_CHILD child = NULL;
    BOOL restored = FALSE;
    HWND list;
    int focused = -1;

    if (!state->Focus && !state->HasScroll)
        return TRUE;
    if (!tab->Pidl || (state->Focus && !ILIsParent(tab->Pidl, state->Focus, TRUE)))
    {
        FreeViewState(state);
        return TRUE;
    }
    if (FAILED(tab->Browser->GetCurrentView(IID_PPV_ARG(IShellView, &view))) || !view)
        return FALSE;
    list = ViewListWindow(view);
    if (state->Focus)
    {
        PCUITEMID_CHILD wanted = ILFindLastID(state->Focus);

        view->SelectItem(wanted, SVSI_SELECT | SVSI_FOCUSED | SVSI_DESELECTOTHERS);
        if (SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))) &&
            folderView->GetFocusedItem(&focused) == S_OK && focused >= 0 &&
            SUCCEEDED(folderView->Item(focused, &child)) && child &&
            SUCCEEDED(folderView->GetFolder(IID_PPV_ARG(IShellFolder, &folder))) &&
            HRESULT_CODE(folder->CompareIDs(0, child, wanted)) == 0)
            restored = TRUE;
    }
    else
    {
        restored = list && SendMessageW(list, LVM_GETITEMCOUNT, 0, 0) > 0;
    }
    if (restored && list)
    {
        if (state->HasScroll)
            SendMessageW(list, LVM_SCROLL, 0, state->Scroll - ListScrollPixels(list));
        else if (focused >= 0)
            SendMessageW(list, LVM_ENSUREVISIBLE, focused, FALSE);
    }
    if (child)
        ILFree(child);
    if (folder)
        folder->Release();
    if (folderView)
        folderView->Release();
    view->Release();
    if (restored)
        FreeViewState(state);
    return restored;
}

void
CCabinetWindow::Refresh()
{
    CancelSelectionSize();
    IShellView *view = CurrentView();

    if (view)
    {
        view->Refresh();
        view->Release();
    }
    UpdateStatus();
}

BOOL
CCabinetWindow::IsReuseState(PCIDLIST_ABSOLUTE pidl)
{
    CabinetTab *tab = ActiveTab();
    return m_hwnd && IsWindowVisible(m_hwnd) && !m_ClosePending && !m_NavigationDepth &&
           tab && !tab->NavigationPending && tab->Pidl && pidl && ILIsEqual(tab->Pidl, pidl);
}

BOOL
CCabinetWindow::IsReuseTarget(PCIDLIST_ABSOLUTE pidl)
{
    CabinetTab *tab = ActiveTab();
    IExplorerBrowser *browser;
    IFolderView *view = NULL;
    IPersistFolder2 *folder = NULL;
    PIDLIST_ABSOLUTE current = NULL;
    BOOL match = FALSE;
    if (!m_hwnd || !IsWindowVisible(m_hwnd) || m_ClosePending || m_NavigationDepth ||
        !tab || tab->NavigationPending || !tab->Pidl || !pidl || !ILIsEqual(tab->Pidl, pidl) ||
        !tab->Browser)
        return FALSE;
    browser = tab->Browser;
    browser->AddRef();
    if (SUCCEEDED(browser->GetCurrentView(IID_PPV_ARG(IFolderView, &view))) && view &&
        SUCCEEDED(view->GetFolder(IID_PPV_ARG(IPersistFolder2, &folder))) && folder &&
        SUCCEEDED(folder->GetCurFolder(&current)) && current && ILIsEqual(current, pidl))
    {
        tab = ActiveTab();
        match = m_hwnd && IsWindowVisible(m_hwnd) && !m_ClosePending && !m_NavigationDepth &&
                tab && tab->Browser == browser && !tab->NavigationPending && tab->Pidl &&
                ILIsEqual(tab->Pidl, pidl);
    }
    if (current) ILFree(current);
    if (folder) folder->Release();
    if (view) view->Release();
    browser->Release();
    return match;
}

void
CCabinetWindow::ActivateReuse()
{
    HWND hwnd = m_hwnd;
    if (!hwnd)
        return;
    if (IsIconic(hwnd))
        ShowWindow(hwnd, SW_RESTORE);
    if (m_hwnd == hwnd && GetForegroundWindow() != hwnd && !SetForegroundWindow(hwnd))
    {
        FLASHWINFO flash = { sizeof(flash), hwnd, FLASHW_TRAY, 3, 0 };
        FlashWindowEx(&flash);
    }
}

void
CCabinetWindow::OnNavigationPending(IExplorerBrowser *browser)
{
    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser && m_Tabs[i].NavigationPending != UINT_MAX)
        {
            if (!m_Tabs[i].NavigationPending)
                SaveViewState(&m_Tabs[i]);
            ++m_Tabs[i].NavigationPending;
        }
    }
}

void
CCabinetWindow::OnNavigationComplete(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl)
{
    CabinetTab *tab = NULL;

    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser)
            tab = &m_Tabs[i];
    }
    if (!tab)
        return;
    if (tab->NavigationPending)
        --tab->NavigationPending;
    if (tab == ActiveTab())
        CancelSelectionSize();
    FreeIdList(&tab->Pidl);
    tab->Pidl = ILClone(pidl);
    if (!m_InHistoryNavigation)
    {
        for (int i = tab->HistoryIndex + 1; i < tab->HistoryCount; i++)
        {
            FreeIdList(&tab->History[i]);
            FreeViewState(&tab->HistoryView[i]);
        }
        tab->HistoryCount = tab->HistoryIndex + 1;
        if (tab->HistoryCount == CABINET_MAX_HISTORY)
        {
            FreeIdList(&tab->History[0]);
            FreeViewState(&tab->HistoryView[0]);
            MoveMemory(&tab->History[0], &tab->History[1], (CABINET_MAX_HISTORY - 1) * sizeof(tab->History[0]));
            MoveMemory(&tab->HistoryView[0], &tab->HistoryView[1],
                       (CABINET_MAX_HISTORY - 1) * sizeof(tab->HistoryView[0]));
            ZeroMemory(&tab->HistoryView[CABINET_MAX_HISTORY - 1], sizeof(tab->HistoryView[0]));
            tab->HistoryCount--;
        }
        tab->History[tab->HistoryCount++] = ILClone(pidl);
        tab->HistoryIndex = tab->HistoryCount - 1;
    }
    RestoreViewState(tab);
    UpdateTitle(tab);
    SyncTabs();
    if (tab->Browser == m_SearchBrowser)
    {
        CLSID clsid = CLSID_NULL;
        IShellView *view = NULL;
        IFolderView *folderView = NULL;
        IShellFolder *folder = NULL;
        IPersist *persist = NULL;
        if (SUCCEEDED(browser->GetCurrentView(IID_PPV_ARG(IShellView, &view))) &&
            SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))) &&
            SUCCEEDED(folderView->GetFolder(IID_PPV_ARG(IShellFolder, &folder))) &&
            SUCCEEDED(folder->QueryInterface(IID_PPV_ARG(IPersist, &persist))))
            persist->GetClassID(&clsid);
        if (persist)
            persist->Release();
        if (folder)
            folder->Release();
        if (folderView)
            folderView->Release();
        if (view)
            view->Release();
        if (IsEqualCLSID(clsid, CLSID_FindFolderShell))
            RunPendingSearch(tab);
        else
        {
            m_SearchActive = FALSE;
            m_SearchBrowser = NULL;
            KillTimer(m_hwnd, IDT_CABINET_SEARCH);
        }
    }
    if (tab == ActiveTab())
    {
        if (!m_SearchActive)
            SetWindowTextW(m_SearchEdit, L"");
        UpdateAddress();
        UpdateStatus();
        UpdateCommands();
        SyncNavigationPane();
        WatchFolder();
        PostMessageW(m_hwnd, WM_CABINET_STATUS, 0, 0);
        if (GetActiveWindow() == m_hwnd)
        {
            HWND focus = GetFocus();
            if (m_FocusViewOnNavigate ||
                (focus != m_SearchEdit && focus != m_AddressEdit &&
                 !(m_NavigationWindow && (focus == m_NavigationWindow || IsChild(m_NavigationWindow, focus)))))
                PostMessageW(m_hwnd, WM_CABINET_FOCUSVIEW, 0, 0);
        }
        m_FocusViewOnNavigate = FALSE;
    }
    NotifyTabLocation(browser);
}

void
CCabinetWindow::OnNavigationFailed(IExplorerBrowser *browser, PCIDLIST_ABSOLUTE pidl)
{
    UNREFERENCED_PARAMETER(pidl);
    for (int i = 0; i < m_TabCount; i++)
        if (m_Tabs[i].Browser == browser && m_Tabs[i].NavigationPending)
            --m_Tabs[i].NavigationPending;
    SignalReady();
    MessageBeep(MB_ICONWARNING);
}

void
CCabinetWindow::OnViewEvent(DISPID dispid)
{
    if (dispid == DISPID_FILELISTENUMDONE)
    {
        for (int i = 0; i < m_TabCount; i++)
        {
            if (m_Tabs[i].NavigationPending)
                continue;
            m_Tabs[i].Enumerated = TRUE;
            if (!RestoreViewState(&m_Tabs[i]))
                FreeViewState(&m_Tabs[i].PendingView);
        }
        if (ActiveTab() && ActiveTab()->Enumerated)
            SignalReady();
    }
    if (dispid == DISPID_FILELISTENUMDONE || dispid == DISPID_SELECTIONCHANGED)
        OnSelectionChanged();
}

void
CCabinetWindow::OnViewCreated(IExplorerBrowser *browser, IShellView *view)
{
    CabinetTab *tab = NULL;

    for (int i = 0; i < m_TabCount; i++)
    {
        if (m_Tabs[i].Browser == browser)
            tab = &m_Tabs[i];
    }
    if (tab)
        tab->Enumerated = FALSE;
    if (tab && tab->ViewEvents)
    {
        tab->ViewEvents->Unadvise(tab->ViewEventsCookie);
        tab->ViewEvents->Release();
        tab->ViewEvents = NULL;
    }
    if (tab && view)
    {
        IDispatch *dispatch = NULL;
        if (SUCCEEDED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IDispatch, &dispatch))))
        {
            IConnectionPointContainer *container = NULL;
            if (SUCCEEDED(dispatch->QueryInterface(IID_PPV_ARG(IConnectionPointContainer, &container))))
            {
                if (SUCCEEDED(container->FindConnectionPoint(DIID_DShellFolderViewEvents, &tab->ViewEvents)))
                {
                    IUnknown *sink = NULL;
                    if (FAILED(CabinetViewEvents_Create(this, &sink)) ||
                        FAILED(tab->ViewEvents->Advise(sink, &tab->ViewEventsCookie)))
                    {
                        tab->ViewEvents->Release();
                        tab->ViewEvents = NULL;
                    }
                    if (sink)
                        sink->Release();
                }
                container->Release();
            }
            dispatch->Release();
        }
    }
}

void
CCabinetWindow::OnSelectionChanged()
{
    CancelSelectionSize();
    if (DeferSelectionUpdate())
        return;

    UpdateStatus();
    UpdateCommands();
    UpdateDetails();
    UpdatePreview();
}

HRESULT
CCabinetWindow::OnDefaultCommand(IShellView *view)
{
    UNREFERENCED_PARAMETER(view);
    return S_FALSE;
}

void
CCabinetWindow::PaintNavigationItem(HDC dc, const RECT &rc, const NSTCCUSTOMDRAW *item)
{
    CabinetPalette palette;
    UINT index;
    int order;

    if (!item || !item->psi || item->iLevel)
        return;
    for (index = 0; index < m_NavigationRootCount; index++)
    {
        if (m_NavigationRoots[index] == item->psi ||
            (SUCCEEDED(m_NavigationRoots[index]->Compare(item->psi, SICHINT_CANONICAL, &order)) && !order))
            break;
    }
    if (index >= m_NavigationRootCount)
        return;
    if (index == m_PinnedCount && index)
    {
        RECT line = { rc.left + Scale(12), rc.top, rc.right - Scale(12), rc.top + 1 };
        HBRUSH brush;

        CabinetGetPalette(&palette, m_Style);
        brush = CreateSolidBrush(palette.BandLine);
        FillRect(dc, &line, brush);
        DeleteObject(brush);
    }
}

void
CCabinetWindow::OnNavigationItem(IShellItem *item, BOOL newTab)
{
    PIDLIST_ABSOLUTE pidl = NULL;

    if (FAILED(SHGetIDListFromObject(item, &pidl)))
        return;
    if (newTab)
        AddTab(pidl, FALSE);
    else
        Navigate(pidl);
    ILFree(pidl);
}

void
CCabinetWindow::UpdateTitle(CabinetTab *tab)
{
    PWSTR name = NULL;
    WCHAR title[MAX_PATH + 32], folder[_countof(tab->Title)];

    if (!tab || !tab->Pidl)
        return;
    if (SUCCEEDED(SHGetNameFromIDList(tab->Pidl, SIGDN_NORMALDISPLAY, &name)))
    {
        StringCchCopyW(tab->Title, _countof(tab->Title), name);
        CoTaskMemFree(name);
    }
    StringCchCopyW(folder, _countof(folder), tab->Title);
    if (SHRegGetBoolUSValueW(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\CabinetState", L"FullPath", FALSE, FALSE) &&
        SUCCEEDED(SHGetNameFromIDList(tab->Pidl, SIGDN_DESKTOPABSOLUTEEDITING, &name)))
    {
        StringCchCopyW(tab->Title, _countof(tab->Title), name);
        CoTaskMemFree(name);
    }
    tab->IconIndex = SystemIconIndex(tab->Pidl);
    if (tab == ActiveTab())
    {
        WCHAR format[64], cue[MAX_PATH + 64];
        LoadText(IDS_CAB_TITLE_FORMAT, format, _countof(format));
        StringCchPrintfW(title, _countof(title), format, tab->Title);
        SetWindowTextW(m_hwnd, m_Style == DesktopDefault ? title : tab->Title);
        LoadText(IDS_CAB_SEARCH_IN, format, _countof(format));
        StringCchPrintfW(cue, _countof(cue), format, folder);
        SendMessageW(m_SearchEdit, EM_SETCUEBANNER, FALSE, (LPARAM)cue);
        InvalidateRect(m_SearchEdit, NULL, TRUE);
    }
}

void
CCabinetWindow::UpdateAddress()
{
    CabinetTab *tab = ActiveTab();

    if (m_AddressBand)
        m_AddressBand->SetLocation(tab ? tab->Pidl : NULL);
}

void
CCabinetWindow::EditAddress()
{
    if (m_AddressBand)
        m_AddressBand->BeginEdit();
}

void
CCabinetWindow::NavigateToAddress(LPCWSTR address)
{
    CabinetTab *tab = ActiveTab();
    WCHAR text[MAX_PATH * 2];
    PIDLIST_ABSOLUTE pidl = NULL;
    PWSTR current = NULL;

    StringCchCopyW(text, _countof(text), address);
    StrTrimW(text, L" \t");
    if (!text[0])
        return;
    if (wcschr(text, L'%'))
    {
        WCHAR expanded[_countof(text)];
        DWORD length = ExpandEnvironmentStringsW(text, expanded, _countof(expanded));
        if (length && length <= _countof(expanded))
            StringCchCopyW(text, _countof(text), expanded);
    }
    if (tab && tab->Pidl && SUCCEEDED(SHGetNameFromIDList(tab->Pidl, SIGDN_DESKTOPABSOLUTEEDITING, &current)))
    {
        BOOL same = !lstrcmpiW(current, text);
        CoTaskMemFree(current);
        if (same)
        {
            m_AddressBand->EndEdit();
            FocusView();
            Refresh();
            return;
        }
    }
    WCHAR directory[MAX_PATH];
    PCWSTR workingDirectory = NULL;
    if (tab && tab->Pidl && SHGetPathFromIDListW(tab->Pidl, directory) && PathIsDirectoryW(directory))
        workingDirectory = directory;
    if (SUCCEEDED(SHParseDisplayName(text, NULL, &pidl, 0, NULL)))
    {
        SFGAOF attributes = 0;
        IShellFolder *parent;
        PCUITEMID_CHILD child;
        if (SUCCEEDED(SHBindToParent(pidl, IID_PPV_ARG(IShellFolder, &parent), &child)))
        {
            attributes = SFGAO_FOLDER;
            parent->GetAttributesOf(1, &child, &attributes);
            parent->Release();
        }
        if (ILIsEmpty(pidl) || (attributes & SFGAO_FOLDER))
        {
            m_FocusViewOnNavigate = TRUE;
            Navigate(pidl);
        }
        else
        {
            m_AddressBand->EndEdit();
            FocusView();
            ShellExecuteW(m_hwnd, NULL, text, NULL, workingDirectory, SW_SHOWNORMAL);
        }
        ILFree(pidl);
    }
    else if ((INT_PTR)ShellExecuteW(m_hwnd, NULL, text, NULL, workingDirectory, SW_SHOWNORMAL) <= 32)
        MessageBeep(MB_ICONWARNING);
    else
    {
        m_AddressBand->EndEdit();
        FocusView();
    }
}

void
CCabinetWindow::OnTabSelect(int index)
{
    ActivateTab(index);
}

void
CCabinetWindow::OnTabClose(int index)
{
    CloseTab(index);
}

void
CCabinetWindow::OnTabMove(int from, int to)
{
    MoveTab(from, to);
}

void
CCabinetWindow::OnTabMenu(int index, POINT screen)
{
    ShowTabMenu(index, screen);
}

void
CCabinetWindow::OnNewTab()
{
    ExecuteCommand(CabinetCommand::NewTab);
}

void
CCabinetWindow::OnAddressNavigate(PCIDLIST_ABSOLUTE pidl)
{
    m_FocusViewOnNavigate = TRUE;
    Navigate(pidl);
}

void
CCabinetWindow::OnAddressText(LPCWSTR text)
{
    NavigateToAddress(text);
}

void
CCabinetWindow::OnAddressCancel()
{
    FocusView();
}

void
CCabinetWindow::UpdateViewToggles()
{
    IShellView *view = CurrentView();
    IFolderView2 *folderView = NULL;
    FOLDERVIEWMODE mode = FVM_AUTO;
    int size = 0;

    if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView))))
    {
        folderView->GetViewModeAndIconSize(&mode, &size);
        folderView->Release();
    }
    if (view)
        view->Release();
    SendMessageW(m_ViewBar, TB_CHECKBUTTON, IDC_COMMAND(CabinetCommand::ViewDetails), MAKELONG(mode == FVM_DETAILS, 0));
    SendMessageW(m_ViewBar, TB_CHECKBUTTON, IDC_COMMAND(CabinetCommand::ViewLarge),
                 MAKELONG(mode == FVM_ICON && size >= 96, 0));
}

BOOL
CCabinetWindow::DeferSelectionUpdate()
{
    if (!GetCursorPos(&m_SelectionMousePosition))
        return FALSE;
    return SetTimer(m_hwnd, IDT_CABINET_SELECTION, CABINET_SELECTION_IDLE_MS, NULL) != 0;
}

void
CCabinetWindow::CancelSelectionSize()
{
    IShellItemArray *view = m_SelectionSizeView;

    ++m_SelectionSizeGeneration;
    m_SelectionSizeView = NULL;
    m_SelectionSizeIndex = 0;
    m_SelectionSizeCount = 0;
    m_SelectionSizeVisited = 0;
    m_SelectionSizeLimit = 0;
    m_SelectionSize = 0;
    m_SelectionSizeReady = FALSE;
    m_SelectionSizeHaveSize = FALSE;
    if (m_hwnd)
        KillTimer(m_hwnd, IDT_CABINET_SELECTION_SIZE);
    if (view)
        view->Release();
}

void
CCabinetWindow::UpdateSelectionSize()
{
    IShellItemArray *view = m_SelectionSizeView;
    ULONG generation = m_SelectionSizeGeneration;
    int index = m_SelectionSizeIndex, visited = m_SelectionSizeVisited;
    DWORD limit = m_SelectionSizeLimit;
    ULONGLONG total = m_SelectionSize;
    BOOL haveSize = m_SelectionSizeHaveSize, done = FALSE;
    DWORD start = GetTickCount();

    KillTimer(m_hwnd, IDT_CABINET_SELECTION_SIZE);
    if (!view)
        return;
    view->AddRef();
    do
    {
        IShellItem *item = NULL;
        ULONGLONG size = 0;
        HRESULT hr = view->GetItemAt(index, &item);
        index++;
        visited++;
        if (generation != m_SelectionSizeGeneration)
        {
            if (item)
                item->Release();
            break;
        }
        if (SUCCEEDED(hr) && item)
        {
            if (GetSelectionItemSize(item, &size))
            {
                total += size;
                haveSize = TRUE;
            }
            item->Release();
        }
        if (generation != m_SelectionSizeGeneration)
            break;
        if ((DWORD)visited >= limit)
            done = TRUE;
    } while (!done && GetTickCount() - start < 8);
    view->Release();
    if (generation != m_SelectionSizeGeneration)
        return;
    m_SelectionSizeIndex = index;
    m_SelectionSizeVisited = visited;
    m_SelectionSize = total;
    m_SelectionSizeHaveSize = haveSize;
    if (!done)
    {
        if (!SetTimer(m_hwnd, IDT_CABINET_SELECTION_SIZE, 1, NULL))
            CancelSelectionSize();
        return;
    }
    view = m_SelectionSizeView;
    m_SelectionSizeView = NULL;
    m_SelectionSizeReady = TRUE;
    view->Release();
    if (generation != m_SelectionSizeGeneration || !m_hwnd)
        return;
    UpdateStatus(TRUE);
    if (generation == m_SelectionSizeGeneration && (m_DetailsPane || CabinetAero(m_Style)))
        UpdateDetails();
}

void
CCabinetWindow::UpdateStatus(BOOL mouseIdle)
{
    if (!mouseIdle && (GetAsyncKeyState(VK_LBUTTON) < 0 || GetAsyncKeyState(VK_RBUTTON) < 0) &&
        DeferSelectionUpdate())
        return;

    ULONG generation = m_SelectionSizeGeneration;
    IShellView *view = CurrentView();
    IFolderView *folderView = NULL;
    int count = 0, selected = 0;
    WCHAR format[64], items[64] = L"", selection[128] = L"";
    ULONGLONG selectedSize = 0;
    BOOL haveSize = FALSE;

    if (!view)
        return;
    if (SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))))
    {
        folderView->ItemCount(SVGIO_ALLVIEW, &count);
        folderView->ItemCount(SVGIO_SELECTION, &selected);
        if (generation != m_SelectionSizeGeneration || !m_hwnd)
        {
            folderView->Release();
            view->Release();
            return;
        }
        if ((m_SelectionSizeView || m_SelectionSizeReady) && m_SelectionSizeCount != selected)
        {
            CancelSelectionSize();
            folderView->Release();
            view->Release();
            if (m_hwnd)
                PostMessageW(m_hwnd, WM_CABINET_STATUS, 0, 0);
            return;
        }
        if (selected && (selected <= 4096 || m_DetailsPane) &&
            !m_SelectionSizeView && !m_SelectionSizeReady)
        {
            IShellItemArray *array = NULL;
            DWORD arrayCount = 0;
            HRESULT hr = folderView->Items(SVGIO_SELECTION, IID_PPV_ARG(IShellItemArray, &array));
            if (SUCCEEDED(hr) && array)
                hr = array->GetCount(&arrayCount);
            if (generation == m_SelectionSizeGeneration && m_hwnd)
            {
                m_SelectionSizeCount = selected;
                m_SelectionSizeLimit = min(arrayCount, 4096);
                if (SUCCEEDED(hr) && array && m_SelectionSizeLimit)
                {
                    m_SelectionSizeView = array;
                    array = NULL;
                    if (!SetTimer(m_hwnd, IDT_CABINET_SELECTION_SIZE, 1, NULL))
                        CancelSelectionSize();
                }
                else if (SUCCEEDED(hr))
                    m_SelectionSizeReady = TRUE;
            }
            if (array)
                array->Release();
        }
        if (selected <= 4096 && m_SelectionSizeReady && m_SelectionSizeCount == selected)
        {
            selectedSize = m_SelectionSize;
            haveSize = m_SelectionSizeHaveSize;
        }
        folderView->Release();
    }
    view->Release();
    if (generation != m_SelectionSizeGeneration || !m_hwnd)
        return;
    if (count == 1)
        LoadText(IDS_CAB_ITEM, items, _countof(items));
    else
    {
        LoadText(IDS_CAB_ITEMS, format, _countof(format));
        StringCchPrintfW(items, _countof(items), format, count);
    }
    if (selected)
    {
        if (selected == 1)
            LoadText(IDS_CAB_SELECTED_ONE, selection, _countof(selection));
        else
        {
            LoadText(IDS_CAB_SELECTED, format, _countof(format));
            StringCchPrintfW(selection, _countof(selection), format, selected);
        }
        if (haveSize)
        {
            WCHAR text[32];
            if (StrFormatByteSizeW((LONGLONG)selectedSize, text, _countof(text)))
            {
                StringCchCatW(selection, _countof(selection), L"    ");
                StringCchCatW(selection, _countof(selection), text);
            }
        }
    }
    SendMessageW(m_Status, SB_SETTEXTW, 0, (LPARAM)items);
    SendMessageW(m_Status, SB_SETTEXTW, 1, (LPARAM)selection);
    if (CabinetAero(m_Style))
        InvalidateRect(m_hwnd, &m_Footer, TRUE);
    UpdateViewToggles();
}

void
CCabinetWindow::UpdateCommands()
{
    static const CabinetCommand Commands[] =
    {
        CabinetCommand::Back, CabinetCommand::Forward, CabinetCommand::Up, CabinetCommand::Cut,
        CabinetCommand::Copy, CabinetCommand::Paste, CabinetCommand::Rename, CabinetCommand::Delete,
        CabinetCommand::CopyPath, CabinetCommand::Print
    };

    for (UINT i = 0; i < _countof(Commands); i++)
    {
        HWND bar = Commands[i] <= CabinetCommand::Up ? m_NavBar : m_CommandBar;
        if (SendMessageW(bar, TB_COMMANDTOINDEX, IDC_COMMAND(Commands[i]), 0) >= 0)
            SendMessageW(bar, TB_ENABLEBUTTON, IDC_COMMAND(Commands[i]), MAKELONG(CommandEnabled(Commands[i]), 0));
    }
}

BOOL
CCabinetWindow::CommandEnabled(CabinetCommand command)
{
    CabinetTab *tab = ActiveTab();
    IShellView *view;
    IFolderView *folderView;
    int selected = 0;

    switch (command)
    {
        case CabinetCommand::Back:
            return tab && tab->HistoryIndex > 0;
        case CabinetCommand::Forward:
            return tab && tab->HistoryIndex + 1 < tab->HistoryCount;
        case CabinetCommand::Up:
            return tab && tab->Pidl && !ILIsEmpty(tab->Pidl);
        case CabinetCommand::Cut:
        case CabinetCommand::Copy:
        case CabinetCommand::CopyPath:
        case CabinetCommand::Print:
        case CabinetCommand::Rename:
        case CabinetCommand::Delete:
            view = CurrentView();
            if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))))
            {
                folderView->ItemCount(SVGIO_SELECTION, &selected);
                folderView->Release();
            }
            if (view)
                view->Release();
            return command == CabinetCommand::Rename ? selected == 1 : selected > 0;
        case CabinetCommand::Paste:
            return IsClipboardFormatAvailable(CF_HDROP) ||
                   IsClipboardFormatAvailable(RegisterClipboardFormatW(CFSTR_SHELLIDLIST));
        default:
            return TRUE;
    }
}

void
CCabinetWindow::InvokeSelectionVerb(LPCSTR verb)
{
    IShellView *view = CurrentView();
    IContextMenu *menu = NULL;

    if (!view)
        return;
    if (SUCCEEDED(view->GetItemObject(SVGIO_SELECTION, IID_PPV_ARG(IContextMenu, &menu))))
    {
        CMINVOKECOMMANDINFOEX info = { sizeof(info) };
        HMENU popup = CreatePopupMenu();
        menu->QueryContextMenu(popup, 0, 1, 0x7FFF, lstrcmpiA(verb, "copyaspath") ? CMF_NORMAL : CMF_EXTENDEDVERBS);
        info.fMask = CMIC_MASK_UNICODE;
        info.hwnd = m_hwnd;
        info.lpVerb = verb;
        info.nShow = SW_SHOWNORMAL;
        menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&info);
        DestroyMenu(popup);
        menu->Release();
    }
    view->Release();
    UpdateStatus();
}

void
CCabinetWindow::InvokeBackgroundVerb(LPCSTR verb)
{
    IShellView *view = CurrentView();
    IContextMenu *menu = NULL;

    if (!view)
        return;
    if (SUCCEEDED(view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARG(IContextMenu, &menu))))
    {
        CMINVOKECOMMANDINFOEX info = { sizeof(info) };
        HMENU popup = CreatePopupMenu();
        menu->QueryContextMenu(popup, 0, 1, 0x7FFF, CMF_NORMAL);
        info.fMask = CMIC_MASK_UNICODE;
        info.hwnd = m_hwnd;
        info.lpVerb = verb;
        info.nShow = SW_SHOWNORMAL;
        menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&info);
        DestroyMenu(popup);
        menu->Release();
    }
    view->Release();
}

RECT
CCabinetWindow::MenuAnchor(CabinetCommand command)
{
    RECT rc = { 0, 0, 0, 0 };
    HWND bar = command <= CabinetCommand::Up ? m_NavBar : m_CommandBar;

    if (m_Style == DesktopMetro && (command == CabinetCommand::More || !m_RibbonExpanded))
    {
        bar = m_RibbonBar;
        command = CabinetCommand::File;
    }
    if (!SendMessageW(bar, TB_GETRECT, IDC_COMMAND(command), (LPARAM)&rc) || IsRectEmpty(&rc) ||
        (SendMessageW(bar, TB_GETSTATE, IDC_COMMAND(command), 0) & TBSTATE_HIDDEN))
    {
        bar = m_Style == DesktopMetro ? m_RibbonBar : m_CommandBar;
        SetRectEmpty(&rc);
        command = m_Style == DesktopMetro ? CabinetCommand::File : CabinetCommand::More;
        SendMessageW(bar, TB_GETRECT, IDC_COMMAND(command), (LPARAM)&rc);
    }
    MapWindowPoints(bar, NULL, (POINT *)&rc, 2);
    return rc;
}

void
CCabinetWindow::ShowNewMenu()
{
    CabinetTab *tab = ActiveTab();
    IContextMenu *menu = NULL;
    IShellExtInit *init = NULL;
    HMENU popup;
    RECT anchor = MenuAnchor(CabinetCommand::NewItem);
    UINT command;

    if (!tab || !tab->Pidl)
        return;
    if (FAILED(CoCreateInstance(CLSID_NewMenu, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IContextMenu, &menu))))
        return;
    if (SUCCEEDED(menu->QueryInterface(IID_PPV_ARG(IShellExtInit, &init))))
    {
        init->Initialize(tab->Pidl, NULL, NULL);
        init->Release();
    }
    {
        IObjectWithSite *withSite;
        IShellView *view = CurrentView();
        if (view && SUCCEEDED(menu->QueryInterface(IID_PPV_ARG(IObjectWithSite, &withSite))))
        {
            withSite->SetSite(view);
            withSite->Release();
        }
        if (view)
            view->Release();
    }
    popup = CreatePopupMenu();
    if (SUCCEEDED(menu->QueryContextMenu(popup, 0, 1, 0x7FFF, CMF_NORMAL)))
    {
        HMENU source = popup;
        if (GetMenuItemCount(popup) == 1 && GetSubMenu(popup, 0))
        {
            IContextMenu3 *menu3;
            MENUITEMINFOW mii = { sizeof(mii), MIIM_SUBMENU };
            GetMenuItemInfoW(popup, 0, TRUE, &mii);
            if (SUCCEEDED(menu->QueryInterface(IID_PPV_ARG(IContextMenu3, &menu3))))
            {
                menu3->HandleMenuMsg2(WM_INITMENUPOPUP, (WPARAM)mii.hSubMenu, 0, NULL);
                menu3->Release();
            }
            source = mii.hSubMenu;
        }
        command = TrackPopupMenuEx(source, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, anchor.left, anchor.bottom,
                                   m_hwnd, NULL);
        if (command)
        {
            CMINVOKECOMMANDINFO info = { sizeof(info) };
            info.hwnd = m_hwnd;
            info.lpVerb = MAKEINTRESOURCEA(command - 1);
            info.nShow = SW_SHOWNORMAL;
            menu->InvokeCommand(&info);
        }
    }
    DestroyMenu(popup);
    menu->Release();
}

void
CCabinetWindow::ShowSortMenu()
{
    static const struct { UINT Text; const PROPERTYKEY *Key; } Columns[] =
    {
        { IDS_CAB_SORT_NAME, &PKEY_ItemNameDisplay },
        { IDS_CAB_SORT_DATE, &PKEY_DateModified },
        { IDS_CAB_SORT_TYPE, &PKEY_ItemTypeText },
        { IDS_CAB_SORT_SIZE, &PKEY_Size },
    };
    IShellView *view = CurrentView();
    IFolderView2 *folderView = NULL;
    SORTCOLUMN current = { PKEY_ItemNameDisplay, SORT_ASCENDING };
    HMENU popup;
    RECT anchor = MenuAnchor(CabinetCommand::Sort);
    WCHAR text[64];
    UINT command;

    if (!view)
        return;
    if (FAILED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView))))
    {
        view->Release();
        return;
    }
    folderView->GetSortColumns(&current, 1);
    popup = CreatePopupMenu();
    for (UINT i = 0; i < _countof(Columns); i++)
    {
        LoadText(Columns[i].Text, text, _countof(text));
        AppendMenuW(popup, MF_STRING | (IsEqualPropertyKey(current.propkey, *Columns[i].Key) ? MF_CHECKED : 0),
                    1 + i, text);
    }
    AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
    LoadText(IDS_CAB_SORT_ASCENDING, text, _countof(text));
    AppendMenuW(popup, MF_STRING | (current.direction == SORT_ASCENDING ? MF_CHECKED : 0), 100, text);
    LoadText(IDS_CAB_SORT_DESCENDING, text, _countof(text));
    AppendMenuW(popup, MF_STRING | (current.direction == SORT_DESCENDING ? MF_CHECKED : 0), 101, text);
    command = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, anchor.left, anchor.bottom,
                               m_hwnd, NULL);
    DestroyMenu(popup);
    if (command >= 1 && command <= _countof(Columns))
        current.propkey = *Columns[command - 1].Key;
    else if (command == 100)
        current.direction = SORT_ASCENDING;
    else if (command == 101)
        current.direction = SORT_DESCENDING;
    if (command)
        folderView->SetSortColumns(&current, 1);
    folderView->Release();
    view->Release();
}

static const struct { UINT Text; FOLDERVIEWMODE Mode; int Size; } CabinetViewModes[] =
{
    { IDS_CAB_VIEW_XLARGE, FVM_ICON, 256 },
    { IDS_CAB_VIEW_LARGE, FVM_ICON, 96 },
    { IDS_CAB_VIEW_MEDIUM, FVM_ICON, 48 },
    { IDS_CAB_VIEW_SMALL, FVM_SMALLICON, 16 },
    { IDS_CAB_VIEW_LIST, FVM_LIST, 16 },
    { IDS_CAB_VIEW_DETAILS, FVM_DETAILS, 16 },
    { IDS_CAB_VIEW_TILES, FVM_TILE, 48 },
    { IDS_CAB_VIEW_CONTENT, FVM_CONTENT, 32 },
};

void
CCabinetWindow::SelectViewMode(UINT index)
{
    IShellView *view = CurrentView();
    IFolderView2 *folderView = NULL;

    if (!view || index >= _countof(CabinetViewModes))
    {
        if (view)
            view->Release();
        return;
    }
    if (SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView))))
    {
        folderView->SetViewModeAndIconSize(CabinetViewModes[index].Mode, CabinetViewModes[index].Size);
        folderView->Release();
        UpdateViewToggles();
    }
    view->Release();
}

void
CCabinetWindow::ShowViewMenu()
{
    IShellView *view = CurrentView();
    IFolderView2 *folderView = NULL;
    FOLDERVIEWMODE mode = FVM_DETAILS;
    int size = 16;
    HMENU popup;
    RECT anchor = MenuAnchor(CabinetCommand::View);
    WCHAR text[64];
    UINT command;

    if (!view)
        return;
    if (FAILED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView))))
    {
        view->Release();
        return;
    }
    folderView->GetViewModeAndIconSize(&mode, &size);
    popup = CreatePopupMenu();
    for (UINT i = 0; i < _countof(CabinetViewModes); i++)
    {
        BOOL checked = CabinetViewModes[i].Mode == mode && (mode != FVM_ICON || CabinetViewModes[i].Size == size);
        LoadText(CabinetViewModes[i].Text, text, _countof(text));
        AppendMenuW(popup, MF_STRING | (checked ? MF_CHECKED : 0), 1 + i, text);
    }
    {
        HMENU show = CreatePopupMenu();
        SHELLSTATE state = { };
        DWORD flags = 0;
        SHGetSetSettings(&state, SSF_SHOWEXTENSIONS | SSF_SHOWALLOBJECTS, FALSE);
        folderView->GetCurrentFolderFlags(&flags);
        LoadText(IDS_CAB_SHOW_NAVIGATION, text, _countof(text));
        AppendMenuW(show, MF_STRING | (m_NavigationVisible ? MF_CHECKED : 0), 50, text);
        LoadText(IDS_CAB_SHOW_DETAILS, text, _countof(text));
        AppendMenuW(show, MF_STRING | (m_DetailsPane ? MF_CHECKED : 0), 51, text);
        LoadText(IDS_CAB_SHOW_PREVIEW, text, _countof(text));
        AppendMenuW(show, MF_STRING | (m_PreviewPane ? MF_CHECKED : 0), 55, text);
        AppendMenuW(show, MF_SEPARATOR, 0, NULL);
        LoadText(IDS_CAB_SHOW_CHECKBOXES, text, _countof(text));
        AppendMenuW(show, MF_STRING | ((flags & FWF_CHECKSELECT) ? MF_CHECKED : 0), 52, text);
        LoadText(IDS_CAB_SHOW_EXTENSIONS, text, _countof(text));
        AppendMenuW(show, MF_STRING | (state.fShowExtensions ? MF_CHECKED : 0), 53, text);
        LoadText(IDS_CAB_SHOW_HIDDEN, text, _countof(text));
        AppendMenuW(show, MF_STRING | (state.fShowAllObjects ? MF_CHECKED : 0), 54, text);
        AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
        LoadText(IDS_CAB_SHOW, text, _countof(text));
        AppendMenuW(popup, MF_POPUP, (UINT_PTR)show, text);
    }
    command = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, anchor.left, anchor.bottom,
                               m_hwnd, NULL);
    DestroyMenu(popup);
    if (command >= 1 && command <= _countof(CabinetViewModes))
        SelectViewMode(command - 1);
    else if (command == 50)
    {
        m_NavigationVisible = !m_NavigationVisible;
        OnSize();
    }
    else if (command == 51)
        SetPane(!m_DetailsPane, FALSE);
    else if (command == 55)
        SetPane(FALSE, !m_PreviewPane);
    else if (command == 52)
    {
        DWORD current = 0;
        folderView->GetCurrentFolderFlags(&current);
        folderView->SetCurrentFolderFlags(FWF_CHECKSELECT, (current & FWF_CHECKSELECT) ? 0 : FWF_CHECKSELECT);
    }
    else if (command == 53 || command == 54)
    {
        SHELLSTATE state = { };
        DWORD mask = command == 53 ? SSF_SHOWEXTENSIONS : SSF_SHOWALLOBJECTS;
        SHGetSetSettings(&state, mask, FALSE);
        if (command == 53)
            state.fShowExtensions = !state.fShowExtensions;
        else
            state.fShowAllObjects = !state.fShowAllObjects;
        SHGetSetSettings(&state, mask, TRUE);
        RefreshAllViews();
    }
    folderView->Release();
    view->Release();
}

void
CCabinetWindow::ShowMoreMenu()
{
    IShellView *view = CurrentView();
    IFolderView2 *folderView = NULL;
    HMENU popup = CreatePopupMenu();
    RECT anchor = MenuAnchor(CabinetCommand::More);
    WCHAR text[64];
    UINT command;

    static const struct { CabinetCommand Command; UINT Text; } Hidden[] =
    {
        { CabinetCommand::NewItem, IDS_CAB_NEW }, { CabinetCommand::Cut, IDS_CAB_CUT },
        { CabinetCommand::Copy, IDS_CAB_COPY }, { CabinetCommand::Paste, IDS_CAB_PASTE },
        { CabinetCommand::Rename, IDS_CAB_RENAME }, { CabinetCommand::Delete, IDS_CAB_DELETE },
        { CabinetCommand::Sort, IDS_CAB_SORT }, { CabinetCommand::View, IDS_CAB_VIEW },
    };
    BOOL any = FALSE;

    if (CabinetAero(m_Style))
    {
        LoadText(IDS_CAB_UP, text, _countof(text));
        AppendMenuW(popup, MF_STRING | (CommandEnabled(CabinetCommand::Up) ? 0 : MF_GRAYED),
                    100 + (UINT)CabinetCommand::Up, text);
        any = TRUE;
    }
    if (m_Style == DesktopMetro)
    {
        LoadText(IDS_CAB_NEW_TAB, text, _countof(text));
        AppendMenuW(popup, MF_STRING, 100 + (UINT)CabinetCommand::NewTab, text);
        LoadText(IDS_CAB_COPY_PATH, text, _countof(text));
        AppendMenuW(popup, MF_STRING | (CommandEnabled(CabinetCommand::CopyPath) ? 0 : MF_GRAYED),
                    100 + (UINT)CabinetCommand::CopyPath, text);
        AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
    }
    for (UINT i = 0; i < _countof(Hidden); i++)
    {
        if (m_Style != DesktopMetro &&
            SendMessageW(m_CommandBar, TB_COMMANDTOINDEX, IDC_COMMAND(Hidden[i].Command), 0) >= 0 &&
            !SendMessageW(m_CommandBar, TB_ISBUTTONHIDDEN, IDC_COMMAND(Hidden[i].Command), 0))
            continue;
        LoadText(Hidden[i].Text, text, _countof(text));
        AppendMenuW(popup, MF_STRING | (CommandEnabled(Hidden[i].Command) ? 0 : MF_GRAYED),
                    100 + (UINT)Hidden[i].Command, text);
        any = TRUE;
    }
    if (any)
        AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
    LoadText(IDS_CAB_SELECT_ALL, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 1, text);
    LoadText(IDS_CAB_SELECT_NONE, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 2, text);
    LoadText(IDS_CAB_INVERT_SELECTION, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 3, text);
    AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
    LoadText(IDS_CAB_PROPERTIES, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 4, text);
    LoadText(IDS_CAB_OPTIONS, text, _countof(text));
    AppendMenuW(popup, MF_STRING, 5, text);
    command = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, anchor.left, anchor.bottom,
                               m_hwnd, NULL);
    DestroyMenu(popup);
    if (view)
        view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView));
    switch (command)
    {
        case 1:
            ExecuteCommand(CabinetCommand::SelectAll);
            break;
        case 2:
            if (view)
                view->SelectItem(NULL, SVSI_DESELECTOTHERS);
            break;
        case 3:
            if (folderView)
            {
                int count = 0;
                folderView->ItemCount(SVGIO_ALLVIEW, &count);
                for (int i = 0; i < count; i++)
                {
                    PITEMID_CHILD child = NULL;
                    if (SUCCEEDED(folderView->Item(i, &child)))
                    {
                        DWORD state = 0;
                        folderView->GetSelectionState(child, &state);
                        folderView->SelectItem(i, (state & SVSI_SELECT) ? SVSI_DESELECT : SVSI_SELECT);
                        ILFree(child);
                    }
                }
            }
            break;
        case 4:
            ExecuteCommand(CabinetCommand::Properties);
            break;
        case 5:
            ShellExecuteW(m_hwnd, NULL, L"rundll32.exe", L"shell32.dll,Options_RunDLL 0", NULL, SW_SHOWNORMAL);
            break;
    }
    if (folderView)
        folderView->Release();
    if (view)
        view->Release();
    if (command >= 100 && command < 100 + (UINT)CabinetCommand::Count)
        ExecuteCommand((CabinetCommand)(command - 100));
    UpdateStatus();
}

void
CCabinetWindow::SyncNavigationPane()
{
    CabinetTab *tab = ActiveTab();
    IShellItem *item = NULL;

    if (!m_Navigation || !tab || !tab->Pidl)
        return;
    for (UINT i = 0; i < CAB_PLACE_COUNT; ++i)
        if (m_Places[i].Button && m_PlaceLayout.Height[i])
            InvalidateRect(m_Places[i].Button, NULL, FALSE);
    if (SUCCEEDED(SHCreateItemFromIDList(tab->Pidl, IID_PPV_ARG(IShellItem, &item))))
    {
        m_Navigation->SetItemState(item, NSTCIS_SELECTED, NSTCIS_SELECTED);
        item->Release();
    }
}

void
CCabinetWindow::ExecuteCommand(CabinetCommand command)
{
    if (!CommandEnabled(command))
        return;
    switch (command)
    {
        case CabinetCommand::Back: NavigateHistory(-1); break;
        case CabinetCommand::Forward: NavigateHistory(1); break;
        case CabinetCommand::Up: NavigateUp(); break;
        case CabinetCommand::Refresh: Refresh(); break;
        case CabinetCommand::NewItem: ShowNewMenu(); break;
        case CabinetCommand::Cut: InvokeSelectionVerb("cut"); break;
        case CabinetCommand::Copy: InvokeSelectionVerb("copy"); break;
        case CabinetCommand::Paste: InvokeBackgroundVerb("paste"); break;
        case CabinetCommand::Rename:
        {
            IShellView *view = CurrentView();
            IFolderView2 *folderView;
            if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView))))
            {
                if (FAILED(folderView->DoRename()))
                    InvokeSelectionVerb("rename");
                folderView->Release();
            }
            if (view)
                view->Release();
            break;
        }
        case CabinetCommand::Delete: InvokeSelectionVerb("delete"); break;
        case CabinetCommand::Sort: ShowSortMenu(); break;
        case CabinetCommand::View: ShowViewMenu(); break;
        case CabinetCommand::File:
        case CabinetCommand::More: ShowMoreMenu(); break;
        case CabinetCommand::Home:
        case CabinetCommand::Share:
        case CabinetCommand::ViewTab: SelectRibbon(command); break;
        case CabinetCommand::ToggleRibbon: SelectRibbon(m_RibbonPage); break;
        case CabinetCommand::CopyPath: InvokeSelectionVerb("copyaspath"); break;
        case CabinetCommand::Print: InvokeSelectionVerb("print"); break;
        case CabinetCommand::NewFolder: InvokeBackgroundVerb(CMDSTR_NEWFOLDERA); break;
        case CabinetCommand::SelectAll:
        {
            IShellView *view = CurrentView();
            IFolderView *folderView;
            if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))))
            {
                int count = 0;
                folderView->ItemCount(SVGIO_ALLVIEW, &count);
                for (int i = 0; i < count; ++i)
                    folderView->SelectItem(i, SVSI_SELECT);
                folderView->Release();
            }
            if (view)
                view->Release();
            UpdateStatus();
            break;
        }
        case CabinetCommand::Details: SetPane(!m_DetailsPane, FALSE); break;
        case CabinetCommand::Preview: SetPane(FALSE, !m_PreviewPane); break;
        case CabinetCommand::Properties:
        {
            IShellView *view = CurrentView();
            IFolderView *folderView = NULL;
            int selected = 0;
            if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))))
            {
                folderView->ItemCount(SVGIO_SELECTION, &selected);
                folderView->Release();
            }
            if (view)
                view->Release();
            if (selected)
                InvokeSelectionVerb("properties");
            else
                InvokeBackgroundVerb("properties");
            break;
        }
        case CabinetCommand::ViewDetails:
        case CabinetCommand::ViewLarge:
        {
            IShellView *view = CurrentView();
            IFolderView2 *folderView;
            if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView))))
            {
                if (command == CabinetCommand::ViewDetails)
                    folderView->SetViewModeAndIconSize(FVM_DETAILS, 16);
                else
                    folderView->SetViewModeAndIconSize(FVM_ICON, 96);
                folderView->Release();
            }
            if (view)
                view->Release();
            UpdateViewToggles();
            break;
        }
        case CabinetCommand::NewTab:
        {
            PIDLIST_ABSOLUTE home = NULL;
            if (SUCCEEDED(Cabinet_GetDefaultFolder(&home)))
            {
                AddTab(home, TRUE);
                ILFree(home);
            }
            break;
        }
        default:
            break;
    }
}

BOOL
CCabinetWindow::ChangeViewWithWheel(IShellView *view, const MSG &msg)
{
    static const struct
    {
        FOLDERVIEWMODE Mode;
        int Size;
    } Steps[] =
    {
        { FVM_DETAILS, 16 }, { FVM_LIST, 16 }, { FVM_SMALLICON, 16 },
        { FVM_SMALLICON, 18 }, { FVM_SMALLICON, 22 }, { FVM_SMALLICON, 24 },
        { FVM_ICON, 32 }, { FVM_ICON, 40 },
        { FVM_ICON, 48 }, { FVM_ICON, 64 }, { FVM_ICON, 96 },
        { FVM_ICON, 128 }, { FVM_ICON, 192 }, { FVM_ICON, 256 },
    };
    HWND viewWindow;

    if (!(GET_KEYSTATE_WPARAM(msg.wParam) & MK_CONTROL) ||
        FAILED(view->GetWindow(&viewWindow)) || !viewWindow)
    {
        m_ViewWheelDelta = 0;
        return FALSE;
    }

    POINT screen = { GET_X_LPARAM(msg.lParam), GET_Y_LPARAM(msg.lParam) };
    HWND target = WindowFromPoint(screen);
    IFolderView *folderView = NULL;
    if ((target != viewWindow && !IsChild(viewWindow, target)) ||
        FAILED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))))
    {
        m_ViewWheelDelta = 0;
        return FALSE;
    }

    IFolderView2 *zoom = NULL;
    int count = 3;
    int size = 0;
    UINT mode;
    FOLDERVIEWMODE zoomMode;
    HRESULT hr = E_NOINTERFACE;
    CabinetTab *tab = ActiveTab();
    PWSTR path;
    if (tab && tab->Pidl && SUCCEEDED(SHGetNameFromIDList(tab->Pidl, SIGDN_FILESYSPATH, &path)))
    {
        CoTaskMemFree(path);
        if (SUCCEEDED(folderView->QueryInterface(IID_PPV_ARG(IFolderView2, &zoom))))
            hr = zoom->GetViewModeAndIconSize(&zoomMode, &size);
    }
    if (SUCCEEDED(hr))
    {
        mode = zoomMode;
        count = _countof(Steps);
    }
    else
    {
        hr = folderView->GetCurrentViewMode(&mode);
    }

    BOOL handled = FALSE;
    int delta = m_ViewWheelDelta + GET_WHEEL_DELTA_WPARAM(msg.wParam);
    m_ViewWheelDelta = 0;
    if (SUCCEEDED(hr))
    {
        int notches = delta / WHEEL_DELTA;
        bool resize = count > 3 && (mode == FVM_SMALLICON || mode == FVM_ICON);
        for (int index = 0; index < count; ++index)
        {
            if ((UINT)Steps[index].Mode != mode)
                continue;
            if (resize && Steps[index].Size < size &&
                index + 1 < count && (UINT)Steps[index + 1].Mode == mode)
                continue;

            int current = index;
            if (resize && Steps[index].Size > size && notches > 0)
                --current;
            else if (resize && Steps[index].Size < size && notches < 0)
                ++current;

            int next = max(0, min(current + notches, count - 1));
            BOOL unchanged = !notches ||
                ((UINT)Steps[next].Mode == mode && (!resize || Steps[next].Size == size));
            if (unchanged)
                handled = TRUE;
            else if (count > 3 && (Steps[next].Mode == FVM_SMALLICON || Steps[next].Mode == FVM_ICON))
                handled = SUCCEEDED(zoom->SetViewModeAndIconSize(Steps[next].Mode, Steps[next].Size));
            else
                handled = SUCCEEDED(folderView->SetCurrentViewMode(Steps[next].Mode));

            if (handled)
            {
                m_ViewWheelDelta = delta % WHEEL_DELTA;
                if (!unchanged)
                    UpdateViewToggles();
            }
            break;
        }
    }
    if (zoom)
        zoom->Release();
    folderView->Release();
    return handled;
}

BOOL
CCabinetWindow::TranslateAcceleratorMessage(MSG *msg)
{
    BOOL control = GetKeyState(VK_CONTROL) < 0, alt = GetKeyState(VK_MENU) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    IShellView *view;

    if (!m_hwnd || (msg->hwnd != m_hwnd && !IsChild(m_hwnd, msg->hwnd)))
        return FALSE;
    if (msg->message == WM_KEYDOWN && control && msg->wParam == VK_F1 && m_Style == DesktopMetro)
    {
        SelectRibbon(m_RibbonPage);
        return TRUE;
    }
    if (msg->message == WM_KEYDOWN && msg->wParam == VK_F6)
    {
        CycleFocus();
        return TRUE;
    }
    if (msg->message == WM_KEYDOWN && msg->hwnd == m_SearchEdit)
    {
        if (msg->wParam == VK_ESCAPE)
        {
            SetWindowTextW(m_SearchEdit, L"");
            return TRUE;
        }
        if (msg->wParam == VK_RETURN)
        {
            StartSearch();
            return TRUE;
        }
    }
    if (msg->message == WM_KEYDOWN && (msg->hwnd == m_AddressEdit || msg->hwnd == m_SearchEdit) &&
        !(control && (msg->wParam == 'T' || msg->wParam == 'W' || msg->wParam == 'N' || msg->wParam == VK_TAB)))
        return FALSE;
    if (msg->message == WM_SYSKEYDOWN && alt)
    {
        switch (msg->wParam)
        {
            case VK_LEFT: NavigateHistory(-1); return TRUE;
            case VK_RIGHT: NavigateHistory(1); return TRUE;
            case VK_UP: NavigateUp(); return TRUE;
            case 'D':
                EditAddress();
                return TRUE;
            case 'P':
                if (shift)
                    SetPane(!m_DetailsPane, FALSE);
                else
                    SetPane(FALSE, !m_PreviewPane);
                return TRUE;
        }
    }
    if (msg->message == WM_KEYDOWN)
    {
        if (msg->wParam == VK_F5)
        {
            Refresh();
            return TRUE;
        }
        if (msg->wParam == VK_F4 || (control && msg->wParam == 'L'))
        {
            EditAddress();
            return TRUE;
        }
        if (control && (msg->wParam == 'F' || msg->wParam == 'E'))
        {
            SetFocus(m_SearchEdit);
            return TRUE;
        }
        if (control && msg->wParam == 'T')
        {
            ExecuteCommand(CabinetCommand::NewTab);
            return TRUE;
        }
        if (control && msg->wParam == 'W')
        {
            CloseTab(m_ActiveTab);
            return TRUE;
        }
        if (control && msg->wParam == VK_TAB && m_TabCount > 1)
        {
            ActivateTab((m_ActiveTab + (shift ? m_TabCount - 1 : 1)) % m_TabCount);
            return TRUE;
        }
        if (control && msg->wParam == 'N' && !shift)
        {
            CabinetTab *tab = ActiveTab();
            if (tab && tab->Pidl)
                Cabinet_OpenWindow(tab->Pidl, NULL, SW_SHOWNORMAL);
            return TRUE;
        }
        if (control && shift && msg->wParam == 'N')
        {
            ExecuteCommand(CabinetCommand::NewFolder);
            return TRUE;
        }
        if (control && shift && !alt && msg->wParam >= '1' && msg->wParam <= '8')
        {
            SelectViewMode((UINT)(msg->wParam - '1'));
            return TRUE;
        }
        if (msg->wParam == VK_BACK)
        {
            WCHAR className[32];
            if (GetClassNameW(msg->hwnd, className, _countof(className)) && !lstrcmpiW(className, WC_EDITW))
                return FALSE;

            NavigateHistory(-1);
            return TRUE;
        }
    }
    view = CurrentView();
    if (view)
    {
        if (msg->message == WM_MOUSEWHEEL && ChangeViewWithWheel(view, *msg))
        {
            view->Release();
            return TRUE;
        }
        HRESULT hr = view->TranslateAccelerator(msg);
        view->Release();
        if (hr == S_OK)
            return TRUE;
    }
    return FALSE;
}

LRESULT
CCabinetWindow::OnNotify(NMHDR *header)
{
    switch (header->code)
    {
        case NM_CUSTOMDRAW:
            if (header->hwndFrom == m_DetailsList)
            {
                NMLVCUSTOMDRAW *draw = (NMLVCUSTOMDRAW *)header;
                COLORREF window = GetSysColor(COLOR_WINDOW), text = GetSysColor(COLOR_WINDOWTEXT);
                if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                    return CDRF_NOTIFYSUBITEMDRAW;
                if (draw->nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM))
                {
                    draw->clrText = draw->iSubItem ? text :
                                    RGB((GetRValue(window) + GetRValue(text) * 2) / 3,
                                        (GetGValue(window) + GetGValue(text) * 2) / 3,
                                        (GetBValue(window) + GetBValue(text) * 2) / 3);
                    draw->clrTextBk = window;
                    return CDRF_NEWFONT;
                }
                return CDRF_DODEFAULT;
            }
            if (header->hwndFrom == m_NavBar || header->hwndFrom == m_CommandBar ||
                header->hwndFrom == m_RibbonBar || header->hwndFrom == m_RefreshBar ||
                header->hwndFrom == m_DetailsBar || header->hwndFrom == m_ViewBar)
            {
                NMTBCUSTOMDRAW *draw = (NMTBCUSTOMDRAW *)header;
                CabinetPalette palette;
                UINT id = (UINT)draw->nmcd.dwItemSpec;

                CabinetGetPalette(&palette, m_Style);
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && id >= IDC_SEPARATOR(0) && id < IDC_SEPARATOR(3))
                {
                    RECT line = draw->nmcd.rc;
                    HBRUSH brush = CreateSolidBrush(RGB(
                        GetRValue(palette.Command) + (GetRValue(palette.Text) - GetRValue(palette.Command)) * 0x28 / 255,
                        GetGValue(palette.Command) + (GetGValue(palette.Text) - GetGValue(palette.Command)) * 0x28 / 255,
                        GetBValue(palette.Command) + (GetBValue(palette.Text) - GetBValue(palette.Command)) * 0x28 / 255));
                    line.left = (line.left + line.right) / 2;
                    line.right = line.left + 1;
                    line.top = (line.top + line.bottom) / 2 - Scale(10);
                    line.bottom = line.top + Scale(20);
                    FillRect(draw->nmcd.hdc, &line, brush);
                    DeleteObject(brush);
                    return CDRF_SKIPDEFAULT;
                }
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    if (header->hwndFrom == m_NavBar && CabinetAero(m_Style) &&
                        (id == IDC_COMMAND(CabinetCommand::Back) || id == IDC_COMMAND(CabinetCommand::Forward)))
                    {
                        CabinetDrawNavigationButton(draw->nmcd.hdc, draw->nmcd.rc, draw->nmcd.uItemState,
                                                    m_Style == DesktopVista);
                        return TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET;
                    }
                    if (header->hwndFrom == m_RefreshBar || header->hwndFrom == m_RibbonBar)
                    {
                        HDC dc = draw->nmcd.hdc;
                        RECT area = draw->nmcd.rc;
                        bool file = id == IDC_COMMAND(CabinetCommand::File);
                        bool active = header->hwndFrom == m_RibbonBar && m_RibbonExpanded &&
                                      id == IDC_COMMAND(m_RibbonPage);
                        bool hot = (draw->nmcd.uItemState & (CDIS_HOT | CDIS_SELECTED)) != 0;
                        COLORREF fill = file ? (hot ? RGB(18, 123, 194) : RGB(25, 121, 202)) :
                                        hot ? RGB(225, 240, 252) : palette.Window;
                        COLORREF old = SetDCBrushColor(dc, fill);
                        FillRect(dc, &area, (HBRUSH)GetStockObject(DC_BRUSH));
                        if (active || header->hwndFrom == m_RefreshBar)
                        {
                            SetDCBrushColor(dc, active ? palette.CommandBottom : palette.BoxLine);
                            FrameRect(dc, &area, (HBRUSH)GetStockObject(DC_BRUSH));
                        }
                        SetDCBrushColor(dc, old);
                        if (header->hwndFrom == m_RibbonBar)
                        {
                            WCHAR label[64] = {};
                            TBBUTTONINFOW info = { sizeof(info), TBIF_TEXT };
                            info.pszText = label;
                            info.cchText = _countof(label);
                            SendMessageW(m_RibbonBar, TB_GETBUTTONINFOW, id, (LPARAM)&info);
                            int saved = SaveDC(dc);
                            SelectObject(dc, m_Font);
                            SetBkMode(dc, TRANSPARENT);
                            SetTextColor(dc, file ? RGB(255, 255, 255) : palette.Text);
                            DrawTextW(dc, label, -1, &area, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                            RestoreDC(dc, saved);
                            return CDRF_SKIPDEFAULT;
                        }
                        return TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET | TBCDRF_USECDCOLORS;
                    }
                    if (header->hwndFrom == m_CommandBar && m_Style == DesktopVista)
                    {
                        draw->clrText = RGB(255, 255, 255);
                        if (draw->nmcd.uItemState & (CDIS_HOT | CDIS_SELECTED))
                            CabinetGradient(draw->nmcd.hdc, draw->nmcd.rc, RGB(125, 196, 220), RGB(20, 92, 136));
                        return TBCDRF_NOBACKGROUND | TBCDRF_NOEDGES | TBCDRF_NOOFFSET | TBCDRF_USECDCOLORS;
                    }
                }
                return CabinetToolbarCustomDraw(draw, header->hwndFrom == m_NavBar ? palette.Band : palette.Command,
                                                m_Style);
            }
            break;
        case TBN_DROPDOWN:
        {
            NMTOOLBARW *toolbar = (NMTOOLBARW *)header;
            ExecuteCommand((CabinetCommand)(toolbar->iItem - IDC_COMMAND(CabinetCommand::None)));
            return TBDDRET_DEFAULT;
        }
    }
    return 0;
}

LRESULT CALLBACK
CCabinetWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    CCabinetWindow *self;

    if (msg == WM_NCCREATE)
    {
        self = (CCabinetWindow *)((CREATESTRUCTW *)lParam)->lpCreateParams;
        self->m_hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    }
    else
    {
        self = (CCabinetWindow *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    }
    if (!self)
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_NCDESTROY)
    {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        self->m_hwnd = NULL;
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return self->HandleMessage(msg, wParam, lParam);
}

LRESULT
CCabinetWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    LRESULT result = 0;

    if (DwmDefWindowProc(m_hwnd, msg, wParam, lParam, &result))
        return result;
    switch (msg)
    {
        case WM_CABINET_REUSE:
            Cabinet_DispatchReuse(this, m_hwnd, (ULONG_PTR)wParam);
            return 0;
        case WM_CREATE:
            OnCreate();
            SetWindowPos(m_hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            return 0;
        case WM_NCCALCSIZE:
            if (wParam && ClientCaption())
            {
                NCCALCSIZE_PARAMS *params = (NCCALCSIZE_PARAMS *)lParam;
                LONG top = params->rgrc[0].top;
                UINT dpi = GetDpiForWindow(m_hwnd);
                DefWindowProcW(m_hwnd, msg, wParam, lParam);
                params->rgrc[0].top = top;
                if (IsZoomed(m_hwnd))
                    params->rgrc[0].top += GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) +
                                           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
                return 0;
            }
            break;
        case WM_NCHITTEST:
        {
            LRESULT hit = DefWindowProcW(m_hwnd, msg, wParam, lParam);
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            RECT client;
            UINT dpi = GetDpiForWindow(m_hwnd);
            int border = GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            if (hit != HTCLIENT)
                return hit;
            ScreenToClient(m_hwnd, &pt);
            GetClientRect(m_hwnd, &client);
            if (ClientCaption() && !IsZoomed(m_hwnd) && pt.y < border)
            {
                if (pt.x < border * 2)
                    return HTTOPLEFT;
                if (pt.x >= client.right - border * 2)
                    return HTTOPRIGHT;
                return HTTOP;
            }
            if (pt.y < MeasureBands().TabHeight)
                return HTCAPTION;
            return HTCLIENT;
        }
        case WM_DISPLAYCHANGE:
            if (!IsIconic(m_hwnd) && !IsZoomed(m_hwnd))
                FitToMonitor(TRUE);
            break;
        case WM_DWMCOMPOSITIONCHANGED:
            ExtendFrame();
            SetWindowPos(m_hwnd, NULL, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            break;
        case WM_SIZE:
            OnSize();
            return 0;
        case WM_ERASEBKGND:
            PaintBackground((HDC)wParam);
            return 1;
        case WM_NOTIFY:
            return OnNotify((NMHDR *)lParam);
        case WM_COMMAND:
            if (LOWORD(wParam) >= IDC_PLACE(0) && LOWORD(wParam) < IDC_PLACE(CAB_PLACE_COUNT) &&
                HIWORD(wParam) == BN_CLICKED)
            {
                SelectPlace(LOWORD(wParam) - IDC_PLACE(0), GetKeyState(VK_CONTROL) < 0);
                return 0;
            }
            if (LOWORD(wParam) >= IDC_COMMAND(CabinetCommand::None) &&
                LOWORD(wParam) < IDC_COMMAND(CabinetCommand::Count) && HIWORD(wParam) == BN_CLICKED)
            {
                ExecuteCommand((CabinetCommand)(LOWORD(wParam) - IDC_COMMAND(CabinetCommand::None)));
                return 0;
            }
            break;
        case WM_DRAWITEM:
            if (wParam == IDC_COMMAND(CabinetCommand::ToggleRibbon))
            {
                DRAWITEMSTRUCT *draw = (DRAWITEMSTRUCT *)lParam;
                HDC dc = draw->hDC;
                RECT rect = draw->rcItem;
                int size = Scale(12);
                FillRect(dc, &rect, GetSysColorBrush((draw->itemState & ODS_SELECTED) ? COLOR_3DFACE : COLOR_WINDOW));
                HICON arrow = ShellFrame::CreateGlyphIcon(m_RibbonExpanded ? L"chevron_up_12_regular" :
                                                         L"chevron_down_12_regular", size, RGB(65, 76, 91));
                if (arrow)
                {
                    DrawIconEx(dc, (rect.right - size) / 2, (rect.bottom - size) / 2, arrow, size, size, 0, NULL, DI_NORMAL);
                    DestroyIcon(arrow);
                }
                if (draw->itemState & ODS_FOCUS)
                    DrawFocusRect(dc, &rect);
                return TRUE;
            }
            if (wParam >= IDC_PLACE(0) && wParam < IDC_PLACE(CAB_PLACE_COUNT))
            {
                PaintPlace(wParam - IDC_PLACE(0), (const DRAWITEMSTRUCT *)lParam);
                return TRUE;
            }
            if (((DRAWITEMSTRUCT *)lParam)->hwndItem == m_DetailsIcon)
            {
                DRAWITEMSTRUCT *draw = (DRAWITEMSTRUCT *)lParam;
                ICONINFO info;
                BITMAP bitmap;
                int size = Scale(96);
                FillRect(draw->hDC, &draw->rcItem, GetSysColorBrush(COLOR_WINDOW));
                if (m_DetailsBitmap && GetObjectW(m_DetailsBitmap, sizeof(bitmap), &bitmap))
                {
                    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
                    HDC memory = CreateCompatibleDC(draw->hDC);
                    HGDIOBJ old = SelectObject(memory, m_DetailsBitmap);
                    GdiAlphaBlend(draw->hDC, (draw->rcItem.left + draw->rcItem.right - bitmap.bmWidth) / 2,
                                  (draw->rcItem.top + draw->rcItem.bottom - bitmap.bmHeight) / 2, bitmap.bmWidth,
                                  bitmap.bmHeight, memory, 0, 0, bitmap.bmWidth, bitmap.bmHeight, blend);
                    SelectObject(memory, old);
                    DeleteDC(memory);
                }
                else if (m_DetailsIconHandle && GetIconInfo(m_DetailsIconHandle, &info))
                {
                    if (GetObjectW(info.hbmColor ? info.hbmColor : info.hbmMask, sizeof(bitmap), &bitmap))
                        size = min(size, (int)bitmap.bmWidth * 2);
                    if (info.hbmColor)
                        DeleteObject(info.hbmColor);
                    if (info.hbmMask)
                        DeleteObject(info.hbmMask);
                    DrawIconEx(draw->hDC, (draw->rcItem.left + draw->rcItem.right - size) / 2,
                               (draw->rcItem.top + draw->rcItem.bottom - size) / 2, m_DetailsIconHandle, size, size, 0,
                               NULL, DI_NORMAL);
                }
                return TRUE;
            }
            break;
        case WM_CTLCOLORSTATIC:
            if ((HWND)lParam == m_DetailsType)
            {
                COLORREF window = GetSysColor(COLOR_WINDOW), text = GetSysColor(COLOR_WINDOWTEXT);
                SetTextColor((HDC)wParam, RGB((GetRValue(window) + GetRValue(text) * 2) / 3,
                                              (GetGValue(window) + GetGValue(text) * 2) / 3,
                                              (GetBValue(window) + GetBValue(text) * 2) / 3));
                SetBkMode((HDC)wParam, TRANSPARENT);
                return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
            }
            if ((HWND)lParam == m_PreviewText || (HWND)lParam == m_PreviewHost || (HWND)lParam == m_PreviewImage ||
                (HWND)lParam == m_PreviewLabel || (HWND)lParam == m_DetailsIcon || (HWND)lParam == m_DetailsName)
            {
                SetTextColor((HDC)wParam, GetSysColor(COLOR_WINDOWTEXT));
                SetBkMode((HDC)wParam, TRANSPARENT);
                return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
            }
            break;
        case WM_CABINET_STATUS:
            UpdateStatus();
            UpdateCommands();
            UpdateDetails();
            UpdatePreview();
            return 0;
        case WM_CABINET_CHANGED:
            CancelSelectionSize();
            SetTimer(m_hwnd, IDT_CABINET_STATUS, 200, NULL);
            return 0;
        case WM_CABINET_FOCUSVIEW:
            FocusView();
            return 0;
        case WM_TIMER:
            if (wParam == IDT_CABINET_SELECTION_SIZE)
            {
                UpdateSelectionSize();
                return 0;
            }
            if (wParam == IDT_CABINET_SELECTION)
            {
                POINT position;
                if ((GetAsyncKeyState(VK_LBUTTON) < 0 || GetAsyncKeyState(VK_RBUTTON) < 0) &&
                    GetCursorPos(&position) &&
                    (position.x != m_SelectionMousePosition.x || position.y != m_SelectionMousePosition.y))
                {
                    m_SelectionMousePosition = position;
                    return 0;
                }
                KillTimer(m_hwnd, IDT_CABINET_SELECTION);
                UpdateStatus(TRUE);
                UpdateCommands();
                UpdateDetails();
                UpdatePreview();
                return 0;
            }
            if (wParam == IDT_CABINET_STATUS)
            {
                KillTimer(m_hwnd, IDT_CABINET_STATUS);
                UpdateStatus();
                return 0;
            }
            if (wParam == IDT_CABINET_SEARCH)
            {
                UpdateStatus();
                return 0;
            }
            break;
        case WM_XBUTTONUP:
            NavigateHistory(GET_XBUTTON_WPARAM(wParam) == XBUTTON1 ? -1 : 1);
            return TRUE;
        case WM_APPCOMMAND:
            switch (GET_APPCOMMAND_LPARAM(lParam))
            {
                case APPCOMMAND_BROWSER_BACKWARD:
                    NavigateHistory(-1);
                    return TRUE;
                case APPCOMMAND_BROWSER_FORWARD:
                    NavigateHistory(1);
                    return TRUE;
                case APPCOMMAND_BROWSER_REFRESH:
                    Refresh();
                    return TRUE;
                case APPCOMMAND_BROWSER_SEARCH:
                    SetFocus(m_SearchEdit);
                    return TRUE;
            }
            break;
        case WM_ACTIVATE:
            if (LOWORD(wParam) == WA_INACTIVE)
            {
                HWND focus = GetFocus();
                m_FocusSave = focus && IsChild(m_hwnd, focus) ? focus : NULL;
            }
            if (m_TabBand && m_TabBand->Window())
                InvalidateRect(m_TabBand->Window(), NULL, FALSE);
            break;
        case WM_SETFOCUS:
            RestoreFocus();
            return 0;
        case WM_THEMECHANGED:
        {
            SHELL_DESKTOP_STYLE previous = m_Style;
            m_Style = ShellDesktopStyle();
            if (m_AddressBand)
                m_AddressBand->SetStyle(m_Style);
            if (m_SearchBox)
                m_SearchBox->SetStyle(m_Style);
            if (m_Status)
                SendMessageW(m_Status, WM_THEMECHANGED, 0, 0);
            RefreshGlyphs();
            if (previous != m_Style && m_Status)
            {
                BuildCommandBar();
                ReloadNavigationRoots(TRUE);
                UpdateCommands();
                UpdateTitle(ActiveTab());
                UpdateDetails();
                HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;
                if (tree)
                    TreeView_SetItemHeight(tree, Scale(m_Style == DesktopDefault ? 26 : 20));
            }
            ExtendFrame();
            SetWindowPos(m_hwnd, NULL, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            OnSize();
            RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            break;
        }
        case WM_SYSCOLORCHANGE:
        case WM_SETTINGCHANGE:
        {
            MSG message = { m_hwnd, msg, wParam, lParam };
            EnumChildWindows(m_hwnd, ForwardToChild, (LPARAM)&message);
            if (msg == WM_SYSCOLORCHANGE || (lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet")))
                RefreshGlyphs();
            if (msg == WM_SETTINGCHANGE)
                ReloadNavigationRoots();
            break;
        }
        case WM_CLOSE:
            if (m_NavigationDepth)
            {
                m_ClosePending = TRUE;
                return 0;
            }
            SavePlacement();
            while (m_TabCount > 1)
                CloseTab(m_TabCount - 1);
            CloseTab(0);
            return 0;
        case WM_DESTROY:
            for (int i = 0; i < m_TabCount; i++)
                RevokeTab(&m_Tabs[i]);
            CancelSelectionSize();
            ClearPreview();
            if (m_ChangeNotify)
                SHChangeNotifyDeregister(m_ChangeNotify);
            m_ChangeNotify = 0;
            if (m_Navigation)
            {
                m_Navigation->Release();
                m_Navigation = NULL;
            }
            PostQuitMessage(0);
            break;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}
