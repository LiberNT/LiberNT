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
#include <libernt/dwmframe.h>
#include <limits.h>
#include <dwmapi.h>
#include <shellframe.h>
#include <propsys.h>
#include <winnetwk.h>
#include <lm.h>
#include "aero.h"

#define IDC_CABINET_NAVBAR 103
#define IDC_CABINET_COMMANDS 107
#define IDC_CABINET_STATUS 108
#define IDC_CABINET_DETAILS 109
#define IDC_CABINET_DETAILSBAR 110
#define IDC_CABINET_VIEWBAR 111
#define IDC_CABINET_AEROBAR 112
#define IDC_CABINET_AEROTOOLS 113
#define IDC_SEPARATOR(index) (0x500 + (index))
#define WM_CABINET_STATUS (WM_APP + 1)
#define WM_CABINET_CHANGED (WM_APP + 2)
#define WM_CABINET_FOCUSVIEW (WM_APP + 3)
#define WM_CABINET_PINS (WM_APP + 5)
#define WM_CABINET_DRIVES (WM_APP + 6)
#define CABINET_QUICK_ACCESS L"shell:::{679F85CB-0220-4080-B29B-5540CC05AAB6}"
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
    m_Styled(TRUE),
    m_Spec(FALSE),
    m_Aero(FALSE),
    m_NavigationAero(FALSE),
    m_LibraryStart(0),
    m_AeroBar(NULL),
    m_AeroTools(NULL),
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
    m_IconFont(NULL),
    m_StrongFont(NULL),
    m_BodyFont(NULL),
    m_CaptionFont(NULL),
    m_DetailsType(NULL),
    m_Navigation(NULL),
    m_NavigationWindow(NULL),
    m_NavigationRootCount(0),
    m_NavigationIcons(),
    m_NavigationIconImages(),
    m_NavigationIconSize(0),
    m_NavigationGlassText(),
    m_NavigationGlassTextCount(0),
    m_NavigationGlassPrinting(FALSE),
    m_PinStart(0),
    m_PinnedCount(0),
    m_LocationStart(0),
    m_DriveOffset(0),
    m_DriveCount(0),
    m_QuickAccess(TRUE),
    m_NavigationSpec(FALSE),
    m_NavigationHot(NULL),
    m_NavigationMenu(NULL),
    m_FocusSave(NULL),
    m_ViewWheelDelta(0),
    m_DetailsPane(FALSE),
    m_PreviewPane(FALSE),
    m_PreviewHandler(NULL),
    m_PreviewBitmap(NULL),
    m_PreviewPidl(NULL),
    m_WindowIcons(),
    m_DetailsIconHandle(NULL),
    m_DetailsBitmap(NULL),
    m_InHistoryNavigation(FALSE),
    m_FocusViewOnNavigate(FALSE),
    m_NavigationDepth(0),
    m_ClosePending(FALSE),
    m_ChangeNotify(0),
    m_PinNotify(0),
    m_DriveNotify(0),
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
    RevokeNavigationPinDrop();
    SignalReady();
    for (UINT i = 0; i < _countof(m_WindowIcons); i++)
    {
        if (m_WindowIcons[i])
            DestroyIcon(m_WindowIcons[i]);
    }
    CancelSelectionSize();
    ClearPreview();
    if (m_DetailsIconHandle)
        DestroyIcon(m_DetailsIconHandle);
    if (m_DetailsBitmap)
        DeleteObject(m_DetailsBitmap);
    if (m_TitleFont)
        DeleteObject(m_TitleFont);
    for (UINT i = 0; i < m_NavigationRootCount; i++)
        m_NavigationRoots[i]->Release();
    ClearNavigationIcons();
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
    if (m_IconFont)
        DeleteObject(m_IconFont);
    if (m_StrongFont)
        DeleteObject(m_StrongFont);
    if (m_BodyFont)
        DeleteObject(m_BodyFont);
    if (m_CaptionFont)
        DeleteObject(m_CaptionFont);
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

static BOOL
CabinetSpecLayout()
{
    CabinetPalette palette;

    CabinetGetPalette(&palette);
    return palette.SpecSelection;
}

void
CCabinetWindow::SelectLayout()
{
    m_Styled = IsAppThemed();
    m_Aero = m_Styled && CabinetAeroActive();
    m_Spec = m_Styled && !m_Aero && CabinetSpecLayout();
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
        L"more_horizontal_20_regular", L"panel_right_20_regular", L"image_20_regular", L"square_20_regular",
        L"grid_20_regular", L"grid_dots_20_regular", L"list_20_regular", L"text_bullet_list_ltr_20_regular",
        L"apps_list_detail_20_regular", L"text_bullet_list_square_20_regular"
    };
    static const LPCWSTR StyledGlyphs[] =
    {
        L"folder_add_16_regular", L"cut_16_regular", L"copy_16_regular", L"clipboard_paste_16_regular",
        L"rename_16_regular", L"delete_16_regular", L"arrow_sort_16_regular", L"grid_16_regular",
        L"more_horizontal_16_regular", L"panel_right_16_regular", L"image_16_regular", L"square_16_regular",
        L"grid_16_regular", L"grid_dots_16_regular", L"list_16_regular", L"text_bullet_list_ltr_16_regular",
        L"text_bullet_list_square_16_regular", L"text_bullet_list_square_16_regular"
    };
    static const LPCWSTR ViewGlyphs[] = { L"text_bullet_list_ltr_16_regular", L"grid_16_regular" };
    static const LPCWSTR DropGlyphs[] = { L"chevron_down_12_regular" };
    static const LPCWSTR PinGlyphs[] = { L"pin_16_regular" };
    static const LPCWSTR ChevronGlyphs[] = { L"chevron_right_16_regular", L"chevron_down_16_regular" };
    static const struct { int Image; ShellFrame::GlyphTone Accent; } Tones[] =
    {
        { 0, { 0x1 } },
        { 1, { 0, TRUE, { { 2.9f, 11.9f, 6.2f, 6.2f }, { 10.9f, 11.9f, 6.2f, 6.2f } } } },
        { 2, { 0x6 } },
        { 3, { 0xC } },
        { 4, { 0x1 } },
        { 6, { 0x2 } },
        { 9, { 0, FALSE, { { 11.5f, 0.0f, 8.5f, 20.0f } } } }
    };
    CabinetPalette palette;
    HIMAGELIST old[_countof(m_Images)];
    int glyph = Scale(16), command = Scale(20);

    CopyMemory(old, m_Images, sizeof(old));
    CabinetGetPalette(&palette);
    m_Images[0] = CabinetGlyphImages(NavGlyphs, _countof(NavGlyphs), glyph, palette.Glyph);
    m_Images[1] = CabinetGlyphImages(NavGlyphs, _countof(NavGlyphs), glyph, palette.GlyphDisabled);
    C_ASSERT(_countof(StyledGlyphs) == _countof(CommandGlyphs));
    if (m_Spec)
        command = glyph;
    m_Images[2] = CabinetGlyphImages(m_Spec ? StyledGlyphs : CommandGlyphs, _countof(CommandGlyphs), command,
                                     palette.Glyph);
    m_Images[3] = CabinetGlyphImages(m_Spec ? StyledGlyphs : CommandGlyphs, _countof(CommandGlyphs), command,
                                     palette.GlyphDisabled);
    for (UINT i = 0; !m_Spec && i < _countof(Tones); i++)
    {
        LPCWSTR name = CommandGlyphs[Tones[i].Image];
        HICON icon = ShellFrame::CreateGlyphIcon(name, command, palette.Glyph, palette.GlyphAccent, &Tones[i].Accent);
        HICON disabled = ShellFrame::CreateGlyphIcon(name, command, palette.GlyphDisabled,
                                                     palette.GlyphAccentDisabled, &Tones[i].Accent);

        if (icon && m_Images[2])
            ImageList_ReplaceIcon(m_Images[2], Tones[i].Image, icon);
        if (disabled && m_Images[3])
            ImageList_ReplaceIcon(m_Images[3], Tones[i].Image, disabled);
        if (icon)
            DestroyIcon(icon);
        if (disabled)
            DestroyIcon(disabled);
    }
    m_Images[4] = CabinetGlyphImages(ViewGlyphs, _countof(ViewGlyphs), glyph, palette.Glyph);
    m_Images[5] = CabinetGlyphImages(DropGlyphs, _countof(DropGlyphs), Scale(12), palette.Glyph);
    m_Images[6] = CabinetGlyphImages(DropGlyphs, _countof(DropGlyphs), Scale(12), palette.GlyphDisabled);
    m_Images[7] = CabinetGlyphImages(PinGlyphs, _countof(PinGlyphs), glyph, palette.GlyphDisabled);
    m_Images[8] = CabinetGlyphImages(ChevronGlyphs, _countof(ChevronGlyphs), glyph, palette.Glyph);
    if (m_NavBar)
    {
        SendMessageW(m_NavBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[0]);
        SendMessageW(m_NavBar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)m_Images[1]);
        SendMessageW(m_CommandBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[2]);
        SendMessageW(m_CommandBar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)m_Images[3]);
        SendMessageW(m_DetailsBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[2]);
        SendMessageW(m_DetailsBar, TB_SETDISABLEDIMAGELIST, 0, (LPARAM)m_Images[3]);
        SendMessageW(m_ViewBar, TB_SETIMAGELIST, 0, (LPARAM)m_Images[4]);
        SetViewToggleSpacing();
        ListView_SetBkColor(m_DetailsList, GetSysColor(COLOR_WINDOW));
        ListView_SetTextBkColor(m_DetailsList, GetSysColor(COLOR_WINDOW));
        ListView_SetTextColor(m_DetailsList, GetSysColor(COLOR_WINDOWTEXT));
        SetNavigationBackground(GlassNavigation() ? GlassKey() : palette.Band);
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
                                 Scale(28));
    }

    m_AddressBand = new CCabinetAddressBand();
    if (m_AddressBand->Create(m_hwnd, this, m_Font))
        m_AddressEdit = m_AddressBand->EditWindow();
    m_SearchBox = new CCabinetSearchBox();
    if (m_SearchBox->Create(m_hwnd, m_Font))
        m_SearchEdit = m_SearchBox->EditWindow();

    LoadText(IDS_CAB_NEW, text[4], _countof(text[4]));
    LoadText(IDS_CAB_CUT, text[5], _countof(text[5]));
    LoadText(IDS_CAB_COPY, text[6], _countof(text[6]));
    LoadText(IDS_CAB_PASTE, text[7], _countof(text[7]));
    LoadText(IDS_CAB_RENAME, text[8], _countof(text[8]));
    LoadText(IDS_CAB_DELETE, text[9], _countof(text[9]));
    LoadText(IDS_CAB_SORT, text[10], _countof(text[10]));
    LoadText(IDS_CAB_VIEW, text[11], _countof(text[11]));
    LoadText(IDS_CAB_MORE, text[12], _countof(text[12]));
    LoadText(IDS_CAB_DETAILS, text[13], _countof(text[13]));
    LoadText(IDS_CAB_VIEW_DETAILS, text[14], _countof(text[14]));
    LoadText(IDS_CAB_VIEW_LARGE, text[15], _countof(text[15]));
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
    }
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
    if (m_Status)
        SetWindowSubclass(m_Status, StatusProc, 0, (DWORD_PTR)this);
    {
        TBBUTTON buttons[] =
        {
            { 0, IDC_COMMAND(CabinetCommand::ViewDetails), TBSTATE_ENABLED, BTNS_CHECK, { 0 }, 0, (INT_PTR)text[14] },
            { 1, IDC_COMMAND(CabinetCommand::ViewLarge), TBSTATE_ENABLED, BTNS_CHECK, { 0 }, 0, (INT_PTR)text[15] },
        };
        m_ViewBar = CreateToolbar(m_hwnd, IDC_CABINET_VIEWBAR, m_Images[4], NULL, buttons, _countof(buttons),
                                  Scale(4));
        SetViewToggleSpacing();
    }

    m_DetailsIcon = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_OWNERDRAW,
                                    0, 0, 0, 0, m_hwnd, NULL, g_hInstance, NULL);
    m_DetailsName = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_CENTER | SS_NOPREFIX | SS_ENDELLIPSIS,
                                    0, 0, 0, 0, m_hwnd, NULL, g_hInstance, NULL);
    m_DetailsType = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | SS_CENTER | SS_NOPREFIX | SS_ENDELLIPSIS,
                                    0, 0, 0, 0, m_hwnd, NULL, g_hInstance, NULL);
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
    CreateAeroBars();
    ApplyFonts();
}

void
CCabinetWindow::CreateFonts()
{
    NONCLIENTMETRICSW metrics = { sizeof(metrics) };
    LOGFONTW icon;

    m_Font = m_TitleFont = m_IconFont = m_StrongFont = m_BodyFont = m_CaptionFont = NULL;
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0))
    {
        LOGFONTW sized = metrics.lfMessageFont;

        m_Font = CreateFontIndirectW(&metrics.lfMessageFont);
        sized.lfHeight = -Scale(14);
        m_BodyFont = CreateFontIndirectW(&sized);
        sized.lfHeight = -Scale(12);
        m_CaptionFont = CreateFontIndirectW(&sized);
        metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
        m_StrongFont = CreateFontIndirectW(&metrics.lfMessageFont);
        metrics.lfMessageFont.lfHeight = metrics.lfMessageFont.lfHeight * 4 / 3;
        metrics.lfMessageFont.lfWeight = FW_SEMIBOLD;
        m_TitleFont = CreateFontIndirectW(&metrics.lfMessageFont);
    }
    if (SystemParametersInfoW(SPI_GETICONTITLELOGFONT, sizeof(icon), &icon, 0))
        m_IconFont = CreateFontIndirectW(&icon);
}

void
CCabinetWindow::SizeDropButtons()
{
    static const struct { CabinetCommand Command; UINT Text; } Drops[] =
    {
        { CabinetCommand::NewItem, IDS_CAB_NEW }, { CabinetCommand::Sort, IDS_CAB_SORT },
        { CabinetCommand::View, IDS_CAB_VIEW }
    };
    HDC dc = GetDC(m_CommandBar);
    HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(m_CommandBar, WM_GETFONT, 0, 0));

    for (UINT i = 0; i < _countof(Drops); i++)
    {
        TBBUTTONINFOW info = { sizeof(info), TBIF_SIZE };
        WCHAR label[64];
        SIZE extent = { 0, 0 };

        LoadText(m_Spec && Drops[i].Command == CabinetCommand::NewItem ? IDS_CAB_NEW_FOLDER : Drops[i].Text, label,
                 _countof(label));
        if (m_Spec)
        {
            HGDIOBJ body = SelectObject(dc, m_BodyFont ? m_BodyFont : m_Font);

            GetTextExtentPoint32W(dc, label, lstrlenW(label), &extent);
            SelectObject(dc, body);
            info.cx = (WORD)(Scale(1 + 12 + 16 + 8) + extent.cx + Scale(12 + 1) + Scale(2));
        }
        else
        {
            GetTextExtentPoint32W(dc, label, lstrlenW(label), &extent);
            info.cx = (WORD)(Scale(10) + Scale(20) + Scale(8) + extent.cx + Scale(6) + Scale(12) + Scale(10));
        }
        SendMessageW(m_CommandBar, TB_SETBUTTONINFOW, IDC_COMMAND(Drops[i].Command), (LPARAM)&info);
    }
    SelectObject(dc, old);
    ReleaseDC(m_CommandBar, dc);
}

void
CCabinetWindow::ApplyFonts()
{
    HWND toolbars[] = { m_NavBar, m_CommandBar, m_DetailsBar, m_ViewBar };
    HWND text[] = { m_Status, m_DetailsType, m_DetailsList, m_PreviewText, m_PreviewLabel };
    HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;

    for (UINT i = 0; i < _countof(toolbars); i++)
        SendMessageW(toolbars[i], WM_SETFONT, (WPARAM)m_IconFont, FALSE);
    for (UINT i = 0; i < _countof(text); i++)
        SendMessageW(text[i], WM_SETFONT, (WPARAM)m_Font, FALSE);
    SendMessageW(m_Status, SB_SETMINHEIGHT, 0, 0);
    SendMessageW(m_DetailsName, WM_SETFONT, (WPARAM)(m_TitleFont ? m_TitleFont : m_Font), FALSE);
    if (tree)
        SendMessageW(tree, WM_SETFONT, (WPARAM)m_IconFont, FALSE);
    ApplyNavigationTitles();
    if (m_TabBand)
        m_TabBand->SetFont(m_Font);
    if (m_AddressBand)
        m_AddressBand->SetFont(m_Font);
    if (m_SearchBox)
        m_SearchBox->SetFont(m_Font);
    SendMessageW(m_AeroBar, WM_SETFONT, (WPARAM)m_Font, FALSE);
    SendMessageW(m_AeroTools, WM_SETFONT, (WPARAM)m_Font, FALSE);
    SizeDropButtons();
    for (UINT i = 0; i < _countof(toolbars); i++)
        SendMessageW(toolbars[i], TB_AUTOSIZE, 0, 0);
    SizeToolbarButtons();
}

void
CCabinetWindow::UpdateFonts()
{
    HFONT font = m_Font, title = m_TitleFont, icon = m_IconFont, strong = m_StrongFont, body = m_BodyFont;
    HFONT caption = m_CaptionFont;

    CreateFonts();
    ApplyFonts();
    if (strong)
        DeleteObject(strong);
    if (body)
        DeleteObject(body);
    if (caption)
        DeleteObject(caption);
    if (font)
        DeleteObject(font);
    if (title)
        DeleteObject(title);
    if (icon)
        DeleteObject(icon);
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
    CreateFonts();
    UpdateWindowIcon();
    SelectLayout();
    CreateBands();
    InitializeUserFolders();
    CreateNavigationPane();
    ExtendFrame();
    SendMessageW(m_hwnd, WM_CHANGEUISTATE, MAKEWPARAM(UIS_INITIALIZE, 0), 0);
}

void
CCabinetWindow::UpdateWindowIcon()
{
    static const struct { WPARAM Kind; UINT Size; } Icons[] = { { ICON_SMALL, SHGSI_SMALLICON }, { ICON_BIG, SHGSI_LARGEICON } };

    for (UINT i = 0; i < _countof(Icons); i++)
    {
        SHSTOCKICONINFO icon = { sizeof(icon) };
        HICON previous;

        if (FAILED(SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICON | Icons[i].Size, &icon)))
            continue;
        previous = m_WindowIcons[i];
        m_WindowIcons[i] = icon.hIcon;
        SendMessageW(m_hwnd, WM_SETICON, Icons[i].Kind, (LPARAM)icon.hIcon);
        if (previous)
            DestroyIcon(previous);
    }
}

void
CCabinetWindow::ExtendFrame()
{
    MARGINS margins = { 0, 0, ClientCaption() ? TabStripHeight() : 0, 0 };
    COLORREF outline = m_Aero ? DWMWA_COLOR_NONE : DWMWA_COLOR_DEFAULT;

    if (m_Spec && ClientCaption())
    {
        margins.cxLeftWidth = SidebarWidth();
        margins.cyTopHeight = AddressBottom();
    }
    if (m_Aero)
    {
        margins.cxLeftWidth = margins.cxRightWidth = margins.cyBottomHeight = Scale(CABINET_AERO_BORDER);
        margins.cyTopHeight = AddressBottom();
        SetPropW(m_hwnd, CABINET_AERO_HEAD_PROP, (HANDLE)(LONG_PTR)AddressBottom());
    }

    DwmExtendFrameIntoClientArea(m_hwnd, &margins);
    DwmSetWindowAttribute(m_hwnd, DWMWA_BORDER_COLOR, &outline, sizeof(outline));
}

BOOL
CCabinetWindow::ClientCaption()
{
    return CabinetComposedFrame();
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
CCabinetWindow::PaintSidebarHead(HDC dc)
{
    CabinetPalette palette;
    SHSTOCKICONINFO icon = { sizeof(icon) };
    WCHAR title[64];
    RECT text = { Scale(18 + 20 + 10), 0, SidebarWidth() - Scale(8), Scale(48) };
    int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(m_hwnd));
    HGDIOBJ old;

    BITMAPINFO format = { { sizeof(BITMAPINFOHEADER) } };
    COLORREF key = GlassKey();
    DWORD *bits = NULL, glass = ((DWORD)GetRValue(key) << 16) | ((DWORD)GetGValue(key) << 8) | GetBValue(key);
    int width = SidebarWidth(), height = Scale(48);
    HDC memory = CreateCompatibleDC(dc);
    HBITMAP bitmap;
    HGDIOBJ previous;
    HBRUSH fill;
    RECT head = { 0, 0, width, height };

    format.bmiHeader.biWidth = width;
    format.bmiHeader.biHeight = -height;
    format.bmiHeader.biPlanes = 1;
    format.bmiHeader.biBitCount = 32;
    bitmap = memory ? CreateDIBSection(memory, &format, DIB_RGB_COLORS, (void **)&bits, NULL, 0) : NULL;
    if (!bitmap || !bits)
    {
        if (memory)
            DeleteDC(memory);
        return;
    }
    previous = SelectObject(memory, bitmap);
    CabinetGetPalette(&palette);
    fill = CreateSolidBrush(GlassNavigation() ? key : palette.Band);
    FillRect(memory, &head, fill);
    DeleteObject(fill);
    if (SUCCEEDED(SHGetStockIconInfo(SIID_FOLDER, SHGSI_ICON | SHGSI_SMALLICON, &icon)))
    {
        DrawIconEx(memory, Scale(18) + (Scale(20) - size) / 2, (height - size) / 2, icon.hIcon, size, size, 0, NULL,
                   DI_NORMAL);
        DestroyIcon(icon.hIcon);
    }
    LoadText(IDS_CAB_TITLE, title, _countof(title));
    if (!GlassNavigation())
    {
        old = SelectObject(memory, m_StrongFont ? m_StrongFont : m_Font);
        SetBkMode(memory, TRANSPARENT);
        SetTextColor(memory, palette.Text);
        DrawTextW(memory, title, -1, &text, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(memory, old);
    }
    GdiFlush();
    for (int i = 0; i < width * height; i++)
        bits[i] = GlassNavigation() && (bits[i] & 0x00FFFFFF) == glass ? 0 : (bits[i] & 0x00FFFFFF);
    if (GlassNavigation())
        ShellFrame::ComposeGlassText(memory, title, text, m_StrongFont ? m_StrongFont : m_Font, palette.Text,
                                     DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS,
                                     ShellFrame::ThemeGlassTextContrast());
    BitBlt(dc, 0, 0, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

void
CCabinetWindow::PaintBackground(HDC dc)
{
    CabinetPalette palette;
    RECT client, clip, hit;
    struct { int Top; int Bottom; COLORREF Color; } bands[5];

    CabinetGetPalette(&palette);
    GetClientRect(m_hwnd, &client);
    if (GetClipBox(dc, &clip) == ERROR)
        clip = client;
    if (m_Aero)
    {
        PaintAero(dc);
        return;
    }
    if (m_Spec)
    {
        RECT pane = { SidebarWidth(), 0, client.right, client.bottom }, side = { 0, 0, SidebarWidth(), client.bottom };
        HBRUSH brush = CreateSolidBrush(palette.Body);

        FillRect(dc, &pane, brush);
        DeleteObject(brush);
        if (side.right)
        {
            brush = CreateSolidBrush(GlassNavigation() ? RGB(0, 0, 0) : palette.Band);
            FillRect(dc, &side, brush);
            DeleteObject(brush);
            PaintSidebarHead(dc);
        }
        if (m_Status && IsWindowVisible(m_Status))
        {
            RECT status, line;

            GetWindowRect(m_Status, &status);
            MapWindowPoints(NULL, m_hwnd, (POINT *)&status, 2);
            SetRect(&line, status.left, status.top - 1, status.right, status.top);
            brush = CreateSolidBrush(palette.BandLine);
            FillRect(dc, &line, brush);
            DeleteObject(brush);
        }
        if ((m_DetailsPane || m_PreviewPane) && !IsRectEmpty(&m_PaneRect))
        {
            RECT line = { m_PaneRect.left, m_PaneRect.top, m_PaneRect.left + 1, m_PaneRect.bottom };
            brush = CreateSolidBrush(palette.BandLine);
            FillRect(dc, &line, brush);
            DeleteObject(brush);
        }
        return;
    }
    {
        RECT glass = { 0, 0, client.right, TabStripHeight() };
        FillRect(dc, &glass, ClientCaption() ? (HBRUSH)GetStockObject(BLACK_BRUSH) : GetSysColorBrush(COLOR_3DFACE));
    }
    {
        /* The strip row is frame glass, where only pixels that carry alpha stay opaque */
        BITMAPINFO info = { { sizeof(BITMAPINFOHEADER), 1, 1, 1, 32, BI_RGB } };
        DWORD pixel = 0xFF000000 | ((DWORD)GetRValue(palette.TabBorder) << 16) |
                      ((DWORD)GetGValue(palette.TabBorder) << 8) | GetBValue(palette.TabBorder);

        StretchDIBits(dc, 0, TabStripHeight() - 1, client.right, 1, 0, 0, 1, 1, &pixel, &info, DIB_RGB_COLORS, SRCCOPY);
    }
    bands[0] = { TabStripHeight(), AddressBottom() - 1, palette.Band };
    bands[1] = { AddressBottom() - 1, AddressBottom(), palette.BandBottom };
    bands[2] = { AddressBottom(), CommandBottom() - 1, palette.Command };
    bands[3] = { CommandBottom() - 1, CommandBottom(), palette.CommandBottom };
    bands[4] = { CommandBottom(), (int)client.bottom, palette.Body };
    for (UINT i = 0; i < _countof(bands); i++)
    {
        RECT rc = { 0, bands[i].Top, client.right, bands[i].Bottom };
        HBRUSH brush = CreateSolidBrush(bands[i].Color);
        FillRect(dc, &rc, brush);
        DeleteObject(brush);
    }
    if (palette.Classic)
    {
        RECT row = { 0, TabStripHeight(), client.right, AddressBottom() }, panel = m_PanelRect;

        DrawEdge(dc, &row, EDGE_ETCHED, BF_BOTTOM);
        FillRect(dc, &panel, GetSysColorBrush(COLOR_WINDOW));
        DrawEdge(dc, &panel, EDGE_SUNKEN, BF_TOPLEFT);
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
    if (m_NavigationVisible && m_PanelRect.left > 0 && palette.PanelLine == palette.Window)
    {
        RECT line = { m_PanelRect.left, m_PanelRect.top, m_PanelRect.left + 1, m_PanelRect.bottom };
        HBRUSH brush = CreateSolidBrush(palette.BandLine);
        FillRect(dc, &line, brush);
        DeleteObject(brush);
    }
    SetRect(&hit, 0, TabStripHeight(), client.right, AddressBottom() - 1);
    if (IsAppThemed() && IntersectRect(&hit, &hit, &clip))
    {
        TRIVERTEX vertex[2] = {
            { 0, 0, (COLOR16)(GetRValue(palette.Band) << 8), (COLOR16)(GetGValue(palette.Band) << 8),
              (COLOR16)(GetBValue(palette.Band) << 8), 0xFF00 },
            { client.right, AddressBottom(), (COLOR16)(GetRValue(palette.BandShade) << 8),
              (COLOR16)(GetGValue(palette.BandShade) << 8), (COLOR16)(GetBValue(palette.BandShade) << 8), 0xFF00 } };
        GRADIENT_RECT mesh = { 0, 1 };
        int saved = SaveDC(dc);

        IntersectClipRect(dc, hit.left, hit.top, hit.right, hit.bottom);
        GdiGradientFill(dc, vertex, _countof(vertex), &mesh, 1, GRADIENT_FILL_RECT_V);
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
    if (m_Spec)
    {
        SIZE size = { 0, 0 };

        SendMessageW(m_CommandBar, TB_HIDEBUTTON, IDC_COMMAND(CabinetCommand::More), MAKELONG(TRUE, 0));
        SendMessageW(m_CommandBar, TB_HIDEBUTTON, IDC_SEPARATOR(2), MAKELONG(TRUE, 0));
        SendMessageW(m_CommandBar, TB_GETMAXSIZE, 0, (LPARAM)&size);
        if (size.cx > width)
            SendMessageW(m_CommandBar, TB_HIDEBUTTON, IDC_COMMAND(CabinetCommand::More), MAKELONG(FALSE, 0));
    }
    else
        SendMessageW(m_CommandBar, TB_HIDEBUTTON, IDC_COMMAND(CabinetCommand::More), MAKELONG(FALSE, 0));
    for (UINT i = 0; i < _countof(Order); i++)
    {
        if (m_Spec && Order[i] == IDC_SEPARATOR(2))
            continue;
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
    LONG style = GetWindowLongW(m_Status, GWL_STYLE);
    int top, bottom, left, right, pane, search, row, statusHeight;

    if (!m_TabBand || !m_TabBand->Window())
        return;
    ShowWindow(m_AeroBar, m_Aero ? SW_SHOWNA : SW_HIDE);
    ShowWindow(m_AeroTools, m_Aero ? SW_SHOWNA : SW_HIDE);
    ShowWindow(m_CommandBar, m_Aero ? SW_HIDE : SW_SHOWNA);
    ShowWindow(m_DetailsBar, m_Aero ? SW_HIDE : SW_SHOWNA);
    if (m_Aero)
    {
        OnSizeAero();
        return;
    }
    if (m_Spec)
    {
        OnSizeStyled();
        return;
    }
    GetClientRect(m_hwnd, &client);
    ShowWindow(m_TabBand->Window(), m_Styled ? SW_SHOWNA : SW_HIDE);
    MoveWindow(m_TabBand->Window(), 0, 0, max(0, (int)client.right - CaptionButtonsWidth() - Scale(8)), TabStripHeight(),
               TRUE);
    m_TabBand->SetShadeBottom(AddressBottom() - 1);
    size = ToolbarSize(m_NavBar);
    left = Scale(m_Styled ? 11 : 3);
    MoveWindow(m_NavBar, left, TabStripHeight() + Scale(8) + (Scale(32) - size.cy) / 2, size.cx, size.cy, TRUE);
    left += size.cx + Scale(m_Styled ? 14 : 6);
    search = min(Scale(300), max(Scale(140), (int)(client.right - Scale(214)) / 3));
    if (m_SearchBox->Window())
        MoveWindow(m_SearchBox->Window(), client.right - Scale(13) - search, TabStripHeight() + Scale(8), search,
                   Scale(32), TRUE);
    if (m_AddressBand->Window())
        MoveWindow(m_AddressBand->Window(), left, TabStripHeight() + Scale(8),
                   max(0, (int)client.right - Scale(13) - search - Scale(10) - left), Scale(32), TRUE);
    size = ToolbarSize(m_DetailsBar);
    row = AddressBottom() + (CommandBottom() - 1 - AddressBottom() - (int)size.cy) / 2;
    MoveWindow(m_DetailsBar, client.right - Scale(8) - size.cx, row, size.cx, size.cy, TRUE);
    right = max(0, (int)client.right - Scale(8) - (int)size.cx - Scale(16) - Scale(8));
    FitCommandBar(right);
    size = ToolbarSize(m_CommandBar);
    row = AddressBottom() + (CommandBottom() - 1 - AddressBottom() - (int)size.cy) / 2;
    MoveWindow(m_CommandBar, Scale(8), row, right, size.cy, TRUE);

    if (style & (CCS_NORESIZE | CCS_NOPARENTALIGN))
        SetWindowLongW(m_Status, GWL_STYLE, style & ~(CCS_NORESIZE | CCS_NOPARENTALIGN));
    SendMessageW(m_Status, WM_SIZE, 0, 0);
    GetWindowRect(m_Status, &status);
    statusHeight = IsWindowVisible(m_Status) ? status.bottom - status.top : 0;
    PlaceStatusParts();
    size = ToolbarSize(m_ViewBar);
    SetWindowPos(m_ViewBar, HWND_TOP, client.right - Scale(8) - size.cx,
                 client.bottom - statusHeight + (statusHeight - size.cy) / 2, size.cx, size.cy,
                 SWP_NOACTIVATE | (m_Spec && !ShowsComputer() ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    top = CommandBottom();
    bottom = client.bottom - statusHeight;
    left = 0;
    if (m_NavigationWindow)
    {
        ShowWindow(m_NavigationWindow, m_NavigationVisible ? SW_SHOW : SW_HIDE);
        if (m_NavigationVisible)
        {
            left = Scale(160);
            MoveWindow(m_NavigationWindow, Scale(2), top, Scale(154), max(0, bottom - top), TRUE);
        }
    }
    SetRect(&m_PanelRect, left ? left : -Scale(8), top, client.right, bottom);
    if (left)
        left += Scale(4);
    top += Scale(4);
    pane = m_DetailsPane || m_PreviewPane ? Scale(300) : 0;
    right = client.right - pane;
    SetRect(&m_ViewRect, left, top, max(left, right), bottom);
    SetRect(&m_PaneRect, max(left, right), top, client.right, bottom);
    PlaceBrowsers();
    PlacePanes();
    {
        RECT chrome = { 0, 0, client.right, CommandBottom() };
        RECT footer = { 0, bottom, client.right, client.bottom };
        RedrawWindow(m_hwnd, &chrome, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        RedrawWindow(m_hwnd, &footer, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
        RedrawWindow(m_hwnd, &m_PanelRect, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
        if (!IsRectEmpty(&m_PaneRect))
            RedrawWindow(m_hwnd, &m_PaneRect, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
    }
}

void
CCabinetWindow::OnSizeStyled()
{
    RECT client;
    SIZE size;
    LONG style = GetWindowLongW(m_Status, GWL_STYLE);
    int side = SidebarWidth(), tab = TabStripHeight(), head = AddressBottom(), command = CommandBottom();
    int caption = ClientCaption() ? CaptionButtonsWidth() + Scale(16) : 0, toolbarRight, search, left, right;
    int status = Scale(32), bottom, pane;

    SizeToolbarButtons();
    GetClientRect(m_hwnd, &client);
    ShowWindow(m_TabBand->Window(), tab ? SW_SHOWNA : SW_HIDE);
    if (tab)
        MoveWindow(m_TabBand->Window(), side, 0, max(0, (int)client.right - side - caption), tab, TRUE);
    m_TabBand->SetShadeBottom(head - 1);
    toolbarRight = tab ? (int)client.right - Scale(12) : (int)client.right - caption - Scale(2);
    size = ToolbarSize(m_NavBar);
    MoveWindow(m_NavBar, side + Scale(12), tab + (Scale(48) - size.cy) / 2, size.cx, size.cy, TRUE);
    left = side + Scale(12) + size.cx + Scale(8);
    search = Scale(190);
    if (m_SearchBox->Window())
        MoveWindow(m_SearchBox->Window(), toolbarRight - search, tab + Scale(8), search, Scale(32), TRUE);
    if (m_AddressBand->Window())
        MoveWindow(m_AddressBand->Window(), left, tab + Scale(8),
                   max(0, toolbarRight - search - Scale(2) - Scale(8) - left), Scale(32), TRUE);
    size = ToolbarSize(m_DetailsBar);
    MoveWindow(m_DetailsBar, client.right - Scale(12) - size.cx, head + (command - head - size.cy) / 2, size.cx, size.cy,
               TRUE);
    right = max(0, (int)client.right - Scale(12) - (int)size.cx - Scale(2) - side - Scale(12));
    FitCommandBar(right);
    size = ToolbarSize(m_CommandBar);
    MoveWindow(m_CommandBar, side + Scale(12), head + (command - head - size.cy) / 2, right, size.cy, TRUE);

    if ((style & (CCS_NORESIZE | CCS_NOPARENTALIGN)) != (CCS_NORESIZE | CCS_NOPARENTALIGN))
        SetWindowLongW(m_Status, GWL_STYLE, style | CCS_NORESIZE | CCS_NOPARENTALIGN);
    status = IsWindowVisible(m_Status) ? status : 0;
    MoveWindow(m_Status, side, client.bottom - status, max(0, (int)client.right - side), status, TRUE);
    PlaceStatusParts();
    size = ToolbarSize(m_ViewBar);
    SetWindowPos(m_ViewBar, HWND_TOP, client.right - Scale(8) - size.cx, client.bottom - status + (status - size.cy) / 2,
                 size.cx, size.cy, SWP_NOACTIVATE | (status && !ShowsComputer() ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    bottom = client.bottom - status;
    if (m_NavigationWindow)
    {
        ShowWindow(m_NavigationWindow, m_NavigationVisible ? SW_SHOW : SW_HIDE);
        if (m_NavigationVisible)
            MoveWindow(m_NavigationWindow, Scale(8), Scale(48), max(0, side - Scale(16)),
                       max(0, (int)client.bottom - Scale(48) - Scale(8)), TRUE);
    }
    SetRect(&m_PanelRect, side, command, client.right, bottom);
    pane = m_DetailsPane || m_PreviewPane ? Scale(300) : 0;
    right = client.right - pane;
    SetRect(&m_ViewRect, side, command, max(side, right), bottom);
    SetRect(&m_PaneRect, max(side, right), command, client.right, bottom);
    PlaceBrowsers();
    PlacePanes();
    RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
    RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void
CCabinetWindow::SizeToolbarButtons()
{
    static const CabinetCommand Navigation[] =
    {
        CabinetCommand::Back, CabinetCommand::Forward, CabinetCommand::Up, CabinetCommand::Refresh
    };
    TBBUTTONINFOW info = { sizeof(info), TBIF_STYLE | TBIF_SIZE };

    info.fsStyle = BTNS_CHECK | (m_Spec ? 0 : BTNS_SHOWTEXT | BTNS_AUTOSIZE);
    info.cx = (WORD)(m_Spec ? Scale(32) : 0);
    SendMessageW(m_DetailsBar, TB_SETBUTTONINFOW, IDC_COMMAND(CabinetCommand::Details), (LPARAM)&info);
    info.dwMask = TBIF_SIZE;
    info.cx = (WORD)(m_Aero ? Scale(28) : m_Spec ? Scale(34) : m_Styled ? Scale(32) : 0);
    for (UINT i = 0; i < _countof(Navigation); i++)
    {
        SendMessageW(m_NavBar, TB_SETBUTTONINFOW, IDC_COMMAND(Navigation[i]), (LPARAM)&info);
        SendMessageW(m_NavBar, TB_HIDEBUTTON, IDC_COMMAND(Navigation[i]), MAKELONG(m_Aero && i >= 2, 0));
    }
    if (!m_Spec)
    {
        TBMETRICS metrics = { sizeof(metrics), TBMF_BUTTONSPACING };

        metrics.cxButtonSpacing = m_Aero ? 0 : m_Styled ? Scale(16) : 0;
        SendMessageW(m_NavBar, TB_SETMETRICS, 0, (LPARAM)&metrics);
    }
    info.cx = (WORD)(m_Spec ? Scale(34) : 0);
    for (UINT i = (UINT)CabinetCommand::Cut; i <= (UINT)CabinetCommand::Delete; i++)
        SendMessageW(m_CommandBar, TB_SETBUTTONINFOW, IDC_COMMAND(i), (LPARAM)&info);
    SendMessageW(m_CommandBar, TB_SETBUTTONINFOW, IDC_COMMAND(CabinetCommand::More), (LPARAM)&info);
    info.cx = (WORD)Scale(m_Spec ? 15 : 9);
    for (int i = 0; i < 3; i++)
        SendMessageW(m_CommandBar, TB_SETBUTTONINFOW, IDC_SEPARATOR(i), (LPARAM)&info);
    if (!m_Spec)
    {
        if (m_Styled)
            SendMessageW(m_NavBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(m_Aero ? 28 : 32), Scale(m_Aero ? 31 : 32)));
        return;
    }
    SendMessageW(m_NavBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(34), Scale(32)));
    SendMessageW(m_CommandBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(34), Scale(32)));
    SendMessageW(m_DetailsBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(32), Scale(32)));
}

void
CCabinetWindow::PlaceStatusParts()
{
    RECT client;
    WCHAR text[64];
    SIZE extent = { 0, 0 };
    HDC dc;
    HGDIOBJ old;
    int length;

    if (!m_Status)
        return;
    dc = GetDC(m_Status);
    old = SelectObject(dc, m_Font);
    length = LOWORD(SendMessageW(m_Status, SB_GETTEXTLENGTHW, 0, 0));
    text[0] = UNICODE_NULL;
    if (length < (int)_countof(text))
        SendMessageW(m_Status, SB_GETTEXTW, 0, (LPARAM)text);
    if (m_Spec && m_CaptionFont)
        SelectObject(dc, m_CaptionFont);
    GetTextExtentPoint32W(dc, text, lstrlenW(text), &extent);
    SelectObject(dc, old);
    ReleaseDC(m_Status, dc);
    GetClientRect(m_hwnd, &client);
    {
        /* The last pane ends past the window so the theme's pane separator is not drawn before the frame */
        int parts[2] = { (int)extent.cx + (m_Spec ? Scale(18 + 16) : Scale(20)), (int)client.right + Scale(8) };
        SendMessageW(m_Status, SB_SETPARTS, _countof(parts), (LPARAM)parts);
    }
}

void
CCabinetWindow::PaintStatus(HDC target)
{
    CabinetPalette palette;
    RECT client, part;
    HDC dc;
    HBITMAP bitmap;
    HGDIOBJ oldBitmap, oldFont;
    HBRUSH brush;

    GetClientRect(m_Status, &client);
    if (IsRectEmpty(&client))
        return;
    CabinetGetPalette(&palette);
    dc = CreateCompatibleDC(target);
    bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
    oldBitmap = SelectObject(dc, bitmap);
    brush = CreateSolidBrush(palette.Body);
    FillRect(dc, &client, brush);
    DeleteObject(brush);
    oldFont = SelectObject(dc, m_CaptionFont ? m_CaptionFont : m_Font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(GetRValue(palette.Body) + (GetRValue(palette.Text) - GetRValue(palette.Body)) * 0x9E / 255,
                         GetGValue(palette.Body) + (GetGValue(palette.Text) - GetGValue(palette.Body)) * 0x9E / 255,
                         GetBValue(palette.Body) + (GetBValue(palette.Text) - GetBValue(palette.Body)) * 0x9E / 255));
    for (int index = 0; index < 2; index++)
    {
        WCHAR text[MAX_PATH] = L"";

        if (LOWORD(SendMessageW(m_Status, SB_GETTEXTLENGTHW, index, 0)) >= _countof(text) ||
            !SendMessageW(m_Status, SB_GETRECT, index, (LPARAM)&part))
            continue;
        SendMessageW(m_Status, SB_GETTEXTW, index, (LPARAM)text);
        part.left = index ? part.left : Scale(18);
        part.top = client.top;
        part.bottom = client.bottom;
        DrawTextW(dc, text, -1, &part, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(dc, oldFont);
    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

LRESULT CALLBACK
CCabinetWindow::StatusProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    CCabinetWindow *window = (CCabinetWindow *)data;

    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, StatusProc, id);
    else if (window->m_Aero && msg == WM_ERASEBKGND)
        return 1;
    else if (window->m_Aero && msg == WM_PAINT)
    {
        PAINTSTRUCT paint;

        window->PaintAeroDetails(BeginPaint(hwnd, &paint));
        EndPaint(hwnd, &paint);
        return 0;
    }
    else if (window->m_Aero && msg == WM_PRINTCLIENT)
    {
        window->PaintAeroDetails((HDC)wParam);
        return 0;
    }
    else if (window->m_Spec && msg == WM_ERASEBKGND)
        return 1;
    else if (window->m_Spec && msg == WM_PAINT)
    {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);

        if (dc)
            window->PaintStatus(dc);
        EndPaint(hwnd, &paint);
        return 0;
    }
    else if (window->m_Spec && msg == WM_PRINTCLIENT)
    {
        window->PaintStatus((HDC)wParam);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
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
    if (!m_DetailsPane || !tab || !tab->Pidl)
        return;
    view = CurrentView();
    if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folderView))))
    {
        folderView->ItemCount(SVGIO_SELECTION, &selected);
        folderView->ItemCount(SVGIO_ALLVIEW, &total);
    }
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
        if (item && selected == 1)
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
        if (item && SUCCEEDED(item->GetPropertyDescriptionList(PKEY_PropList_PreviewDetails,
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
        for (UINT i = 0; item && i < _countof(Fallback); i++)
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
    if ((m_Spec || m_Aero) && (m_TabCount > 1) != (IsWindowVisible(m_TabBand->Window()) != FALSE))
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
    ShellFrame::SetMenuGlyph(popup, 1, FALSE, L"tab_add_20_regular");
    ShellFrame::SetMenuGlyph(popup, 2, FALSE, L"window_new_16_regular");
    ShellFrame::SetMenuGlyph(popup, 3, FALSE, L"dismiss_16_regular");
    ShellFrame::SetMenuGlyph(popup, 4, FALSE, L"dismiss_square_multiple_16_regular");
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
        SetWindowPlacement(m_hwnd, &placement);
    }
    else
    {
        FitToWorkArea();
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

static NSTCSTYLE
CabinetNavigationStyle(BOOL spec)
{
    return (spec ? NSTCS_SINGLECLICKEXPAND : 0) | NSTCS_FULLROWSELECT | NSTCS_SHOWSELECTIONALWAYS | NSTCS_AUTOHSCROLL;
}

BOOL
CCabinetWindow::AppendNavigationRoot(IShellItem *item, SHCONTF flags)
{
    if (m_NavigationRootCount >= _countof(m_NavigationRoots) ||
        FAILED(m_Navigation->AppendRoot(item, flags, NSTCRS_VISIBLE, NULL)))
    {
        item->Release();
        return FALSE;
    }
    m_NavigationRoots[m_NavigationRootCount++] = item;
    return TRUE;
}

UINT
CCabinetWindow::QueryNavigationPins(IShellItem **pins, UINT limit)
{
    IShellItem *home = NULL, *item;
    IEnumShellItems *items = NULL;
    UINT count = 0;

    if (!m_QuickAccess ||
        FAILED(SHCreateItemFromParsingName(CABINET_QUICK_ACCESS, NULL, IID_PPV_ARG(IShellItem, &home))))
        return 0;
    if (SUCCEEDED(home->BindToHandler(NULL, BHID_EnumItems, IID_PPV_ARG(IEnumShellItems, &items))))
    {
        while (count < limit && items->Next(1, &item, NULL) == S_OK)
            pins[count++] = item;
        items->Release();
    }
    home->Release();
    return count;
}

UINT
CCabinetWindow::QueryNavigationDrives(IShellItem **drives, UINT limit)
{
    WCHAR root[] = L"A:\\";
    DWORD mask;
    UINT count = 0;

    for (mask = GetLogicalDrives(); mask && count < limit; mask &= mask - 1)
    {
        UINT type;
        DWORD bit = mask & (0 - mask);

        root[0] = L'A';
        while (bit > 1)
        {
            root[0]++;
            bit >>= 1;
        }
        type = GetDriveTypeW(root);
        if (m_NavigationSpec || m_NavigationAero ? type != DRIVE_FIXED && type != DRIVE_REMOVABLE && type != DRIVE_CDROM
                             : type != DRIVE_REMOVABLE)
            continue;
        if (SUCCEEDED(SHCreateItemFromParsingName(root, NULL, IID_PPV_ARG(IShellItem, &drives[count]))))
            count++;
    }
    return count;
}

void
CCabinetWindow::LoadNavigationRoots()
{
    IShellItem *item, *pins[_countof(m_NavigationRoots)];
    SHCONTF expand = m_Spec ? 0 : SHCONTF_FOLDERS;
    UINT count;

    m_QuickAccess = QuickAccessEnabled();
    m_NavigationSpec = m_Spec;
    m_NavigationAero = m_Aero;
    m_NavigationHot = NULL;
    if (m_Aero)
    {
        /* TODO: libraries are missing, their group shows the folders of the profile */
        static const struct { const KNOWNFOLDERID *Folder; BOOL Library; } Roots[] =
        {
            { &FOLDERID_Links, FALSE }, { &FOLDERID_Desktop, FALSE }, { &FOLDERID_Downloads, FALSE },
            { &FOLDERID_Recent, FALSE }, { &FOLDERID_Profile, TRUE }, { &FOLDERID_Documents, FALSE },
            { &FOLDERID_Music, FALSE }, { &FOLDERID_Pictures, FALSE }, { &FOLDERID_Videos, FALSE }
        };

        expand = 0;
        for (UINT i = 0; i < _countof(Roots); i++)
        {
            if (FAILED(SHGetKnownFolderItem(*Roots[i].Folder, KF_FLAG_CREATE, NULL, IID_PPV_ARG(IShellItem, &item))))
                continue;
            if (Roots[i].Library)
                m_LibraryStart = m_NavigationRootCount;
            AppendNavigationRoot(item, 0);
        }
    }
    else
    if (m_Spec)
    {
        if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_Profile, KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &item))))
            AppendNavigationRoot(item, 0);
    }
    else if (m_QuickAccess &&
             SUCCEEDED(SHCreateItemFromParsingName(CABINET_QUICK_ACCESS, NULL, IID_PPV_ARG(IShellItem, &item))))
    {
        AppendNavigationRoot(item, 0);
    }
    m_PinStart = m_NavigationRootCount;
    count = m_Aero ? 0 : QueryNavigationPins(pins, _countof(m_NavigationRoots) - m_NavigationRootCount - 8);
    for (UINT i = 0; i < count; i++)
        AppendNavigationRoot(pins[i], expand);
    m_PinnedCount = m_NavigationRootCount;
    m_LocationStart = m_NavigationRootCount;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_ComputerFolder, KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &item))))
        AppendNavigationRoot(item, expand);
    m_DriveOffset = m_NavigationRootCount - m_LocationStart;
    count = m_NavigationRootCount + 2 < _countof(m_NavigationRoots)
                ? QueryNavigationDrives(pins, _countof(m_NavigationRoots) - m_NavigationRootCount - 2)
                : 0;
    for (UINT i = 0; i < count; i++)
        AppendNavigationRoot(pins[i], expand);
    m_DriveCount = m_NavigationRootCount - m_LocationStart - m_DriveOffset;
    if (SUCCEEDED(SHGetKnownFolderItem(FOLDERID_NetworkFolder, KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &item))))
        AppendNavigationRoot(item, expand);
    if (m_Spec &&
        SUCCEEDED(SHGetKnownFolderItem(FOLDERID_RecycleBinFolder, KF_FLAG_DEFAULT, NULL, IID_PPV_ARG(IShellItem, &item))))
        AppendNavigationRoot(item, 0);
    ApplyNavigationTitles();
}

void
CCabinetWindow::ReloadNavigationRoots()
{
    INameSpaceTreeControl2 *control;

    if (!m_Navigation || (m_QuickAccess == QuickAccessEnabled() && m_NavigationSpec == m_Spec &&
                          m_NavigationAero == m_Aero))
        return;
    m_Navigation->RemoveAllRoots();
    for (UINT i = 0; i < m_NavigationRootCount; i++)
        m_NavigationRoots[i]->Release();
    m_NavigationRootCount = 0;
    ClearNavigationIcons();
    m_PinStart = 0;
    m_PinnedCount = 0;
    m_LocationStart = 0;
    if (SUCCEEDED(m_Navigation->QueryInterface(IID_PPV_ARG(INameSpaceTreeControl2, &control))))
    {
        control->SetControlStyle(NSTCS_SINGLECLICKEXPAND, CabinetNavigationStyle(m_Spec || m_Aero));
        control->Release();
    }
    LoadNavigationRoots();
    SyncNavigationPane();
}

void
CCabinetWindow::ReloadNavigationPins()
{
    IShellItem *pins[_countof(m_NavigationRoots)];
    SHCONTF expand = m_NavigationSpec ? 0 : SHCONTF_FOLDERS;
    UINT count, removed = m_PinnedCount - m_PinStart;

    if (!m_Navigation || m_NavigationAero)
        return;
    for (UINT i = m_PinStart; i < m_PinnedCount; i++)
    {
        m_Navigation->RemoveRoot(m_NavigationRoots[i]);
        m_NavigationRoots[i]->Release();
    }
    MoveMemory(&m_NavigationRoots[m_PinStart], &m_NavigationRoots[m_PinnedCount],
               (m_NavigationRootCount - m_PinnedCount) * sizeof(m_NavigationRoots[0]));
    m_NavigationRootCount -= removed;
    m_PinnedCount = m_PinStart;
    m_NavigationHot = NULL;
    count = QueryNavigationPins(pins, _countof(m_NavigationRoots) - m_NavigationRootCount);
    for (UINT i = 0; i < count; i++)
    {
        if (FAILED(m_Navigation->InsertRoot((int)m_PinnedCount, pins[i], expand, NSTCRS_VISIBLE, NULL)))
        {
            pins[i]->Release();
            continue;
        }
        MoveMemory(&m_NavigationRoots[m_PinnedCount + 1], &m_NavigationRoots[m_PinnedCount],
                   (m_NavigationRootCount - m_PinnedCount) * sizeof(m_NavigationRoots[0]));
        m_NavigationRoots[m_PinnedCount++] = pins[i];
        m_NavigationRootCount++;
    }
    m_LocationStart = m_PinnedCount;
    ClearNavigationIcons();
    ApplyNavigationTitles();
    SyncNavigationPane();
}

void
CCabinetWindow::ReloadNavigationDrives(IShellItem *changed)
{
    IShellItem *drives[_countof(m_NavigationRoots)];
    SHCONTF expand = m_NavigationSpec || m_NavigationAero ? 0 : SHCONTF_FOLDERS;
    UINT start = m_LocationStart + m_DriveOffset, count;

    if (!m_Navigation || start + m_DriveCount > m_NavigationRootCount)
        return;
    count = QueryNavigationDrives(drives, _countof(m_NavigationRoots) - (m_NavigationRootCount - m_DriveCount));

    /* Both lists are in letter order. The notified letter may now point to a different volume. */
    UINT index = start;
    for (UINT i = start; i < start + m_DriveCount; i++)
    {
        IShellItem *old = m_NavigationRoots[i];
        int order;
        UINT j = 0;

        if (changed && SUCCEEDED(old->Compare(changed, SICHINT_CANONICAL, &order)) && order)
        {
            for (; j < count; j++)
            {
                if (drives[j] && SUCCEEDED(old->Compare(drives[j], SICHINT_CANONICAL, &order)) && !order)
                {
                    drives[j]->Release();
                    drives[j] = NULL;
                    m_NavigationRoots[index++] = old;
                    break;
                }
            }
            if (j < count)
                continue;
        }
        m_Navigation->RemoveRoot(old);
        old->Release();
    }
    MoveMemory(&m_NavigationRoots[index], &m_NavigationRoots[start + m_DriveCount],
               (m_NavigationRootCount - start - m_DriveCount) * sizeof(m_NavigationRoots[0]));
    m_NavigationRootCount -= start + m_DriveCount - index;
    m_DriveCount = index - start;
    m_NavigationHot = NULL;
    index = start;
    for (UINT i = 0; i < count; i++)
    {
        if (!drives[i])
        {
            index++;
            continue;
        }
        if (FAILED(m_Navigation->InsertRoot((int)index, drives[i], expand, NSTCRS_VISIBLE, NULL)))
        {
            drives[i]->Release();
            continue;
        }
        MoveMemory(&m_NavigationRoots[index + 1], &m_NavigationRoots[index],
                   (m_NavigationRootCount - index) * sizeof(m_NavigationRoots[0]));
        m_NavigationRoots[index++] = drives[i];
        m_NavigationRootCount++;
        m_DriveCount++;
    }
    ClearNavigationIcons();
    ApplyNavigationTitles();
    SyncNavigationPane();
}

void
CCabinetWindow::WatchDrives()
{
    SHChangeNotifyEntry entry;
    PIDLIST_ABSOLUTE pidl = NULL;

    if (m_DriveNotify || FAILED(SHGetFolderLocation(NULL, CSIDL_DESKTOP, NULL, 0, &pidl)))
        return;
    entry.pidl = pidl;
    entry.fRecursive = TRUE;
    m_DriveNotify = SHChangeNotifyRegister(m_hwnd, SHCNRF_ShellLevel | SHCNRF_InterruptLevel | SHCNRF_NewDelivery,
                                           SHCNE_DRIVEADD | SHCNE_DRIVEREMOVED, WM_CABINET_DRIVES, 1, &entry);
    ILFree(pidl);
}

void
CCabinetWindow::WatchPins()
{
    SHChangeNotifyEntry entry;
    PIDLIST_ABSOLUTE pidl = NULL;

    if (m_PinNotify || FAILED(SHParseDisplayName(CABINET_QUICK_ACCESS, NULL, &pidl, 0, NULL)))
        return;
    entry.pidl = pidl;
    entry.fRecursive = FALSE;
    m_PinNotify = SHChangeNotifyRegister(m_hwnd, SHCNRF_ShellLevel | SHCNRF_InterruptLevel, SHCNE_UPDATEDIR,
                                         WM_CABINET_PINS, 1, &entry);
    ILFree(pidl);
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
    if (FAILED(m_Navigation->Initialize(m_hwnd, &rc, CabinetNavigationStyle(m_Spec || m_Aero))))
    {
        m_Navigation->Release();
        m_Navigation = NULL;
        return;
    }
    m_Navigation->SetTheme(L"Explorer");
    WatchDrives();
    LoadNavigationRoots();
    WatchPins();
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
        {
            SetWindowSubclass(tree, NavigationGlassProc, 0, (DWORD_PTR)this);
            RegisterNavigationPinDrop(tree);
        }
        ApplyNavigationTitles();
        CabinetGetPalette(&palette);
        SetNavigationBackground(GlassNavigation() ? GlassKey() : palette.Band);
    }
}

void
CCabinetWindow::SetNavigationBackground(COLORREF color)
{
    HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;

    CabinetPalette palette;

    CabinetGetPalette(&palette);
    if (m_Aero)
        color = CABINET_AERO_BACK;
    if (tree)
    {
        TreeView_SetBkColor(tree, color);
        TreeView_SetTextColor(tree, palette.Text);
    }
}

LRESULT CALLBACK
CCabinetWindow::NavigationGlassProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    CCabinetWindow *window = (CCabinetWindow *)data;

    UNREFERENCED_PARAMETER(id);
    if (!window->m_Spec && !window->m_Aero && window->NavigationMouse(hwnd, msg, lParam))
        return 0;
    if (msg == WM_ERASEBKGND && window->GlassNavigation())
        return 1;
    if (msg == WM_PAINT && window->GlassNavigation())
    {
        BITMAPINFO format = { { sizeof(BITMAPINFOHEADER) } };
        PAINTSTRUCT paint;
        RECT client;
        DWORD *bits = NULL, glass;
        COLORREF key = window->GlassKey();
        HDC dc = BeginPaint(hwnd, &paint), memory;
        HBITMAP bitmap;
        HGDIOBJ previous;

        if (TreeView_GetBkColor(hwnd) != key)
            TreeView_SetBkColor(hwnd, key);
        GetClientRect(hwnd, &client);
        format.bmiHeader.biWidth = max(1L, client.right);
        format.bmiHeader.biHeight = -max(1L, client.bottom);
        format.bmiHeader.biPlanes = 1;
        format.bmiHeader.biBitCount = 32;
        memory = CreateCompatibleDC(dc);
        bitmap = memory ? CreateDIBSection(memory, &format, DIB_RGB_COLORS, (void **)&bits, NULL, 0) : NULL;
        if (bitmap && bits)
        {
            glass = ((DWORD)GetRValue(key) << 16) | ((DWORD)GetGValue(key) << 8) | GetBValue(key);
            previous = SelectObject(memory, bitmap);
            window->m_NavigationGlassTextCount = 0;
            window->m_NavigationGlassPrinting = TRUE;
            SendMessageW(hwnd, WM_PRINTCLIENT, (WPARAM)memory, PRF_CLIENT | PRF_ERASEBKGND);
            window->m_NavigationGlassPrinting = FALSE;
            GdiFlush();
            for (LONG i = 0; i < format.bmiHeader.biWidth * -format.bmiHeader.biHeight; i++)
            {
                DWORD pixel = bits[i] & 0x00FFFFFF;

                bits[i] = pixel == glass ? 0 : pixel == (glass ^ 0x000001) ? 0x0F000000 :
                          pixel == (glass ^ 0x000002) ? 0x0B000000 : pixel;
            }
            UINT contrast = window->m_NavigationGlassTextCount ? ShellFrame::ThemeGlassTextContrast() : 0;

            for (UINT i = 0; i < window->m_NavigationGlassTextCount; i++)
            {
                const NavigationGlassText &op = window->m_NavigationGlassText[i];

                ShellFrame::ComposeGlassText(memory, op.Text, op.Rc, op.Font, op.Color, op.Format, contrast);
            }
            window->m_NavigationGlassTextCount = 0;
            BitBlt(dc, paint.rcPaint.left, paint.rcPaint.top, paint.rcPaint.right - paint.rcPaint.left,
                   paint.rcPaint.bottom - paint.rcPaint.top, memory, paint.rcPaint.left, paint.rcPaint.top, SRCCOPY);
            SelectObject(memory, previous);
        }
        if (bitmap)
            DeleteObject(bitmap);
        if (memory)
            DeleteDC(memory);
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, NavigationGlassProc, 0);
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

BOOL
CCabinetWindow::GlassNavigation()
{
    return m_Spec && ClientCaption() && GetPropW(m_hwnd, DWM_PROP_BACKDROP_COLOR) != NULL;
}

COLORREF
CCabinetWindow::GlassKey()
{
    ULONG_PTR key = (ULONG_PTR)GetPropW(m_hwnd, DWM_PROP_BACKDROP_COLOR);
    CabinetPalette palette;

    if (key)
        return (COLORREF)(key - 1);
    CabinetGetPalette(&palette);
    return palette.Band;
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
CCabinetWindow::ApplyViewColors(IShellView *view)
{
    IVisualProperties *visual = NULL;
    CabinetPalette palette;

    if (!view || FAILED(view->QueryInterface(IID_PPV_ARG(IVisualProperties, &visual))))
        return;
    CabinetGetPalette(&palette);
    visual->SetColor(VPCF_BACKGROUND, m_Aero ? CABINET_AERO_BACK : m_Spec ? palette.Body : CLR_DEFAULT);
    visual->SetColor(VPCF_TEXT, m_Aero ? RGB(0, 0, 0) : m_Spec ? palette.Text : CLR_DEFAULT);
    visual->Release();
}

void
CCabinetWindow::OnViewCreated(IExplorerBrowser *browser, IShellView *view)
{
    CabinetTab *tab = NULL;

    ApplyViewColors(view);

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

int
CCabinetWindow::NavigationRoot(IShellItem *item)
{
    PWSTR name = NULL, other;
    int order, found = -1;

    for (UINT index = 0; item && index < m_NavigationRootCount; index++)
    {
        if (m_NavigationRoots[index] == item ||
            (SUCCEEDED(m_NavigationRoots[index]->Compare(item, SICHINT_CANONICAL, &order)) && !order))
            return (int)index;
    }
    if (!item || FAILED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &name)))
        return -1;
    for (UINT index = 0; found < 0 && index < m_NavigationRootCount; index++)
    {
        if (SUCCEEDED(m_NavigationRoots[index]->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &other)))
        {
            if (!lstrcmpiW(name, other))
                found = (int)index;
            CoTaskMemFree(other);
        }
    }
    CoTaskMemFree(name);
    return found;
}

void
CCabinetWindow::FitToWorkArea()
{
    MONITORINFO monitor = { sizeof(monitor) };
    RECT window;

    if (!GetWindowRect(m_hwnd, &window) ||
        !GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return;

    const RECT &work = monitor.rcWork;
    const int width = min((int)(window.right - window.left), (int)(work.right - work.left));
    const int height = min((int)(window.bottom - window.top), (int)(work.bottom - work.top));
    const int x = max((int)work.left, min((int)window.left, (int)work.right - width));
    const int y = max((int)work.top, min((int)window.top, (int)work.bottom - height));

    if (x != window.left || y != window.top || width != window.right - window.left ||
        height != window.bottom - window.top)
        SetWindowPos(m_hwnd, NULL, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void
CCabinetWindow::SetViewToggleSpacing()
{
    TBMETRICS metrics = { sizeof(metrics), TBMF_BUTTONSPACING };

    if (!m_ViewBar)
        return;
    metrics.cxButtonSpacing = Scale(16);
    SendMessageW(m_ViewBar, TB_SETMETRICS, 0, (LPARAM)&metrics);
    SendMessageW(m_ViewBar, TB_AUTOSIZE, 0, 0);
}

HICON
CCabinetWindow::NavigationIcon(int index, int image)
{
    const int size = Scale(m_Aero ? 16 : 20);
    IExtractIconW *extract = NULL;
    WCHAR file[MAX_PATH];
    int location;
    UINT flags = 0;
    HICON icon = NULL;

    if (index < 0 || (UINT)index >= m_NavigationRootCount || index >= (int)_countof(m_NavigationIcons))
        return NULL;
    if (m_NavigationIconSize != size)
    {
        ClearNavigationIcons();
        m_NavigationIconSize = size;
    }
    if (m_NavigationIcons[index] && m_NavigationIconImages[index] == image)
        return m_NavigationIcons[index];
    if (SUCCEEDED(m_NavigationRoots[index]->BindToHandler(NULL, BHID_SFUIObject, IID_PPV_ARG(IExtractIconW, &extract))))
    {
        if (extract->GetIconLocation(GIL_FORSHELL, file, _countof(file), &location, &flags) == S_OK &&
            extract->Extract(file, location, &icon, NULL, MAKELONG(size, size)) != S_OK && !(flags & GIL_NOTFILENAME))
        {
            icon = NULL;
            if (FAILED(SHDefExtractIconW(file, location, flags & GIL_SIMULATEDOC, &icon, NULL, MAKELONG(size, size))))
                icon = NULL;
        }
        extract->Release();
    }
    if (!icon)
        return NULL;
    if (m_NavigationIcons[index])
        DestroyIcon(m_NavigationIcons[index]);
    m_NavigationIcons[index] = icon;
    m_NavigationIconImages[index] = image;
    return icon;
}

void
CCabinetWindow::ClearNavigationIcons()
{
    for (UINT i = 0; i < _countof(m_NavigationIcons); i++)
    {
        if (m_NavigationIcons[i])
            DestroyIcon(m_NavigationIcons[i]);
        m_NavigationIcons[i] = NULL;
    }
}

void
CCabinetWindow::ApplyNavigationTitles()
{
    HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;
    HTREEITEM item = tree ? TreeView_GetRoot(tree) : NULL;

    if (tree)
    {
        LONG style = GetWindowLongW(tree, GWL_STYLE);

        SetWindowLongW(tree, GWL_STYLE, m_Aero ? style | TVS_NONEVENHEIGHT : style & ~TVS_NONEVENHEIGHT);
        TreeView_SetItemHeight(tree, Scale(m_Aero ? 21 : m_Spec ? 36 : 32));
    }
    for (UINT index = 0; item; index++, item = TreeView_GetNextSibling(tree, item))
    {
        TVITEMEXW data = { TVIF_INTEGRAL };

        data.hItem = item;
        if (m_Aero)
            data.iIntegral = index && NavigationGroup(index) ? 2 : 1;
        else if (m_Spec)
            data.iIntegral = (index == 1 && m_PinnedCount > 1) || index == m_LocationStart ? 2 : 1;
        else
            data.iIntegral = NavigationDivider(index) ? 2 : 1;
        SendMessageW(tree, TVM_SETITEMW, 0, (LPARAM)&data);
    }
}

BOOL
CCabinetWindow::DrawNavigationItem(HDC dc, const RECT &rc, const NSTCCUSTOMDRAW *item)
{
    CabinetPalette palette;
    COLORREF back, plateColor;
    RECT plate = rc, title, label;
    HWND tree;
    WCHAR text[64];
    int index, size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForWindow(m_hwnd)), amount;
    BOOL scheme;
    HICON icon;

    if (m_Aero)
        return DrawAeroNavigationItem(dc, rc, item);
    if (!m_Spec)
        return DrawPlainNavigationItem(dc, rc, item);
    if (!item || item->iLevel)
        return FALSE;
    index = NavigationRoot(item->psi);
    tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;
    CabinetGetPalette(&palette);
    back = tree ? TreeView_GetBkColor(tree) : palette.Band;
    {
        HBRUSH brush = CreateSolidBrush(back);
        FillRect(dc, &rc, brush);
        DeleteObject(brush);
    }
    SetBkMode(dc, TRANSPARENT);
    if (plate.bottom - plate.top > Scale(36))
    {
        SetRect(&title, rc.left + Scale(10), rc.top + Scale(14), rc.right - Scale(10), rc.top + Scale(14 + 16));
        LoadText(index >= (int)m_LocationStart ? IDS_CAB_LOCATION : IDS_CAB_PINNED, text, _countof(text));
        NavigationText(dc, text, title, m_CaptionFont ? m_CaptionFont : m_Font, palette.TextTertiary,
                       DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
        plate.top += Scale(36);
    }
    plate.bottom = plate.top + Scale(34);
    amount = (item->uItemState & CDIS_SELECTED) || (item->nstcis & NSTCIS_SELECTED) ? 0x0F :
             (item->uItemState & CDIS_HOT) ? 0x0B : 0;
    scheme = amount == 0x0F && palette.SchemeSelection;
    if (scheme)
    {
        CabinetFillRound(dc, plate, Scale(5), palette.Selection);
    }
    else if (amount)
    {
        if (GlassNavigation())
            plateColor = back ^ (amount == 0x0F ? 0x010000 : 0x020000);
        else
            plateColor = RGB((GetRValue(back) * (255 - amount) + GetRValue(palette.Text) * amount) / 255,
                             (GetGValue(back) * (255 - amount) + GetGValue(palette.Text) * amount) / 255,
                             (GetBValue(back) * (255 - amount) + GetBValue(palette.Text) * amount) / 255);
        CabinetFillRound(dc, plate, Scale(5), plateColor);
    }
    if (amount == 0x0F && !scheme)
    {
        RECT bar = { plate.left, (plate.top + plate.bottom) / 2 - Scale(8), plate.left + Scale(3),
                     (plate.top + plate.bottom) / 2 + Scale(8) };
        HBRUSH brush = CreateSolidBrush(palette.GlyphAccent);

        FillRect(dc, &bar, brush);
        DeleteObject(brush);
    }
    if ((icon = NavigationIcon(index, item->iImage)) != NULL)
        DrawIconEx(dc, plate.left + Scale(10), (plate.top + plate.bottom - Scale(20)) / 2, icon, Scale(20), Scale(20), 0,
                   NULL, DI_NORMAL);
    else if (item->himl && item->iImage >= 0)
        ImageList_Draw(item->himl, item->iImage, dc, plate.left + Scale(10) + (Scale(20) - size) / 2,
                       (plate.top + plate.bottom - size) / 2, ILD_TRANSPARENT);
    SetRect(&label, plate.left + Scale(10 + 20 + 10), plate.top, plate.right - Scale(8), plate.bottom);
    if (index == 0)
        LoadText(IDS_CAB_HOME, text, _countof(text));
    else
        StringCchCopyW(text, _countof(text), item->pszText ? item->pszText : L"");
    NavigationText(dc, text, label, m_BodyFont ? m_BodyFont : m_Font, scheme ? palette.SelectionText : palette.Text,
                   DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    if ((item->uItemState & CDIS_FOCUS) && tree && GetFocus() == tree &&
        !(SendMessageW(m_hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
        DrawFocusRect(dc, &plate);
    return TRUE;
}

void
CCabinetWindow::NavigationText(HDC dc, LPCWSTR text, const RECT &rc, HFONT font, COLORREF color, UINT format)
{
    HGDIOBJ old;
    RECT box = rc;

    if (m_NavigationGlassPrinting && m_NavigationGlassTextCount < _countof(m_NavigationGlassText))
    {
        NavigationGlassText &op = m_NavigationGlassText[m_NavigationGlassTextCount++];

        StringCchCopyW(op.Text, _countof(op.Text), text);
        op.Rc = rc;
        op.Font = font;
        op.Color = color;
        op.Format = format;
        return;
    }
    old = SelectObject(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, text, -1, &box, format | DT_NOPREFIX);
    SelectObject(dc, old);
}

BOOL
CCabinetWindow::DrawPlainNavigationItem(HDC dc, const RECT &rc, const NSTCCUSTOMDRAW *item)
{
    HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;
    TVHITTESTINFO hit = { { 0, rc.bottom - 1 } };
    TVITEMEXW data = { TVIF_CHILDREN | TVIF_INTEGRAL };
    CabinetPalette palette;
    COLORREF back, ink, fill;
    RECT client, row, label;
    HBRUSH brush;
    int x, cx, cy, height, index, size = Scale(16);
    UINT amount;
    BOOL selected, hot, scheme;

    if (!tree || !item)
        return FALSE;
    data.hItem = TreeView_HitTest(tree, &hit);
    if (!data.hItem || !TreeView_GetItem(tree, &data))
        return FALSE;
    CabinetGetPalette(&palette);
    back = TreeView_GetBkColor(tree);
    if (back == CLR_NONE)
        back = GetSysColor(COLOR_WINDOW);
    ink = TreeView_GetTextColor(tree);
    if (ink == CLR_NONE)
        ink = GetSysColor(COLOR_WINDOWTEXT);
    GetClientRect(tree, &client);
    SetRect(&row, client.left, rc.top, client.right, rc.bottom);
    brush = CreateSolidBrush(back);
    FillRect(dc, &row, brush);
    DeleteObject(brush);
    height = TreeView_GetItemHeight(tree);
    if (data.iIntegral > 1)
    {
        RECT line = { row.left + Scale(8), row.top + height / 2, row.right - Scale(8),
                      row.top + height / 2 + max(1, Scale(1)) };

        brush = CreateSolidBrush(palette.BandLine);
        FillRect(dc, &line, brush);
        DeleteObject(brush);
        row.top = row.bottom - height;
    }
    selected = (item->uItemState & CDIS_SELECTED) || (item->nstcis & NSTCIS_SELECTED);
    hot = data.hItem == m_NavigationHot;
    amount = selected && hot ? 0x2C : selected ? (GetFocus() == tree ? 0x24 : 0x1C) : hot ? 0x14 : 0;
    scheme = selected && palette.SchemeSelection;
    fill = scheme ? palette.Selection :
           RGB(GetRValue(back) + ((int)GetRValue(ink) - (int)GetRValue(back)) * (int)amount / 255,
               GetGValue(back) + ((int)GetGValue(ink) - (int)GetGValue(back)) * (int)amount / 255,
               GetBValue(back) + ((int)GetBValue(ink) - (int)GetBValue(back)) * (int)amount / 255);
    if (amount)
        CabinetFillRound(dc, row, Scale(4), fill);
    if (scheme)
        ink = palette.SelectionText;
    SetBkMode(dc, TRANSPARENT);
    x = row.left + item->iLevel * Scale(16);
    if (data.cChildren && m_Images[8])
        ImageList_Draw(m_Images[8], (item->nstcis & NSTCIS_EXPANDED) ? 1 : 0, dc, x + Scale(6),
                       (row.top + row.bottom - size) / 2, ILD_TRANSPARENT);
    if (item->himl && item->iImage >= 0 && ImageList_GetIconSize(item->himl, &cx, &cy))
        ImageList_Draw(item->himl, item->iImage, dc, x + Scale(32) + (size - cx) / 2, (row.top + row.bottom - cy) / 2,
                       ILD_TRANSPARENT);
    SetRect(&label, x + Scale(53), row.top, row.right - Scale(8), row.bottom);
    index = item->iLevel ? -1 : NavigationRoot(item->psi);
    if (index >= (int)m_PinStart && index < (int)m_PinnedCount && m_Images[7])
    {
        ImageList_Draw(m_Images[7], 0, dc, row.right - size, (row.top + row.bottom - size) / 2, ILD_TRANSPARENT);
        label.right = row.right - size - Scale(4);
    }
    NavigationText(dc, item->pszText ? item->pszText : L"", label, (HFONT)SendMessageW(tree, WM_GETFONT, 0, 0), ink,
                   DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    if ((item->uItemState & CDIS_FOCUS) && GetFocus() == tree &&
        !(SendMessageW(m_hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
        DrawFocusRect(dc, &row);
    return TRUE;
}

void
CCabinetWindow::SetNavigationHot(HWND tree, HTREEITEM item)
{
    RECT rc;

    if (item == m_NavigationHot)
        return;
    if (m_NavigationHot && TreeView_GetItemRect(tree, m_NavigationHot, &rc, FALSE))
        InvalidateRect(tree, &rc, FALSE);
    m_NavigationHot = item;
    if (item && TreeView_GetItemRect(tree, item, &rc, FALSE))
        InvalidateRect(tree, &rc, FALSE);
}

BOOL
CCabinetWindow::NavigationMouse(HWND tree, UINT msg, LPARAM lParam)
{
    TVHITTESTINFO hit = { { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) } };
    TVITEMEXW data = { TVIF_CHILDREN | TVIF_INTEGRAL };
    HTREEITEM parent;
    RECT row;
    int left;

    if (msg == WM_MOUSELEAVE)
        SetNavigationHot(tree, NULL);
    if (msg != WM_MOUSEMOVE && msg != WM_LBUTTONDOWN && msg != WM_LBUTTONDBLCLK && msg != WM_RBUTTONDOWN)
        return FALSE;
    data.hItem = TreeView_HitTest(tree, &hit);
    if (!data.hItem || !TreeView_GetItemRect(tree, data.hItem, &row, FALSE) || !TreeView_GetItem(tree, &data))
    {
        if (msg == WM_MOUSEMOVE)
            SetNavigationHot(tree, NULL);
        return FALSE;
    }
    if (data.iIntegral > 1)
        row.top = row.bottom - TreeView_GetItemHeight(tree);
    if (msg == WM_MOUSEMOVE)
    {
        TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, tree, 0 };

        SetNavigationHot(tree, hit.pt.y >= row.top ? data.hItem : NULL);
        TrackMouseEvent(&track);
        return FALSE;
    }
    if (hit.pt.y < row.top)
        return TRUE;
    if (msg == WM_RBUTTONDOWN)
        return FALSE;
    left = 0;
    for (parent = TreeView_GetParent(tree, data.hItem); parent; parent = TreeView_GetParent(tree, parent))
        left += Scale(16);
    if (data.cChildren && hit.pt.x >= left && hit.pt.x < left + Scale(28))
    {
        TreeView_Expand(tree, data.hItem, TVE_TOGGLE);
        return TRUE;
    }
    return FALSE;
}

void
CCabinetWindow::ShowNavigationMenu(IShellItem *item)
{
    IContextMenu *menu = NULL;
    HMENU popup;
    POINT point;
    UINT command = 0;
    WCHAR verb[32];

    if (!item || FAILED(item->BindToHandler(NULL, BHID_SFUIObject, IID_PPV_ARG(IContextMenu, &menu))))
        return;
    popup = CreatePopupMenu();
    GetCursorPos(&point);
    if (popup && SUCCEEDED(menu->QueryContextMenu(popup, 0, 1, 0x7FFF, CMF_NORMAL)))
    {
        if (FAILED(menu->QueryInterface(IID_PPV_ARG(IContextMenu3, &m_NavigationMenu))))
            m_NavigationMenu = NULL;
        command = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, m_hwnd, NULL);
        if (m_NavigationMenu)
            m_NavigationMenu->Release();
        m_NavigationMenu = NULL;
    }
    if (command)
    {
        verb[0] = UNICODE_NULL;
        if (FAILED(menu->GetCommandString(command - 1, GCS_VERBW, NULL, (LPSTR)verb, _countof(verb))))
            verb[0] = UNICODE_NULL;
        if (!lstrcmpiW(verb, L"open") || !lstrcmpiW(verb, L"explore"))
        {
            OnNavigationItem(item, FALSE);
        }
        else
        {
            CMINVOKECOMMANDINFOEX info = { sizeof(info) };

            info.fMask = CMIC_MASK_UNICODE | CMIC_MASK_PTINVOKE;
            info.hwnd = m_hwnd;
            info.lpVerb = MAKEINTRESOURCEA(command - 1);
            info.lpVerbW = MAKEINTRESOURCEW(command - 1);
            info.nShow = SW_SHOWNORMAL;
            info.ptInvoke = point;
            menu->InvokeCommand((LPCMINVOKECOMMANDINFO)&info);
        }
    }
    if (popup)
        DestroyMenu(popup);
    menu->Release();
}

void
CCabinetWindow::OnNavigationItem(IShellItem *item, BOOL newTab)
{
    PIDLIST_ABSOLUTE pidl = NULL, home = NULL, target = NULL;
    PWSTR name = NULL;

    if (FAILED(SHGetIDListFromObject(item, &pidl)))
        return;
    if (SUCCEEDED(SHParseDisplayName(CABINET_QUICK_ACCESS, NULL, &home, 0, NULL)) && ILIsParent(home, pidl, FALSE) &&
        SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &name)) &&
        SUCCEEDED(SHParseDisplayName(name, NULL, &target, 0, NULL)))
    {
        ILFree(pidl);
        pidl = target;
    }
    CoTaskMemFree(name);
    ILFree(home);
    if (newTab && m_Styled)
        AddTab(pidl, FALSE);
    else if (newTab)
        Cabinet_OpenWindow(pidl, NULL, SW_SHOWNORMAL);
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
    if (m_Aero && CabinetIsComputer(tab->Pidl))
        LoadText(IDS_CAB_COMPUTER, tab->Title, _countof(tab->Title));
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
        StringCchPrintfW(title, _countof(title), m_Aero ? L"%s" : format, tab->Title);
        SetWindowTextW(m_hwnd, title);
        LoadText(IDS_CAB_SEARCH_IN, format, _countof(format));
        StringCchPrintfW(cue, _countof(cue), format, folder);
        m_SearchBox->SetCue(cue);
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
    int size = 0, glyph = 7;

    if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView))))
    {
        folderView->GetViewModeAndIconSize(&mode, &size);
        folderView->Release();
    }
    if (view)
        view->Release();
    switch (mode)
    {
        case FVM_ICON:
        case FVM_THUMBNAIL:
        case FVM_THUMBSTRIP:
            glyph = size >= 256 ? 10 : size >= 96 ? 11 : 12;
            break;
        case FVM_SMALLICON: glyph = 13; break;
        case FVM_LIST: glyph = 14; break;
        case FVM_DETAILS: glyph = 15; break;
        case FVM_TILE: glyph = 16; break;
        case FVM_CONTENT: glyph = 17; break;
        default: break;
    }
    if (SendMessageW(m_CommandBar, TB_GETBITMAP, IDC_COMMAND(CabinetCommand::View), 0) != glyph)
        SendMessageW(m_CommandBar, TB_CHANGEBITMAP, IDC_COMMAND(CabinetCommand::View), glyph);
    SendMessageW(m_ViewBar, TB_CHECKBUTTON, IDC_COMMAND(CabinetCommand::ViewDetails), MAKELONG(mode == FVM_DETAILS, 0));
    SendMessageW(m_ViewBar, TB_CHECKBUTTON, IDC_COMMAND(CabinetCommand::ViewLarge),
                 MAKELONG(mode == FVM_ICON && size >= 96, 0));
    if (m_Spec &&
        (ShowsComputer() ? IsWindowVisible(m_ViewBar) : (!IsWindowVisible(m_ViewBar) && IsWindowVisible(m_Status))))
        OnSize();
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
    if (generation == m_SelectionSizeGeneration && m_DetailsPane)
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
    PlaceStatusParts();
    SendMessageW(m_Status, SB_SETTEXTW, 1, (LPARAM)selection);
    if (m_Aero)
    {
        SizeAeroBars();
        InvalidateRect(m_Status, NULL, FALSE);
    }
    UpdateViewToggles();
}

void
CCabinetWindow::UpdateCommands()
{
    static const CabinetCommand Commands[] =
    {
        CabinetCommand::Back, CabinetCommand::Forward, CabinetCommand::Up, CabinetCommand::NewItem,
        CabinetCommand::Cut, CabinetCommand::Copy, CabinetCommand::Paste, CabinetCommand::Rename,
        CabinetCommand::Delete, CabinetCommand::Sort, CabinetCommand::View
    };

    for (UINT i = 0; i < _countof(Commands); i++)
    {
        HWND bar = Commands[i] <= CabinetCommand::Up ? m_NavBar : m_CommandBar;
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
        case CabinetCommand::NewItem:
        {
            IShellItem *folder = NULL;
            SFGAOF attributes = 0;

            if (!tab || !tab->Pidl || FAILED(SHCreateItemFromIDList(tab->Pidl, IID_PPV_ARG(IShellItem, &folder))))
                return FALSE;
            if (FAILED(folder->GetAttributes(SFGAO_FILESYSTEM, &attributes)))
                attributes = 0;
            folder->Release();
            return (attributes & SFGAO_FILESYSTEM) != 0;
        }
        case CabinetCommand::Cut:
        case CabinetCommand::Copy:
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
        case CabinetCommand::Sort:
        case CabinetCommand::View:
            return !ShowsComputer();
        default:
            return TRUE;
    }
}

BOOL
CCabinetWindow::ShowsComputer()
{
    CabinetTab *tab = ActiveTab();
    PIDLIST_ABSOLUTE computer = NULL;
    BOOL result;

    if (!tab || !tab->Pidl || FAILED(Cabinet_GetDefaultFolder(&computer)) || !computer)
        return FALSE;
    result = ILIsEqual(tab->Pidl, computer);
    ILFree(computer);
    return result;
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

    if (m_Aero)
    {
        if (command != CabinetCommand::View)
            command = CabinetCommand::More;
        bar = command == CabinetCommand::View ? m_AeroTools : m_AeroBar;
        SendMessageW(bar, TB_GETRECT, IDC_COMMAND(command), (LPARAM)&rc);
        MapWindowPoints(bar, NULL, (POINT *)&rc, 2);
        return rc;
    }
    if (!SendMessageW(bar, TB_GETRECT, IDC_COMMAND(command), (LPARAM)&rc) || IsRectEmpty(&rc) ||
        (SendMessageW(bar, TB_GETSTATE, IDC_COMMAND(command), 0) & TBSTATE_HIDDEN))
    {
        bar = m_CommandBar;
        SetRectEmpty(&rc);
        SendMessageW(bar, TB_GETRECT, IDC_COMMAND(CabinetCommand::More), (LPARAM)&rc);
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
    ShellFrame::SetMenuGlyph(popup, 100, FALSE, L"arrow_sort_up_16_regular");
    ShellFrame::SetMenuGlyph(popup, 101, FALSE, L"arrow_sort_down_16_regular");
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

static const struct { UINT Text; FOLDERVIEWMODE Mode; int Size; LPCWSTR Glyph; } CabinetViewModes[] =
{
    { IDS_CAB_VIEW_XLARGE, FVM_ICON, 256, L"image_16_regular" },
    { IDS_CAB_VIEW_LARGE, FVM_ICON, 96, L"square_16_regular" },
    { IDS_CAB_VIEW_MEDIUM, FVM_ICON, 48, L"grid_16_regular" },
    { IDS_CAB_VIEW_SMALL, FVM_SMALLICON, 16, L"grid_dots_16_regular" },
    { IDS_CAB_VIEW_LIST, FVM_LIST, 16, L"list_16_regular" },
    { IDS_CAB_VIEW_DETAILS, FVM_DETAILS, 16, L"text_bullet_list_ltr_16_regular" },
    { IDS_CAB_VIEW_TILES, FVM_TILE, 48, L"apps_list_detail_20_regular" },
    { IDS_CAB_VIEW_CONTENT, FVM_CONTENT, 32, L"text_bullet_list_square_16_regular" },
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
        ShellFrame::SetMenuGlyph(popup, 1 + i, FALSE, CabinetViewModes[i].Glyph);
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
        ShellFrame::SetMenuGlyph(show, 50, FALSE, L"panel_left_16_regular");
        ShellFrame::SetMenuGlyph(show, 51, FALSE, L"panel_right_16_regular");
        ShellFrame::SetMenuGlyph(show, 55, FALSE, L"preview_link_16_regular");
        ShellFrame::SetMenuGlyph(show, 52, FALSE, L"checkbox_checked_16_regular");
        ShellFrame::SetMenuGlyph(show, 53, FALSE, L"document_16_regular");
        ShellFrame::SetMenuGlyph(show, 54, FALSE, L"eye_off_16_regular");
        AppendMenuW(popup, MF_SEPARATOR, 0, NULL);
        LoadText(IDS_CAB_SHOW, text, _countof(text));
        AppendMenuW(popup, MF_POPUP, (UINT_PTR)show, text);
        ShellFrame::SetMenuGlyph(popup, GetMenuItemCount(popup) - 1, TRUE, L"eye_16_regular");
        if (m_Spec || m_Aero)
        {
            LoadText(IDS_CAB_OPTIONS, text, _countof(text));
            AppendMenuW(popup, MF_STRING, 60, text);
            ShellFrame::SetMenuGlyph(popup, 60, FALSE, L"settings_16_regular");
        }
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
    else if (command == 60)
        ShellExecuteW(m_hwnd, NULL, L"rundll32.exe", L"shell32.dll,Options_RunDLL 0", NULL, SW_SHOWNORMAL);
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

    static const struct { CabinetCommand Command; UINT Text; LPCWSTR Glyph; } Hidden[] =
    {
        { CabinetCommand::NewItem, IDS_CAB_NEW, L"add_circle_16_regular" },
        { CabinetCommand::Cut, IDS_CAB_CUT, L"cut_16_regular" },
        { CabinetCommand::Copy, IDS_CAB_COPY, L"copy_16_regular" },
        { CabinetCommand::Paste, IDS_CAB_PASTE, L"clipboard_paste_16_regular" },
        { CabinetCommand::Rename, IDS_CAB_RENAME, L"rename_16_regular" },
        { CabinetCommand::Delete, IDS_CAB_DELETE, L"delete_16_regular" },
        { CabinetCommand::Sort, IDS_CAB_SORT, L"arrow_sort_16_regular" },
        { CabinetCommand::View, IDS_CAB_VIEW, L"grid_16_regular" },
    };
    BOOL any = FALSE;

    for (UINT i = 0; i < _countof(Hidden); i++)
    {
        if (!m_Aero && !SendMessageW(m_CommandBar, TB_ISBUTTONHIDDEN, IDC_COMMAND(Hidden[i].Command), 0))
            continue;
        LoadText(Hidden[i].Text, text, _countof(text));
        AppendMenuW(popup, MF_STRING | (CommandEnabled(Hidden[i].Command) ? 0 : MF_GRAYED),
                    100 + (UINT)Hidden[i].Command, text);
        ShellFrame::SetMenuGlyph(popup, 100 + (UINT)Hidden[i].Command, FALSE, Hidden[i].Glyph);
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
    ShellFrame::SetMenuGlyph(popup, 1, FALSE, L"select_all_on_16_regular");
    ShellFrame::SetMenuGlyph(popup, 2, FALSE, L"select_all_off_16_regular");
    ShellFrame::SetMenuGlyph(popup, 3, FALSE, L"arrow_swap_16_regular");
    ShellFrame::SetMenuGlyph(popup, 4, FALSE, L"wrench_16_regular");
    ShellFrame::SetMenuGlyph(popup, 5, FALSE, L"settings_16_regular");
    command = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, anchor.left, anchor.bottom,
                               m_hwnd, NULL);
    DestroyMenu(popup);
    if (view)
        view->QueryInterface(IID_PPV_ARG(IFolderView2, &folderView));
    switch (command)
    {
        case 1:
            if (folderView)
            {
                int count = 0;
                folderView->ItemCount(SVGIO_ALLVIEW, &count);
                for (int i = 0; i < count; i++)
                    folderView->SelectItem(i, SVSI_SELECT);
            }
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

BOOL
CCabinetWindow::SelectNavigationParent(IShellItem *item)
{
    IShellItem *parent = NULL;
    BOOL found = FALSE;

    item->AddRef();
    while (!found && SUCCEEDED(item->GetParent(&parent)) && parent)
    {
        NSTCITEMSTATE state = NSTCIS_NONE;

        item->Release();
        item = parent;
        parent = NULL;
        found = SUCCEEDED(m_Navigation->GetItemState(item, NSTCIS_SELECTED, &state)) &&
                SUCCEEDED(m_Navigation->SetItemState(item, NSTCIS_SELECTED, NSTCIS_SELECTED));
    }
    item->Release();
    return found;
}

void
CCabinetWindow::SyncNavigationPane()
{
    CabinetTab *tab = ActiveTab();
    IShellItem *item = NULL;

    if (!m_Navigation || !tab || !tab->Pidl)
        return;
    if (SUCCEEDED(SHCreateItemFromIDList(tab->Pidl, IID_PPV_ARG(IShellItem, &item))))
    {
        int index = NavigationRoot(item);

        if (index >= 0)
        {
            HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;
            HTREEITEM first = tree ? TreeView_GetFirstVisible(tree) : NULL;

            m_Navigation->SetItemState(m_NavigationRoots[index], NSTCIS_SELECTED, NSTCIS_SELECTED);
            if (first && TreeView_GetFirstVisible(tree) != first)
                TreeView_Select(tree, first, TVGN_FIRSTVISIBLE);
        }
        else if (!m_Aero || !SelectNavigationParent(item))
        {
            IShellItemArray *selected = NULL;
            IShellItem *current = NULL;

            if (SUCCEEDED(m_Navigation->GetSelectedItems(&selected)) && selected)
            {
                if (SUCCEEDED(selected->GetItemAt(0, &current)) && current)
                {
                    m_Navigation->SetItemState(current, NSTCIS_SELECTED, NSTCIS_NONE);
                    current->Release();
                }
                selected->Release();
            }
        }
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
        case CabinetCommand::NewItem:
            if (m_Spec || m_Aero)
                CreateNewFolder();
            else
                ShowNewMenu();
            break;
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
        case CabinetCommand::More: ShowMoreMenu(); break;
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
        case CabinetCommand::Recent: ShowRecentMenu(); break;
        case CabinetCommand::Open: InvokeSelectionVerb("open"); break;
        case CabinetCommand::SystemProperties:
            ShellExecuteW(m_hwnd, NULL, L"control.exe", L"sysdm.cpl", NULL, SW_SHOWNORMAL);
            break;
        case CabinetCommand::Programs:
            ShellExecuteW(m_hwnd, NULL, L"control.exe", L"appwiz.cpl", NULL, SW_SHOWNORMAL);
            break;
        case CabinetCommand::MapDrive: WNetConnectionDialog(m_hwnd, RESOURCETYPE_DISK); break;
        case CabinetCommand::ControlPanel:
            ShellExecuteW(m_hwnd, NULL, L"control.exe", NULL, NULL, SW_SHOWNORMAL);
            break;
        case CabinetCommand::About: ShellAboutW(m_hwnd, L"LiberNT", NULL, NULL); break;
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
                if (m_Styled)
                    AddTab(home, TRUE);
                else
                    Cabinet_OpenWindow(home, NULL, SW_SHOWNORMAL);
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
            if (m_Styled)
                CloseTab(m_ActiveTab);
            else
                PostMessageW(m_hwnd, WM_CLOSE, 0, 0);
            return TRUE;
        }
        if (control && msg->wParam == VK_TAB && m_TabCount > 1 && m_Styled)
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
            InvokeBackgroundVerb(CMDSTR_NEWFOLDERA);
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

void
CCabinetWindow::CreateNewFolder()
{
    CabinetTab *tab = ActiveTab();
    IContextMenu *menu = NULL;
    IShellExtInit *init = NULL;
    IObjectWithSite *withSite = NULL;
    IShellView *view;
    HMENU popup;

    if (!tab || !tab->Pidl ||
        FAILED(CoCreateInstance(CLSID_NewMenu, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARG(IContextMenu, &menu))))
        return;
    if (SUCCEEDED(menu->QueryInterface(IID_PPV_ARG(IShellExtInit, &init))))
    {
        init->Initialize(tab->Pidl, NULL, NULL);
        init->Release();
    }
    view = CurrentView();
    if (view && SUCCEEDED(menu->QueryInterface(IID_PPV_ARG(IObjectWithSite, &withSite))))
    {
        withSite->SetSite(view);
        withSite->Release();
    }
    if (view)
        view->Release();
    popup = CreatePopupMenu();
    if (popup && SUCCEEDED(menu->QueryContextMenu(popup, 0, 1, 0x7FFF, CMF_NORMAL)))
    {
        CMINVOKECOMMANDINFO info = { sizeof(info) };

        info.hwnd = m_hwnd;
        info.lpVerb = CMDSTR_NEWFOLDERA;
        info.nShow = SW_SHOWNORMAL;
        menu->InvokeCommand(&info);
    }
    if (popup)
        DestroyMenu(popup);
    menu->Release();
}

static void
FillEllipseSmooth(HDC dc, const RECT &rc, COLORREF color)
{
    Gdiplus::Graphics graphics(dc);
    Gdiplus::SolidBrush brush(Gdiplus::Color(255, GetRValue(color), GetGValue(color), GetBValue(color)));

    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
    graphics.FillEllipse(&brush, (Gdiplus::REAL)rc.left, (Gdiplus::REAL)rc.top, (Gdiplus::REAL)(rc.right - rc.left),
                         (Gdiplus::REAL)(rc.bottom - rc.top));
}

void
CCabinetWindow::PaintStyledButton(NMTBCUSTOMDRAW *draw, const CabinetPalette &palette)
{
    HWND bar = draw->nmcd.hdr.hwndFrom;
    HDC dc = draw->nmcd.hdc;
    UINT id = (UINT)draw->nmcd.dwItemSpec, state = draw->nmcd.uItemState;
    RECT rc = draw->nmcd.rc, plate;
    BOOL disabled = (state & CDIS_DISABLED) != 0;
    BOOL text = bar == m_CommandBar && (id == IDC_COMMAND(CabinetCommand::NewItem) ||
                                        id == IDC_COMMAND(CabinetCommand::Sort) || id == IDC_COMMAND(CabinetCommand::View));
    BOOL dark = GetRValue(palette.Body) * 299 + GetGValue(palette.Body) * 587 + GetBValue(palette.Body) * 114 < 128000;
    COLORREF ink = dark ? RGB(255, 255, 255) : RGB(0, 0, 0);
    TBBUTTONINFOW info = { sizeof(info), TBIF_IMAGE };
    HIMAGELIST images = bar == m_NavBar ? m_Images[disabled ? 1 : 0] : m_Images[disabled ? 3 : 2];
    int amount = 0, icon = Scale(16), middle = (rc.top + rc.bottom) / 2;

    if (!disabled)
    {
        if (state & CDIS_SELECTED)
            amount = dark ? 0x0A : 0x07;
        else if (state & CDIS_HOT)
            amount = dark ? 0x11 : 0x0B;
        else if (state & CDIS_CHECKED)
            amount = dark ? 0x17 : 0x0F;
    }
    SendMessageW(bar, TB_GETBUTTONINFOW, id, (LPARAM)&info);
    if (text)
        SetRect(&plate, rc.left, middle - Scale(16), rc.right - Scale(2), middle + Scale(16));
    else
        SetRect(&plate, rc.left, middle - Scale(16), rc.left + Scale(32), middle + Scale(16));
    if (amount)
    {
        COLORREF fill = RGB((GetRValue(palette.Body) * (255 - amount) + GetRValue(ink) * amount) / 255,
                            (GetGValue(palette.Body) * (255 - amount) + GetGValue(ink) * amount) / 255,
                            (GetBValue(palette.Body) * (255 - amount) + GetBValue(ink) * amount) / 255);

        if (text)
            CabinetFillRound(dc, plate, Scale(4), fill);
        else
            FillEllipseSmooth(dc, plate, fill);
    }
    ImageList_Draw(images, info.iImage, dc, text ? plate.left + Scale(1 + 12) : plate.left + (Scale(32) - icon) / 2,
                   middle - icon / 2, ILD_TRANSPARENT);
    if (text)
    {
        WCHAR label[64];
        RECT box = { plate.left + Scale(1 + 12 + 16 + 8), plate.top, plate.right, plate.bottom };
        HGDIOBJ old;

        LoadText(id == IDC_COMMAND(CabinetCommand::NewItem) ? IDS_CAB_NEW_FOLDER :
                 id == IDC_COMMAND(CabinetCommand::Sort) ? IDS_CAB_SORT : IDS_CAB_VIEW, label, _countof(label));
        old = SelectObject(dc, m_BodyFont ? m_BodyFont : m_Font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, disabled ? palette.GlyphDisabled : palette.Text);
        DrawTextW(dc, label, -1, &box, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
        SelectObject(dc, old);
    }
}

void
CCabinetWindow::PaintDropButton(NMTBCUSTOMDRAW *draw, const CabinetPalette &palette)
{
    HDC dc = draw->nmcd.hdc;
    RECT rc = draw->nmcd.rc, label;
    TBBUTTONINFOW info = { sizeof(info), TBIF_IMAGE | TBIF_TEXT };
    WCHAR text[64];
    SIZE extent = { 0, 0 };
    BOOL disabled = (draw->nmcd.uItemState & CDIS_DISABLED) != 0;
    int icon = Scale(20), chevron = Scale(12), x = rc.left + Scale(10);
    HGDIOBJ old;

    text[0] = UNICODE_NULL;
    info.pszText = text;
    info.cchText = _countof(text);
    SendMessageW(m_CommandBar, TB_GETBUTTONINFOW, draw->nmcd.dwItemSpec, (LPARAM)&info);
    CabinetToolbarCustomDraw(draw, palette.Command);
    ImageList_Draw(m_Images[disabled ? 3 : 2], info.iImage, dc, x, (rc.top + rc.bottom - icon) / 2, ILD_TRANSPARENT);
    x += icon + Scale(8);
    old = SelectObject(dc, (HFONT)SendMessageW(m_CommandBar, WM_GETFONT, 0, 0));
    GetTextExtentPoint32W(dc, text, lstrlenW(text), &extent);
    SetRect(&label, x, rc.top, x + extent.cx, rc.bottom);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, disabled ? palette.GlyphDisabled : palette.Text);
    DrawTextW(dc, text, -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
    x += extent.cx + Scale(6);
    ImageList_Draw(m_Images[disabled ? 6 : 5], 0, dc, x, (rc.top + rc.bottom - chevron) / 2, ILD_TRANSPARENT);
}

LRESULT
CCabinetWindow::OnNotify(NMHDR *header)
{
    switch (header->code)
    {
        case NM_CUSTOMDRAW:
            if (header->hwndFrom == m_AeroBar || header->hwndFrom == m_AeroTools)
            {
                NMTBCUSTOMDRAW *draw = (NMTBCUSTOMDRAW *)header;

                if (draw->nmcd.dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (draw->nmcd.dwDrawStage != CDDS_ITEMPREPAINT)
                    return CDRF_DODEFAULT;
                PaintAeroCommand(draw);
                return CDRF_SKIPDEFAULT;
            }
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
                header->hwndFrom == m_DetailsBar || header->hwndFrom == m_ViewBar)
            {
                NMTBCUSTOMDRAW *draw = (NMTBCUSTOMDRAW *)header;
                CabinetPalette palette;
                UINT id = (UINT)draw->nmcd.dwItemSpec;

                CabinetGetPalette(&palette);
                if (m_Spec && header->hwndFrom != m_ViewBar && draw->nmcd.dwDrawStage == CDDS_PREPAINT)
                    return CDRF_NOTIFYITEMDRAW;
                if (m_Spec && header->hwndFrom != m_ViewBar && draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                {
                    if (id >= IDC_SEPARATOR(0) && id < IDC_SEPARATOR(3))
                    {
                        RECT line = { draw->nmcd.rc.left + Scale(6), (draw->nmcd.rc.top + draw->nmcd.rc.bottom) / 2 - Scale(10),
                                      draw->nmcd.rc.left + Scale(6) + 1,
                                      (draw->nmcd.rc.top + draw->nmcd.rc.bottom) / 2 + Scale(10) };
                        HBRUSH brush = CreateSolidBrush(palette.BandLine);

                        FillRect(draw->nmcd.hdc, &line, brush);
                        DeleteObject(brush);
                    }
                    else
                        PaintStyledButton(draw, palette);
                    return CDRF_SKIPDEFAULT;
                }
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && id >= IDC_SEPARATOR(0) && id < IDC_SEPARATOR(3))
                {
                    RECT line = draw->nmcd.rc;
                    if (palette.Classic)
                    {
                        line.left = (line.left + line.right) / 2 - 1;
                        InflateRect(&line, 0, -Scale(4));
                        DrawEdge(draw->nmcd.hdc, &line, EDGE_ETCHED, BF_LEFT);
                        return CDRF_SKIPDEFAULT;
                    }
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
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && header->hwndFrom == m_CommandBar &&
                    (id == IDC_COMMAND(CabinetCommand::NewItem) || id == IDC_COMMAND(CabinetCommand::Sort) ||
                     id == IDC_COMMAND(CabinetCommand::View)))
                {
                    PaintDropButton(draw, palette);
                    return CDRF_SKIPDEFAULT;
                }
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && header->hwndFrom == m_NavBar && m_Styled)
                {
                    TBBUTTONINFOW info = { sizeof(info), TBIF_IMAGE };
                    const RECT &rc = draw->nmcd.rc;
                    int icon = Scale(16);

                    CabinetToolbarCustomDraw(draw, palette.Band);
                    SendMessageW(m_NavBar, TB_GETBUTTONINFOW, id, (LPARAM)&info);
                    ImageList_Draw(m_Images[(draw->nmcd.uItemState & CDIS_DISABLED) ? 1 : 0], info.iImage, draw->nmcd.hdc,
                                   (rc.left + rc.right - icon) / 2, (rc.top + rc.bottom - icon) / 2, ILD_TRANSPARENT);
                    return CDRF_SKIPDEFAULT;
                }
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && header->hwndFrom == m_NavBar)
                {
                    NMTBCUSTOMDRAW inset = *draw;

                    InflateRect(&inset.nmcd.rc, -Scale(4), 0);
                    return CabinetToolbarCustomDraw(&inset, palette.Band);
                }
                return CabinetToolbarCustomDraw(draw, header->hwndFrom == m_NavBar ? palette.Band : palette.Command);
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

static const struct { CabinetCommand Command; UINT Text; BOOL Drop; } g_AeroCommands[] =
{
    { CabinetCommand::More, IDS_CAB_ORGANIZE, TRUE }, { CabinetCommand::Open, IDS_CAB_OPEN, FALSE },
    { CabinetCommand::SystemProperties, IDS_CAB_SYSTEM_PROPERTIES, FALSE },
    { CabinetCommand::Programs, IDS_CAB_PROGRAMS, FALSE }, { CabinetCommand::MapDrive, IDS_CAB_MAP_DRIVE, FALSE },
    { CabinetCommand::ControlPanel, IDS_CAB_CONTROL_PANEL, FALSE },
    { CabinetCommand::NewItem, IDS_CAB_NEW_FOLDER, FALSE }
};
static const struct { CabinetCommand Command; UINT Text; LPCWSTR Glyph; int Width; } g_AeroTools[] =
{
    { CabinetCommand::View, IDS_CAB_VIEW, L"apps_list_detail_20_regular", 50 },
    { CabinetCommand::Preview, IDS_CAB_SHOW_PREVIEW, L"panel_right_16_regular", 36 },
    { CabinetCommand::About, IDS_CAB_ABOUT, L"question_circle_16_regular", 34 }
};

void
CCabinetWindow::CreateAeroBars()
{
    TBBUTTON buttons[_countof(g_AeroCommands)] = { }, tools[_countof(g_AeroTools)] = { };
    WCHAR text[_countof(g_AeroCommands)][64], tips[_countof(g_AeroTools)][64];

    for (UINT i = 0; i < _countof(g_AeroCommands); i++)
    {
        LoadText(g_AeroCommands[i].Text, text[i], _countof(text[i]));
        buttons[i].iBitmap = I_IMAGENONE;
        buttons[i].idCommand = IDC_COMMAND(g_AeroCommands[i].Command);
        buttons[i].fsState = TBSTATE_ENABLED;
        buttons[i].fsStyle = BTNS_BUTTON | BTNS_SHOWTEXT;
        buttons[i].iString = (INT_PTR)text[i];
    }
    for (UINT i = 0; i < _countof(g_AeroTools); i++)
    {
        LoadText(g_AeroTools[i].Text, tips[i], _countof(tips[i]));
        tools[i].iBitmap = I_IMAGENONE;
        tools[i].idCommand = IDC_COMMAND(g_AeroTools[i].Command);
        tools[i].fsState = TBSTATE_ENABLED;
        tools[i].fsStyle = BTNS_BUTTON;
        tools[i].iString = (INT_PTR)tips[i];
    }
    m_AeroBar = CreateToolbar(m_hwnd, IDC_CABINET_AEROBAR, NULL, NULL, buttons, _countof(buttons), 0);
    m_AeroTools = CreateToolbar(m_hwnd, IDC_CABINET_AEROTOOLS, NULL, NULL, tools, _countof(tools), 0);
    SetWindowSubclass(m_NavBar, NavBarProc, 3, (DWORD_PTR)this);
}

void
CCabinetWindow::SizeAeroBars()
{
    BOOL computer = ShowsComputer(), changed = FALSE;
    TBMETRICS metrics = { sizeof(metrics), TBMF_PAD | TBMF_BARPAD | TBMF_BUTTONSPACING };
    RECT client;
    HDC dc = GetDC(m_AeroBar);
    HGDIOBJ old = SelectObject(dc, m_Font);
    int left = Scale(CABINET_AERO_BORDER + 4), tools = 0, room, used = 0;

    GetClientRect(m_hwnd, &client);
    SendMessageW(m_AeroTools, TB_SETMETRICS, 0, (LPARAM)&metrics);
    metrics.cxButtonSpacing = Scale(2);
    SendMessageW(m_AeroBar, TB_SETMETRICS, 0, (LPARAM)&metrics);
    SendMessageW(m_AeroBar, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(20), Scale(24)));
    SendMessageW(m_AeroTools, TB_SETBUTTONSIZE, 0, MAKELPARAM(Scale(20), Scale(24)));
    for (UINT i = 0; i < _countof(g_AeroTools); i++)
    {
        TBBUTTONINFOW info = { sizeof(info), TBIF_SIZE };

        info.cx = (WORD)Scale(g_AeroTools[i].Width);
        tools += info.cx;
        SendMessageW(m_AeroTools, TB_SETBUTTONINFOW, IDC_COMMAND(g_AeroTools[i].Command), (LPARAM)&info);
    }
    room = client.right - Scale(CABINET_AERO_BORDER + 4) - tools - Scale(8) - left;
    for (UINT i = 0; i < _countof(g_AeroCommands); i++)
    {
        CabinetCommand command = g_AeroCommands[i].Command;
        TBBUTTONINFOW info = { sizeof(info), TBIF_SIZE };
        SIZE extent = { 0, 0 };
        WCHAR label[64];
        BOOL show, hidden = SendMessageW(m_AeroBar, TB_ISBUTTONHIDDEN, IDC_COMMAND(command), 0) != 0;

        if (command >= CabinetCommand::SystemProperties && command <= CabinetCommand::ControlPanel)
            show = computer;
        else if (command == CabinetCommand::Open)
            show = !computer && CommandEnabled(CabinetCommand::Copy);
        else if (command == CabinetCommand::NewItem)
            show = !computer && CommandEnabled(command);
        else
            show = TRUE;
        LoadText(g_AeroCommands[i].Text, label, _countof(label));
        GetTextExtentPoint32W(dc, label, lstrlenW(label), &extent);
        info.cx = (WORD)(extent.cx + Scale(g_AeroCommands[i].Drop ? 14 + 6 + 7 + 14 : 14 + 14));
        if (show && used + info.cx > room)
            show = FALSE;
        if (show)
            used += info.cx + Scale(2);
        SendMessageW(m_AeroBar, TB_SETBUTTONINFOW, IDC_COMMAND(command), (LPARAM)&info);
        if (show == hidden)
        {
            SendMessageW(m_AeroBar, TB_HIDEBUTTON, IDC_COMMAND(command), MAKELONG(!show, 0));
            changed = TRUE;
        }
    }
    SelectObject(dc, old);
    ReleaseDC(m_AeroBar, dc);
    MoveWindow(m_AeroBar, left, AddressBottom() + Scale(3), max(0, room), Scale(24), TRUE);
    MoveWindow(m_AeroTools, client.right - Scale(CABINET_AERO_BORDER + 4) - tools, AddressBottom() + Scale(3), tools,
               Scale(24), TRUE);
    if (changed)
        InvalidateRect(m_AeroBar, NULL, TRUE);
}

void
CCabinetWindow::OnSizeAero()
{
    RECT client;
    LONG style = GetWindowLongW(m_Status, GWL_STYLE);
    int frame = Scale(CABINET_AERO_BORDER), tab = TabStripHeight(), top = CommandBottom(), details, bottom, side, pane;
    int search, left, right;

    ExtendFrame();
    SizeToolbarButtons();
    GetClientRect(m_hwnd, &client);
    ShowWindow(m_TabBand->Window(), tab ? SW_SHOWNA : SW_HIDE);
    if (tab)
        MoveWindow(m_TabBand->Window(), frame, 0, max(0, (int)client.right - CaptionButtonsWidth() - frame * 3), tab, TRUE);
    m_TabBand->SetShadeBottom(tab);
    MoveWindow(m_NavBar, Scale(9), tab + Scale(31), Scale(69), Scale(31), TRUE);
    search = min(Scale(244), max(Scale(100), (int)client.right / 3));
    right = client.right - Scale(8) - search;
    if (m_SearchBox->Window())
        MoveWindow(m_SearchBox->Window(), right, tab + Scale(34), search, Scale(CABINET_AERO_FIELD), TRUE);
    if (m_AddressBand->Window())
        MoveWindow(m_AddressBand->Window(), Scale(78), tab + Scale(34), max(0, right - Scale(4) - Scale(78)),
                   Scale(CABINET_AERO_FIELD), TRUE);
    SizeAeroBars();
    ShowWindow(m_ViewBar, SW_HIDE);
    if ((style & (CCS_NORESIZE | CCS_NOPARENTALIGN)) != (CCS_NORESIZE | CCS_NOPARENTALIGN))
        SetWindowLongW(m_Status, GWL_STYLE, style | CCS_NORESIZE | CCS_NOPARENTALIGN);
    details = IsWindowVisible(m_Status) ? Scale(CABINET_AERO_DETAILS) : 0;
    bottom = client.bottom - frame - details;
    MoveWindow(m_Status, frame, bottom, max(0, (int)client.right - frame * 2), details, TRUE);
    side = m_NavigationVisible ? Scale(212) : frame;
    if (m_NavigationWindow)
    {
        ShowWindow(m_NavigationWindow, m_NavigationVisible ? SW_SHOW : SW_HIDE);
        if (m_NavigationVisible)
            MoveWindow(m_NavigationWindow, frame + Scale(1), top + Scale(9), side - frame - Scale(2),
                       max(0, bottom - top - Scale(9)), TRUE);
    }
    left = m_NavigationVisible ? side + max(1, Scale(1)) : side;
    pane = m_DetailsPane || m_PreviewPane ? Scale(300) : 0;
    right = client.right - frame - pane;
    SetRect(&m_PanelRect, left, top, client.right - frame, bottom);
    SetRect(&m_ViewRect, left, top, max(left, right), bottom);
    SetRect(&m_PaneRect, max(left, right), top, client.right - frame, bottom);
    PlaceBrowsers();
    PlacePanes();
    RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_NOCHILDREN);
    RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void
CCabinetWindow::InvalidateAeroFrame()
{
    int frame = Scale(CABINET_AERO_BORDER), head = AddressBottom();
    HWND children[] = { m_NavBar, m_AddressBand ? m_AddressBand->Window() : NULL, m_SearchBox ? m_SearchBox->Window() : NULL };
    RECT client;

    GetClientRect(m_hwnd, &client);
    const RECT Parts[] =
    {
        { 0, 0, client.right, head }, { 0, head, frame, client.bottom },
        { client.right - frame, head, client.right, client.bottom },
        { frame, client.bottom - frame, client.right - frame, client.bottom }
    };
    for (UINT i = 0; i < _countof(Parts); i++)
        InvalidateRect(m_hwnd, &Parts[i], TRUE);
    for (UINT i = 0; i < _countof(children); i++)
    {
        if (children[i])
            RedrawWindow(children[i], NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
    }
}

void
CCabinetWindow::PaintAero(HDC dc)
{
    int frame = Scale(CABINET_AERO_BORDER), head = AddressBottom(), top = CommandBottom();
    RECT client, bar, body, line, clip;

    GetClientRect(m_hwnd, &client);
    if (GetClipBox(dc, &clip) == ERROR)
        clip = client;
    const RECT Parts[] =
    {
        { 0, 0, client.right, head }, { 0, head, frame, client.bottom },
        { client.right - frame, head, client.right, client.bottom },
        { frame, client.bottom - frame, client.right - frame, client.bottom }
    };
    for (UINT i = 0; i < _countof(Parts); i++)
    {
        RECT hit;

        if (!IntersectRect(&hit, &clip, &Parts[i]))
            continue;
        CabinetAeroSurface surface(m_hwnd, Parts[i]);

        if (!surface.Valid())
            continue;
        surface.Glass();
        surface.Present(dc);
    }
    SetRect(&bar, frame, head, client.right - frame, top);
    CabinetAeroCommandBar(dc, bar);
    SetRect(&body, frame, top, client.right - frame, client.bottom - frame);
    HBRUSH brush = CreateSolidBrush(CABINET_AERO_BACK);
    FillRect(dc, &body, brush);
    DeleteObject(brush);
    brush = CreateSolidBrush(CABINET_AERO_LINE);
    if (m_NavigationVisible)
    {
        SetRect(&line, m_PanelRect.left - max(1, Scale(1)), top, m_PanelRect.left, m_PanelRect.bottom);
        FillRect(dc, &line, brush);
    }
    if ((m_DetailsPane || m_PreviewPane) && !IsRectEmpty(&m_PaneRect))
    {
        SetRect(&line, m_PaneRect.left, m_PaneRect.top, m_PaneRect.left + 1, m_PaneRect.bottom);
        FillRect(dc, &line, brush);
    }
    DeleteObject(brush);
}

void
CCabinetWindow::PaintAeroCommand(NMTBCUSTOMDRAW *draw)
{
    HWND bar = draw->nmcd.hdr.hwndFrom;
    HDC dc = draw->nmcd.hdc;
    RECT rc = draw->nmcd.rc, head = { 0, 0, 0, 0 };
    UINT id = (UINT)draw->nmcd.dwItemSpec, state = draw->nmcd.uItemState;
    CabinetCommand command = (CabinetCommand)(id - IDC_COMMAND(CabinetCommand::None));
    int middle, y = AddressBottom(), saved = SaveDC(dc);

    MapWindowPoints(m_hwnd, bar, (POINT *)&head, 1);
    head.left = rc.left;
    head.right = rc.right;
    head.top += y;
    head.bottom = head.top + Scale(CABINET_AERO_COMMANDS);
    IntersectClipRect(dc, rc.left, rc.top, rc.right, rc.bottom);
    CabinetAeroCommandBar(dc, head);
    rc.top = head.top + Scale(3);
    rc.bottom = rc.top + Scale(24);
    middle = head.top + Scale(15);
    if (state & (CDIS_HOT | CDIS_SELECTED))
        CabinetAeroButton(dc, rc, (state & CDIS_SELECTED) != 0);
    if (bar == m_AeroTools)
    {
        for (UINT i = 0; i < _countof(g_AeroTools); i++)
        {
            int size = Scale(16);
            HICON icon;

            if (g_AeroTools[i].Command != command)
                continue;
            icon = ShellFrame::CreateGlyphIcon(g_AeroTools[i].Glyph, size,
                                               command == CabinetCommand::About ? RGB(0x2B, 0x57, 0xA8) : CABINET_AERO_INK);
            if (icon)
            {
                DrawIconEx(dc, rc.left + Scale(9), middle - size / 2, icon, size, size, 0, NULL, DI_NORMAL);
                DestroyIcon(icon);
            }
            if (command == CabinetCommand::View)
                CabinetAeroArrow(dc, rc.left + Scale(34), middle - Scale(2), CABINET_AERO_INK);
        }
        RestoreDC(dc, saved);
        return;
    }
    for (UINT i = 0; i < _countof(g_AeroCommands); i++)
    {
        WCHAR label[64];
        HGDIOBJ old;
        RECT box = { rc.left + Scale(14), head.top, rc.right, head.top + Scale(28) };

        if (g_AeroCommands[i].Command != command)
            continue;
        LoadText(g_AeroCommands[i].Text, label, _countof(label));
        old = SelectObject(dc, m_Font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, CABINET_AERO_INK);
        DrawTextW(dc, label, -1, &box, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
        SelectObject(dc, old);
        if (g_AeroCommands[i].Drop)
            CabinetAeroArrow(dc, rc.right - Scale(14 + 7), middle - Scale(2), CABINET_AERO_INK);
    }
    RestoreDC(dc, saved);
}

BOOL
CCabinetWindow::PaintAeroNavBar()
{
    RECT client;
    int hot = (int)SendMessageW(m_NavBar, TB_GETHOTITEM, 0, 0);
    UINT pressed = 0;

    GetClientRect(m_NavBar, &client);
    CabinetAeroSurface surface(m_NavBar, client);
    if (!surface.Valid())
        return FALSE;
    if (SendMessageW(m_NavBar, TB_ISBUTTONPRESSED, IDC_COMMAND(CabinetCommand::Back), 0))
        pressed = 1;
    else if (SendMessageW(m_NavBar, TB_ISBUTTONPRESSED, IDC_COMMAND(CabinetCommand::Forward), 0))
        pressed = 2;
    surface.Glass();
    surface.Travel(CommandEnabled(CabinetCommand::Back), CommandEnabled(CabinetCommand::Forward),
                   ActiveTab() && ActiveTab()->HistoryCount > 1, (UINT)(hot + 1), pressed);
    surface.Present(m_NavBar);
    return TRUE;
}

LRESULT CALLBACK
CCabinetWindow::NavBarProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    CCabinetWindow *window = (CCabinetWindow *)data;

    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, NavBarProc, id);
    else if (window->m_Aero && msg == WM_ERASEBKGND)
        return 1;
    else if (window->m_Aero && msg == WM_PAINT)
    {
        PAINTSTRUCT paint;

        BeginPaint(hwnd, &paint);
        EndPaint(hwnd, &paint);
        window->PaintAeroNavBar();
        return 0;
    }
    else if (window->m_Aero && msg == WM_LBUTTONDOWN && GET_X_LPARAM(lParam) >= window->Scale(56))
    {
        window->ExecuteCommand(CabinetCommand::Recent);
        return 0;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void
CCabinetWindow::ShowRecentMenu()
{
    CabinetTab *tab = ActiveTab();
    HMENU popup;
    RECT anchor;
    UINT command;

    if (!tab || tab->HistoryCount < 2 || !(popup = CreatePopupMenu()))
        return;
    for (int i = tab->HistoryCount - 1; i >= 0; i--)
    {
        PWSTR name = NULL;

        if (FAILED(SHGetNameFromIDList(tab->History[i], SIGDN_NORMALDISPLAY, &name)))
            continue;
        AppendMenuW(popup, MF_STRING | (i == tab->HistoryIndex ? MF_CHECKED : 0), 1 + i, name);
        CoTaskMemFree(name);
    }
    GetWindowRect(m_NavBar, &anchor);
    command = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, anchor.left, anchor.bottom, m_hwnd, NULL);
    DestroyMenu(popup);
    tab = ActiveTab();
    if (command && tab && (int)command <= tab->HistoryCount && (int)command - 1 != tab->HistoryIndex)
        NavigateHistory((int)command - 1 - tab->HistoryIndex);
}

BOOL
CCabinetWindow::DrawAeroNavigationItem(HDC dc, const RECT &rc, const NSTCCUSTOMDRAW *item)
{
    HWND tree = m_NavigationWindow ? FindWindowExW(m_NavigationWindow, NULL, WC_TREEVIEWW, NULL) : NULL;
    int index, height = Scale(21), left, size = Scale(16);
    RECT client, row, label;
    WCHAR text[MAX_PATH];
    HBRUSH brush;
    HICON icon;
    BOOL group;

    if (!tree || !item || item->iLevel)
        return FALSE;
    index = NavigationRoot(item->psi);
    if (index < 0)
        return FALSE;
    group = NavigationGroup(index);
    GetClientRect(tree, &client);
    SetRect(&row, client.left, rc.top, client.right, rc.bottom);
    brush = CreateSolidBrush(CABINET_AERO_BACK);
    FillRect(dc, &row, brush);
    DeleteObject(brush);
    row.top = row.bottom - height;
    if ((item->uItemState & CDIS_SELECTED) || (item->nstcis & NSTCIS_SELECTED))
        CabinetAeroSelection(dc, row, FALSE, CABINET_AERO_BACK);
    else if (item->uItemState & CDIS_HOT)
        CabinetAeroSelection(dc, row, TRUE, CABINET_AERO_BACK);
    left = Scale(group ? 20 : 29);
    if ((icon = NavigationIcon(index, item->iImage)) != NULL)
        DrawIconEx(dc, left, row.top + Scale(2), icon, size, size, 0, NULL, DI_NORMAL);
    else if (item->himl && item->iImage >= 0)
        ImageList_Draw(item->himl, item->iImage, dc, left, row.top + Scale(2), ILD_TRANSPARENT);
    StringCchCopyW(text, _countof(text), item->pszText ? item->pszText : L"");
    if (group && index == 0)
        LoadText(IDS_CAB_FAVORITES, text, _countof(text));
    else if (group && index == (int)m_LibraryStart)
        LoadText(IDS_CAB_LIBRARIES, text, _countof(text));
    else if (group && index == (int)m_LocationStart)
        LoadText(IDS_CAB_COMPUTER, text, _countof(text));
    else if (index + 1 == (int)m_LibraryStart)
        LoadText(IDS_CAB_RECENT_PLACES, text, _countof(text));
    SetRect(&label, left + Scale(group ? 20 : 21), row.top, row.right - Scale(4), row.bottom);
    SetBkMode(dc, TRANSPARENT);
    NavigationText(dc, text, label, m_Font, RGB(0, 0, 0), DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS);
    if ((item->uItemState & CDIS_FOCUS) && GetFocus() == tree &&
        !(SendMessageW(m_hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS))
        DrawFocusRect(dc, &row);
    return TRUE;
}

static int
AeroDetail(HDC dc, HFONT font, int left, int split, int top, int height, int right, PCWSTR label, PCWSTR value)
{
    HGDIOBJ old = SelectObject(dc, font);
    RECT rc = { left, top, split - 4, top + height };
    SIZE extent = { 0, 0 };

    SetTextColor(dc, RGB(0x5A, 0x67, 0x79));
    DrawTextW(dc, label, -1, &rc, DT_SINGLELINE | DT_RIGHT | DT_TOP | DT_NOPREFIX);
    SetRect(&rc, split, top, right, top + height);
    SetTextColor(dc, CABINET_AERO_INK);
    DrawTextW(dc, value, -1, &rc, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX | DT_END_ELLIPSIS);
    GetTextExtentPoint32W(dc, value, lstrlenW(value), &extent);
    SelectObject(dc, old);
    return split + extent.cx;
}

void
CCabinetWindow::PaintAeroDetails(HDC target)
{
    RECT client, rc;
    CabinetTab *tab = ActiveTab();
    HDC dc = CreateCompatibleDC(target);
    HBITMAP bitmap;
    HGDIOBJ oldBitmap, oldFont;
    WCHAR text[MAX_PATH] = L"", label[64], value[MAX_PATH];
    int line = Scale(18), top = Scale(8), left = Scale(79), size = Scale(48);
    IShellItem *selected = NULL;
    PIDLIST_ABSOLUTE pidl = NULL;
    HICON icon = NULL;

    GetClientRect(m_Status, &client);
    bitmap = CreateCompatibleBitmap(target, max(1L, client.right), max(1L, client.bottom));
    oldBitmap = SelectObject(dc, bitmap);
    oldFont = SelectObject(dc, m_Font);
    CabinetAeroDetailsBack(dc, client);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, CABINET_AERO_INK);
    if (LOWORD(SendMessageW(m_Status, SB_GETTEXTLENGTHW, 1, 0)))
    {
        IShellView *view = CurrentView();
        IFolderView *folder = NULL;
        IShellItemArray *items = NULL;
        DWORD count = 0;

        if (view && SUCCEEDED(view->QueryInterface(IID_PPV_ARG(IFolderView, &folder))) &&
            SUCCEEDED(folder->Items(SVGIO_SELECTION, IID_PPV_ARG(IShellItemArray, &items))) &&
            SUCCEEDED(items->GetCount(&count)) && count == 1)
            items->GetItemAt(0, &selected);
        if (items)
            items->Release();
        if (folder)
            folder->Release();
        if (view)
            view->Release();
    }
    if (selected)
        SHGetIDListFromObject(selected, &pidl);
    if (pidl || (tab && tab->Pidl))
        icon = JumboIcon(pidl ? pidl : tab->Pidl);
    if (icon)
    {
        DrawIconEx(dc, Scale(16), (client.bottom + Scale(2) - size) / 2, icon, size, size, 0, NULL, DI_NORMAL);
        DestroyIcon(icon);
    }
    if (selected)
    {
        SHFILEINFOW info;
        PWSTR name = NULL;

        if (SUCCEEDED(selected->GetDisplayName(SIGDN_NORMALDISPLAY, &name)))
        {
            StringCchCopyW(text, _countof(text), name);
            CoTaskMemFree(name);
        }
        SetRect(&rc, left, top, client.right, top + line);
        DrawTextW(dc, text, -1, &rc, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (pidl && SHGetFileInfoW((LPCWSTR)pidl, 0, &info, sizeof(info), SHGFI_PIDL | SHGFI_TYPENAME))
        {
            OffsetRect(&rc, 0, line);
            SetTextColor(dc, RGB(0x5A, 0x67, 0x79));
            DrawTextW(dc, info.szTypeName, -1, &rc, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);
        }
    }
    else if (ShowsComputer() && !LOWORD(SendMessageW(m_Status, SB_GETTEXTLENGTHW, 1, 0)))
    {
        MEMORYSTATUSEX memory = { sizeof(memory) };
        NETSETUP_JOIN_STATUS join;
        DWORD length = _countof(value), cb = sizeof(value);
        SIZE extent;
        LPWSTR group = NULL;
        int split, second = Scale(345 + 80);

        GetComputerNameW(value, &length);
        SetRect(&rc, left, top, client.right, top + line);
        DrawTextW(dc, value, -1, &rc, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX);
        GetTextExtentPoint32W(dc, value, lstrlenW(value), &extent);
        LoadText(IDS_CAB_WORKGROUP, label, _countof(label));
        split = left + extent.cx + Scale(6);
        GetTextExtentPoint32W(dc, label, lstrlenW(label), &extent);
        split += extent.cx + 4;
        if (NetGetJoinInformation(NULL, &group, &join) == NERR_Success && group)
        {
            AeroDetail(dc, m_Font, 0, split, top, line, second - Scale(60), label, group);
            NetApiBufferFree(group);
        }
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString",
                         RRF_RT_REG_SZ, NULL, value, &cb) == ERROR_SUCCESS)
        {
            LoadText(IDS_CAB_PROCESSOR, label, _countof(label));
            StrTrimW(value, L" ");
            AeroDetail(dc, m_Font, 0, split, top + line, line, split + Scale(134), label, value);
        }
        if (GlobalMemoryStatusEx(&memory) && StrFormatByteSizeW((LONGLONG)memory.ullTotalPhys, value, _countof(value)))
        {
            LoadText(IDS_CAB_MEMORY, label, _countof(label));
            AeroDetail(dc, m_Font, 0, second, top, line, client.right, label, value);
        }
    }
    else
    {
        UINT part = LOWORD(SendMessageW(m_Status, SB_GETTEXTLENGTHW, 1, 0)) ? 1 : 0;

        if (LOWORD(SendMessageW(m_Status, SB_GETTEXTLENGTHW, part, 0)) < _countof(text))
            SendMessageW(m_Status, SB_GETTEXTW, part, (LPARAM)text);
        SetRect(&rc, left, top, client.right, top + line);
        DrawTextW(dc, text, -1, &rc, DT_SINGLELINE | DT_LEFT | DT_TOP | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    if (pidl)
        ILFree(pidl);
    if (selected)
        selected->Release();
    SelectObject(dc, oldFont);
    BitBlt(target, 0, 0, client.right, client.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    DeleteObject(bitmap);
    DeleteDC(dc);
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
    if (m_NavigationMenu && (msg == WM_INITMENUPOPUP || msg == WM_MENUCHAR ||
                             ((msg == WM_DRAWITEM || msg == WM_MEASUREITEM) && !wParam)) &&
        SUCCEEDED(m_NavigationMenu->HandleMenuMsg2(msg, wParam, lParam, &result)))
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
            if (pt.y < TabStripHeight())
                return HTCAPTION;
            if (m_Aero && !IsZoomed(m_hwnd))
            {
                const int frame = Scale(CABINET_AERO_BORDER), corner = frame * 2;
                const BOOL low = pt.y >= client.bottom - corner;

                if (pt.x < frame)
                    return pt.y < corner ? HTTOPLEFT : low ? HTBOTTOMLEFT : HTLEFT;
                if (pt.x >= client.right - frame)
                    return pt.y < corner ? HTTOPRIGHT : low ? HTBOTTOMRIGHT : HTRIGHT;
                if (pt.y >= client.bottom - frame)
                    return pt.x < corner ? HTBOTTOMLEFT : pt.x >= client.right - corner ? HTBOTTOMRIGHT : HTBOTTOM;
            }
            if ((m_Spec || m_Aero) && ClientCaption() && pt.y < AddressBottom())
                return HTCAPTION;
            return HTCLIENT;
        }
        case WM_DWMCOMPOSITIONCHANGED:
            ExtendFrame();
            SetWindowPos(m_hwnd, NULL, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            break;
        case WM_SIZE:
            OnSize();
            return 0;
        case WM_MOVE:
            if (m_Aero)
                InvalidateAeroFrame();
            break;
        case WM_NCACTIVATE:
            if (wParam)
                RemovePropW(m_hwnd, CABINET_AERO_INACTIVE_PROP);
            else
                SetPropW(m_hwnd, CABINET_AERO_INACTIVE_PROP, (HANDLE)1);
            if (m_Aero)
                InvalidateAeroFrame();
            break;
        case WM_ERASEBKGND:
            PaintBackground((HDC)wParam);
            return 1;
        case WM_NOTIFY:
            return OnNotify((NMHDR *)lParam);
        case WM_COMMAND:
            if (LOWORD(wParam) >= IDC_COMMAND(CabinetCommand::None) &&
                LOWORD(wParam) < IDC_COMMAND(CabinetCommand::Count) && HIWORD(wParam) == BN_CLICKED)
            {
                ExecuteCommand((CabinetCommand)(LOWORD(wParam) - IDC_COMMAND(CabinetCommand::None)));
                return 0;
            }
            break;
        case WM_DRAWITEM:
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
        case WM_CABINET_PINS:
            ReloadNavigationPins();
            return 0;
        case WM_CABINET_DRIVES:
        {
            PIDLIST_ABSOLUTE *pidls;
            IShellItem *changed = NULL;
            HANDLE lock = SHChangeNotification_Lock((HANDLE)wParam, (DWORD)lParam, &pidls, NULL);

            if (lock)
            {
                if (pidls && pidls[0])
                    SHCreateItemFromIDList(pidls[0], IID_PPV_ARG(IShellItem, &changed));
                SHChangeNotification_Unlock(lock);
            }
            ReloadNavigationDrives(changed);
            if (changed)
                changed->Release();
            return 0;
        }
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
            if (m_Status)
                SendMessageW(m_Status, WM_THEMECHANGED, 0, 0);
            SelectLayout();
            UpdateWindowIcon();
            UpdateFonts();
            RefreshGlyphs();
            ReloadNavigationRoots();
            for (int i = 0; i < m_TabCount; i++)
            {
                IShellView *view = NULL;

                if (m_Tabs[i].Browser && SUCCEEDED(m_Tabs[i].Browser->GetCurrentView(IID_PPV_ARG(IShellView, &view))))
                {
                    ApplyViewColors(view);
                    view->Release();
                }
            }
            ExtendFrame();
            OnSize();
            SetWindowPos(m_hwnd, NULL, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
            RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
            break;
        case WM_SYSCOLORCHANGE:
        case WM_SETTINGCHANGE:
        {
            MSG message = { m_hwnd, msg, wParam, lParam };
            EnumChildWindows(m_hwnd, ForwardToChild, (LPARAM)&message);
            if (msg == WM_SYSCOLORCHANGE || (lParam && !lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet")))
                RefreshGlyphs();
            if (msg == WM_SETTINGCHANGE && (wParam == SPI_SETNONCLIENTMETRICS || wParam == SPI_SETICONTITLELOGFONT))
            {
                UpdateFonts();
                OnSize();
            }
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
            RemovePropW(m_hwnd, CABINET_AERO_INACTIVE_PROP);
            RemovePropW(m_hwnd, CABINET_AERO_HEAD_PROP);
            RevokeNavigationPinDrop();
            for (int i = 0; i < m_TabCount; i++)
                RevokeTab(&m_Tabs[i]);
            CancelSelectionSize();
            ClearPreview();
            if (m_ChangeNotify)
                SHChangeNotifyDeregister(m_ChangeNotify);
            m_ChangeNotify = 0;
            if (m_PinNotify)
                SHChangeNotifyDeregister(m_PinNotify);
            m_PinNotify = 0;
            if (m_DriveNotify)
                SHChangeNotifyDeregister(m_DriveNotify);
            m_DriveNotify = 0;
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
