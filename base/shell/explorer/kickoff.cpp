/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Application launcher laid out like the Plasma Kickoff launcher, drawn from the active Plasma style
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <libernt/startpins.h>
#include <commctrl.h>
#include <windowsx.h>
#include <libernt/dwmframe.h>
#include "plasmapopup.h"
#include "taskbarpin.h"

#define KO_KEY START_PINS_KEY

enum KOHIT
{
    KOH_NONE,
    KOH_AVATAR,
    KOH_NAME,
    KOH_CONFIGURE,
    KOH_PIN,
    KOH_CATEGORY,
    KOH_ITEM,
    KOH_TAB,
    KOH_LEAVE,
    KOH_OVERFLOW,
    KOH_SCROLLBAR
};

enum KOFOCUS
{
    KOF_SEARCH,
    KOF_CONFIGURE,
    KOF_PIN,
    KOF_SIDEBAR,
    KOF_CONTENT,
    KOF_TABS,
    KOF_LEAVE,
    KOF_AVATAR
};

enum KOKIND
{
    KOK_APP,
    KOK_PLACE,
    KOK_SECTION
};

enum
{
    KO_IDC_SEARCH = 100,
    KO_LOCK = 1,
    KO_LOGOUT,
    KO_FAVORITE = 0x200,
    KO_MOVELEFT = 0x300,
    KO_MOVERIGHT,
    KO_DESKTOP,
    KO_TASKBAR,
    KO_EDIT,
    KO_MANAGE,
    KO_TIMER_ANIM = 1
};

static const UINT g_uKoSettingsPoint = RegisterWindowMessageW(L"LiberNT.Launcher.SettingsPoint");

struct KOENTRY
{
    KOKIND Kind;
    SM2ITEM *Item;
    INT Place;
    CStringW Text;
};

struct KOCATEGORY
{
    CStringW Text;
    PCWSTR Glyph;
    SM2ITEM *Folder;
};

struct KOICON
{
    SM2ITEM *Item;
    INT Size;
    HICON Icon;
};

struct KOLEAVE
{
    INT Cmd;
    UINT Label;
    PCWSTR Glyph;
    RECT rc;
};

static int __cdecl
KoCompareItems(const void *a, const void *b)
{
    return lstrcmpiW((*(SM2ITEM **)a)->szName, (*(SM2ITEM **)b)->szName);
}

static VOID
KoCollectApps(SM2ITEM *pParent, CAtlArray<SM2ITEM *> &Apps)
{
    for (SIZE_T i = 0; i < pParent->Children.GetCount(); i++)
    {
        SM2ITEM *pChild = pParent->Children[i];

        if (pChild->bFolder)
            KoCollectApps(pChild, Apps);
        else
            Apps.Add(pChild);
    }
}

static INT
KoRoundedIconSize(INT Size)
{
    if (Size < 16)
        return Size;
    if (Size < 22)
        return 16;
    if (Size < 32)
        return 22;
    if (Size < 48)
        return 32;
    if (Size < 64)
        return 48;
    return Size;
}

typedef CWinTraits<WS_POPUP | WS_CLIPCHILDREN, WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED> CKickoffTraits;

static ULONGLONG
KoRotl(ULONGLONG Value, INT Bits)
{
    return (Value << Bits) | (Value >> (64 - Bits));
}

static VOID
KoSipRound(ULONGLONG *v)
{
    v[0] += v[1];
    v[1] = KoRotl(v[1], 13);
    v[1] ^= v[0];
    v[0] = KoRotl(v[0], 32);
    v[2] += v[3];
    v[3] = KoRotl(v[3], 16);
    v[3] ^= v[2];
    v[0] += v[3];
    v[3] = KoRotl(v[3], 21);
    v[3] ^= v[0];
    v[2] += v[1];
    v[1] = KoRotl(v[1], 17);
    v[1] ^= v[2];
    v[2] = KoRotl(v[2], 32);
}

static ULONGLONG
KoLoad64(const BYTE *p, SIZE_T Count)
{
    ULONGLONG Value = 0;

    for (SIZE_T i = 0; i < Count; i++)
        Value |= (ULONGLONG)p[i] << (8 * i);
    return Value;
}

static ULONGLONG
KoNameHash(PCWSTR Name)
{
    const BYTE *p = (const BYTE *)Name;
    SIZE_T Length = wcslen(Name) * sizeof(WCHAR), Full = Length & ~(SIZE_T)7;
    ULONGLONG v[4] = { 0x736f6d6570736575ULL, 0x646f72616e646f6dULL ^ Length, 0x6c7967656e657261ULL,
                       0x7465646279746573ULL ^ Length };
    ULONGLONG Last;

    if (Length <= 8)
    {
        const ULONGLONG m = 0xc6a4a7935bd1e995ULL;
        ULONGLONG h = Length * m, Tail = 0;

        if (Full)
        {
            ULONGLONG k = KoLoad64(p, 8) * m;

            k ^= k >> 47;
            h ^= k * m;
            h *= m;
        }
        for (SIZE_T i = Full; i < Length; i++)
            Tail = (Tail << 8) | p[i];
        if (Length > Full)
        {
            h ^= Tail;
            h *= m;
        }
        h ^= h >> 47;
        h *= m;
        h ^= h >> 47;
        return h;
    }
    for (SIZE_T i = 0; i < Full; i += 8)
    {
        ULONGLONG Block = KoLoad64(p + i, 8);

        v[3] ^= Block;
        KoSipRound(v);
        v[0] ^= Block;
    }
    Last = ((ULONGLONG)Length << 56) | KoLoad64(p + Full, Length - Full);
    v[3] ^= Last;
    KoSipRound(v);
    v[0] ^= Last;
    v[2] ^= 0xff;
    KoSipRound(v);
    KoSipRound(v);
    return v[0] ^ v[1] ^ v[2] ^ v[3];
}

class CKickoffWnd : public CWindowImpl<CKickoffWnd, CWindow, CKickoffTraits>, public CPlasmaPainter
{
public:
    DECLARE_WND_CLASS_EX(L"PlasmaKickoff", 0, COLOR_WINDOW)

    ITrayWindow *m_Tray;
    HWND m_hwndTray;
    HWND m_hwndPanel;
    HWND m_hwndEdit;
    SM2_DATA m_Data;

    HFONT m_hFont;
    HFONT m_hHeading;
    HFONT m_hSection;
    HBRUSH m_hEditBrush;
    INT m_FontH;
    INT m_Descent;

    LNT_FRAME_MARGINS m_Dialog;
    LNT_FRAME_MARGINS m_Pad;
    LNT_FRAME_MARGINS m_ListItem;
    LNT_FRAME_MARGINS m_LineEdit;
    LNT_FRAME_MARGINS m_Tool;
    LNT_FRAME_MARGINS m_Tab;
    SIZE m_VLine;
    SIZE m_HLine;
    PCWSTR m_ToolHover;
    PCWSTR m_ToolPressed;

    INT m_Cell;
    INT m_CategoryH;
    INT m_ListH;
    INT m_CompactH;
    INT m_ToolW;
    INT m_ToolH;
    INT m_SearchH;
    INT m_LeaveH;
    INT m_TabW;
    INT m_SideW;
    INT m_Columns;
    INT m_GridRows;
    INT m_HeaderH;
    INT m_ContentH;
    INT m_FooterH;
    SIZE m_Size;

    RECT m_rcHeader;
    RECT m_rcAvatar;
    RECT m_rcName;
    RECT m_rcSearch;
    RECT m_rcConfigure;
    RECT m_rcPin;
    RECT m_rcBody;
    RECT m_rcSide;
    RECT m_rcLine;
    RECT m_rcContent;
    RECT m_rcFooter;
    RECT m_rcTabs[2];
    RECT m_rcOverflow;
    BOOL m_bCollapseButtons;
    BOOL m_bCollapseOverflow;

    CAtlArray<KOCATEGORY> m_Categories;
    CAtlArray<KOENTRY> m_Entries;
    CAtlArray<KOLEAVE> m_Leave;
    CAtlArray<KOICON> m_Icons;
    CAtlArray<SM2ITEM *> m_Places;
    CStringW m_Query;
    INT m_Page;
    INT m_Category;
    INT m_Current;
    INT m_Scroll;
    KOHIT m_HotKind;
    INT m_HotIndex;
    KOHIT m_PressKind;
    INT m_PressIndex;
    BOOL m_bPinned;
    BOOL m_bTracking;
    BOOL m_bInMenu;
    ULONGLONG m_LastDismiss;
    HBITMAP m_hbmFrame;
    double m_SlideValue;
    CAtlArray<SM2ITEM *> m_Favorites;
    CAtlArray<SM2ITEM *> m_Owned;
    DWORD m_Borders;
    INT m_SideScroll;
    INT m_BarW;
    LNT_FRAME_MARGINS m_SliderInset;
    LNT_FRAME_MARGINS m_TrackInset;
    BOOL m_bBar;
    RECT m_rcBar;
    BOOL m_bDragBar;
    INT m_DragOffset;
    KOFOCUS m_Focus;
    INT m_FocusIndex;
    ULONGLONG m_AnimT0;
    POINT m_ptFinal;
    INT m_SlideLen;
    UINT m_uEdge;

    CKickoffWnd() :
        m_Tray(NULL), m_hwndTray(NULL), m_hwndPanel(NULL), m_hwndEdit(NULL),
        m_hFont(NULL), m_hHeading(NULL), m_hSection(NULL), m_hEditBrush(NULL), m_FontH(0), m_Descent(0),
        m_ToolHover(NULL), m_ToolPressed(NULL), m_Cell(0), m_CategoryH(0), m_ListH(0), m_CompactH(0), m_ToolW(0),
        m_ToolH(0), m_SearchH(0), m_LeaveH(0), m_TabW(0), m_SideW(0), m_Columns(4), m_GridRows(4), m_HeaderH(0), m_ContentH(0),
        m_FooterH(0), m_bCollapseButtons(FALSE), m_bCollapseOverflow(FALSE), m_Page(0), m_Category(0),
        m_Current(-1), m_Scroll(0), m_HotKind(KOH_NONE), m_HotIndex(-1), m_PressKind(KOH_NONE), m_PressIndex(-1),
        m_bPinned(FALSE), m_bTracking(FALSE), m_bInMenu(FALSE), m_LastDismiss(0), m_hbmFrame(NULL), m_SlideValue(1.0),
        m_Borders(LNT_FRAME_BORDER_ALL),
        m_SideScroll(0), m_BarW(0), m_bBar(FALSE), m_bDragBar(FALSE), m_DragOffset(0), m_Focus(KOF_SEARCH),
        m_FocusIndex(0), m_AnimT0(0), m_SlideLen(0), m_uEdge(ABE_BOTTOM)
    {
        ZeroMemory(&m_SliderInset, sizeof(m_SliderInset));
        ZeroMemory(&m_TrackInset, sizeof(m_TrackInset));
        ZeroMemory(&m_rcBar, sizeof(m_rcBar));
        ZeroMemory(&m_ptFinal, sizeof(m_ptFinal));
        ZeroMemory(&m_Dialog, sizeof(m_Dialog));
        ZeroMemory(&m_Pad, sizeof(m_Pad));
        ZeroMemory(&m_ListItem, sizeof(m_ListItem));
        ZeroMemory(&m_LineEdit, sizeof(m_LineEdit));
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        ZeroMemory(&m_Tab, sizeof(m_Tab));
        ZeroMemory(&m_VLine, sizeof(m_VLine));
        ZeroMemory(&m_HLine, sizeof(m_HLine));
        SetRectEmpty(&m_rcHeader);
        SetRectEmpty(&m_rcAvatar);
        SetRectEmpty(&m_rcName);
        SetRectEmpty(&m_rcSearch);
        SetRectEmpty(&m_rcConfigure);
        SetRectEmpty(&m_rcPin);
        SetRectEmpty(&m_rcBody);
        SetRectEmpty(&m_rcSide);
        SetRectEmpty(&m_rcLine);
        SetRectEmpty(&m_rcContent);
        SetRectEmpty(&m_rcFooter);
        SetRectEmpty(&m_rcTabs[0]);
        SetRectEmpty(&m_rcTabs[1]);
        SetRectEmpty(&m_rcOverflow);
        ZeroMemory(&m_Data, sizeof(m_Data));
        ZeroMemory(&m_Size, sizeof(m_Size));
    }

    ~CKickoffWnd()
    {
        ClearIcons();
        ClearPlaces();
        ClearOwned();
        DeleteFonts();
        if (m_hbmFrame)
            DeleteObject(m_hbmFrame);
    }

    VOID DeleteFonts()
    {
        if (m_hFont)
            DeleteObject(m_hFont);
        if (m_hHeading)
            DeleteObject(m_hHeading);
        if (m_hSection)
            DeleteObject(m_hSection);
        if (m_hEditBrush)
            DeleteObject(m_hEditBrush);
        m_hFont = m_hHeading = m_hSection = NULL;
        m_hEditBrush = NULL;
    }

    VOID ClearIcons()
    {
        for (SIZE_T i = 0; i < m_Icons.GetCount(); i++)
        {
            if (m_Icons[i].Icon)
                DestroyIcon(m_Icons[i].Icon);
        }
        m_Icons.SetCount(0);
    }

    VOID ClearPlaces()
    {
        for (SIZE_T i = 0; i < m_Places.GetCount(); i++)
            delete m_Places[i];
        m_Places.SetCount(0);
    }

    VOID ClearOwned()
    {
        m_Favorites.SetCount(0);
        for (SIZE_T i = 0; i < m_Owned.GetCount(); i++)
            delete m_Owned[i];
        m_Owned.SetCount(0);
    }

    SM2ITEM *FindApp(PCWSTR pszPath)
    {
        for (SIZE_T i = 0; m_Data.Apps && i < m_Data.Apps->GetCount(); i++)
        {
            if (!(*m_Data.Apps)[i]->szPath.CompareNoCase(pszPath))
                return (*m_Data.Apps)[i];
        }
        for (SIZE_T i = 0; i < m_Owned.GetCount(); i++)
        {
            if (!m_Owned[i]->szPath.CompareNoCase(pszPath))
                return m_Owned[i];
        }
        return NULL;
    }

    SM2ITEM *FindAppByTarget(PCWSTR pszFile)
    {
        for (SIZE_T i = 0; m_Data.Apps && i < m_Data.Apps->GetCount(); i++)
        {
            SM2ITEM *pItem = (*m_Data.Apps)[i];

            if (!pItem->bFolder && !pItem->szTargetPath.IsEmpty() &&
                !lstrcmpiW(PathFindFileNameW(pItem->szTargetPath), pszFile))
            {
                return pItem;
            }
        }
        return NULL;
    }

    SM2ITEM *OwnedItem(PCWSTR pszPath, UINT Label)
    {
        SM2ITEM *pItem;
        WCHAR szText[MAX_PATH];

        if (GetFileAttributesW(pszPath) == INVALID_FILE_ATTRIBUTES)
            return NULL;
        pItem = new SM2ITEM;
        if (!pItem)
            return NULL;
        if (!Label || !LoadStringW(hExplorerInstance, Label, szText, _countof(szText)))
        {
            StringCchCopyW(szText, _countof(szText), PathFindFileNameW(pszPath));
            PathRemoveExtensionW(szText);
        }
        pItem->szName = szText;
        pItem->szPath = pszPath;
        pItem->szTargetPath = pszPath;
        pItem->bTargetTried = TRUE;
        m_Owned.Add(pItem);
        return pItem;
    }

    INT FavoriteIndex(SM2ITEM *pItem)
    {
        for (SIZE_T i = 0; i < m_Favorites.GetCount(); i++)
        {
            if (m_Favorites[i] == pItem)
                return (INT)i;
        }
        return -1;
    }

    VOID AddFavorite(SM2ITEM *pItem)
    {
        if (pItem && FavoriteIndex(pItem) < 0)
            m_Favorites.Add(pItem);
    }

    VOID SettingsPath(PWSTR pszPath, UINT cchPath)
    {
        GetWindowsDirectoryW(pszPath, cchPath);
        PathAppendW(pszPath, L"ImmersiveControlPanel\\SystemSettings.exe");
    }

    VOID LoadFavorites()
    {
        WCHAR szSettings[MAX_PATH], szBrowser[MAX_PATH];
        DWORD cbData = 0, cchBrowser = _countof(szBrowser), Type;
        HKEY hKey;

        ClearOwned();
        SettingsPath(szSettings, _countof(szSettings));
        if (RegOpenKeyExW(HKEY_CURRENT_USER, KO_KEY, 0, KEY_QUERY_VALUE, &hKey) == ERROR_SUCCESS)
        {
            if (RegQueryValueExW(hKey, L"Favorites", NULL, &Type, NULL, &cbData) == ERROR_SUCCESS &&
                Type == REG_MULTI_SZ)
            {
                CAtlArray<WCHAR> Data;

                Data.SetCount(cbData / sizeof(WCHAR) + 2);
                if (RegQueryValueExW(hKey, L"Favorites", NULL, NULL, (LPBYTE)Data.GetData(), &cbData) == ERROR_SUCCESS)
                {
                    Data[cbData / sizeof(WCHAR)] = Data[cbData / sizeof(WCHAR) + 1] = UNICODE_NULL;
                    for (PCWSTR p = Data.GetData(); *p; p += lstrlenW(p) + 1)
                    {
                        SM2ITEM *pItem = FindApp(p);

                        AddFavorite(pItem ? pItem : OwnedItem(p, lstrcmpiW(p, szSettings) ? 0 : IDS_KO_SETTINGS));
                    }
                    RegCloseKey(hKey);
                    return;
                }
            }
            RegCloseKey(hKey);
        }
        if (SUCCEEDED(AssocQueryStringW(0, ASSOCSTR_EXECUTABLE, L"http", L"open", szBrowser, &cchBrowser)))
        {
            SM2ITEM *pItem = FindAppByTarget(PathFindFileNameW(szBrowser));

            AddFavorite(pItem ? pItem : OwnedItem(szBrowser, 0));
        }
        AddFavorite(OwnedItem(szSettings, IDS_KO_SETTINGS));
        AddFavorite(FindAppByTarget(L"explorer.exe"));
        AddFavorite(FindAppByTarget(L"lntget.exe"));
    }

    VOID SaveFavorites()
    {
        CAtlArray<WCHAR> Data;
        HKEY hKey;

        for (SIZE_T i = 0; i < m_Favorites.GetCount(); i++)
        {
            PCWSTR pszPath = m_Favorites[i]->szPath;

            for (INT j = 0; j <= lstrlenW(pszPath); j++)
                Data.Add(pszPath[j]);
        }
        Data.Add(UNICODE_NULL);
        if (RegCreateKeyExW(HKEY_CURRENT_USER, KO_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &hKey, NULL) == ERROR_SUCCESS)
        {
            RegSetValueExW(hKey, L"Favorites", 0, REG_MULTI_SZ, (const BYTE *)Data.GetData(),
                           (DWORD)(Data.GetCount() * sizeof(WCHAR)));
            RegCloseKey(hKey);
        }
    }

    HICON ItemIcon(SM2ITEM *pItem, INT Size)
    {
        KOICON Entry;

        for (SIZE_T i = 0; i < m_Icons.GetCount(); i++)
        {
            if (m_Icons[i].Item == pItem && m_Icons[i].Size == Size)
                return m_Icons[i].Icon;
        }
        Entry.Item = pItem;
        Entry.Size = Size;
        Entry.Icon = StartMenu2_LoadItemIcon(pItem, Size);
        m_Icons.Add(Entry);
        return Entry.Icon;
    }

    VOID CreateFonts()
    {
        NONCLIENTMETRICSW Metrics;
        LOGFONTW Font;
        TEXTMETRICW Text;
        HDC hdc;
        HGDIOBJ hOld;

        DeleteFonts();
        Metrics.cbSize = sizeof(Metrics);
        if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
            GetObjectW(GetStockObject(DEFAULT_GUI_FONT), sizeof(Font), &Metrics.lfMessageFont);
        Font = Metrics.lfMessageFont;
        m_hFont = CreateFontIndirectW(&Font);
        Font.lfHeight = MulDiv(Metrics.lfMessageFont.lfHeight, 11, 10);
        m_hHeading = CreateFontIndirectW(&Font);
        Font = Metrics.lfMessageFont;
        Font.lfWeight = FW_BOLD;
        m_hSection = CreateFontIndirectW(&Font);
        m_hEditBrush = CreateSolidBrush(Color(LntColorSetView, LntBackgroundNormal));

        hdc = GetDC();
        hOld = SelectObject(hdc, m_hFont);
        GetTextMetricsW(hdc, &Text);
        SelectObject(hdc, hOld);
        ReleaseDC(hdc);
        m_FontH = Text.tmAscent + Text.tmDescent;
        m_Descent = Text.tmDescent;
    }

    VOID Measure(const RECT &rcWork)
    {
        LNT_FRAME_MARGINS Insets = {};
        INT Small = Sc(4), Grid = Sc(18), IconSm = Sc(22), CategoryW, TabBarW, Spacing;
        HDC hdc;
        WCHAR szApps[64], szPlaces[64];

        FrameMargins(L"dialogs/background", NULL, &m_Dialog);
        m_Engine->FrameInsets(m_Style, L"dialogs/background", NULL, m_Dpi, &Insets);
        m_Pad.Left = m_Dialog.Left - max(Insets.Left, 0);
        m_Pad.Top = m_Dialog.Top - max(Insets.Top, 0);
        m_Pad.Right = m_Dialog.Right - max(Insets.Right, 0);
        m_Pad.Bottom = m_Dialog.Bottom - max(Insets.Bottom, 0);
        FrameMargins(L"widgets/listitem", L"normal", &m_ListItem);
        FrameMargins(L"widgets/lineedit", L"base", &m_LineEdit);
        m_ToolHover = FirstPrefix(L"widgets/button", L"toolbutton-hover", L"normal");
        m_ToolPressed = FirstPrefix(L"widgets/button", L"toolbutton-pressed", L"pressed");
        ZeroMemory(&m_Tool, sizeof(m_Tool));
        if (m_ToolHover)
            FrameMargins(L"widgets/button", m_ToolHover, &m_Tool);
        FrameMargins(L"widgets/tabbar", L"south-active-tab", &m_Tab);
        MeasureScrollBar();
        m_VLine.cx = m_VLine.cy = m_HLine.cx = m_HLine.cy = 0;
        if (m_Engine->ElementSize(m_Style, L"widgets/line", L"vertical-line", m_Dpi, &m_VLine) != S_OK)
            m_VLine.cx = 0;
        if (m_Engine->ElementSize(m_Style, L"widgets/line", L"horizontal-line", m_Dpi, &m_HLine) != S_OK)
            m_HLine.cy = 0;

        Spacing = m_Pad.Left;
        m_Cell = 2 * Small + Sc(48) + m_Descent + 2 * m_FontH + 2 * Small;
        m_CategoryH = Small + max(IconSm, m_FontH) + Small;
        m_ListH = Small + max(Sc(32), m_FontH) + Small;
        m_CompactH = Sc(6) + max(IconSm, m_FontH) + Sc(6);
        m_ToolW = max(Grid, IconSm) + m_Tool.Left + m_Tool.Right;
        m_ToolH = max(Grid, IconSm) + m_Tool.Top + m_Tool.Bottom;
        m_SearchH = max(Grid, m_FontH) + m_LineEdit.Top + m_LineEdit.Bottom;
        m_LeaveH = max(Grid, max(IconSm, m_FontH)) + m_Tool.Top + m_Tool.Bottom;

        LoadStringW(hExplorerInstance, IDS_KO_APPLICATIONS, szApps, _countof(szApps));
        LoadStringW(hExplorerInstance, IDS_KO_PLACES, szPlaces, _countof(szPlaces));
        hdc = GetDC();
        m_TabW = m_Tab.Left + IconSm + Small + max(TextWidth(hdc, m_hFont, szApps), TextWidth(hdc, m_hFont, szPlaces)) +
                 m_Tab.Right;
        ReleaseDC(hdc);
        TabBarW = 2 * m_TabW + Spacing;
        CategoryW = m_ListItem.Left + IconSm + 2 * m_ListItem.Left + m_ListItem.Right + m_Descent + m_Pad.Left +
                    m_Pad.Right;
        m_SideW = max(TabBarW, CategoryW);
        m_Columns = min(rcWork.right - rcWork.left, rcWork.bottom - rcWork.top) < 4 * m_Cell + m_SideW ? 2 : 4;
        m_GridRows = ShellThemeOption(LntOptionStartRows, m_Columns);
        m_Columns = ShellThemeOption(LntOptionStartColumns, m_Columns);
        while (m_Columns > 2 && m_Columns * m_Cell + m_SideW > (rcWork.right - rcWork.left) * 9 / 10)
            m_Columns--;
        while (m_GridRows > 1 && m_GridRows * m_Cell > (rcWork.bottom - rcWork.top) * 7 / 10)
            m_GridRows--;

        m_HeaderH = max(m_SearchH, m_ToolH) + m_Pad.Top + m_Pad.Bottom + m_Dialog.Bottom;
        m_FooterH = 2 * Small + m_LeaveH + 2 * Small;
    }

    VOID MeasureScrollBar()
    {
        SIZE Hint = { 0, 0 };
        LNT_FRAME_MARGINS Slider, Track;
        INT HandleW, TrackW;

        m_BarW = 0;
        ZeroMemory(&m_SliderInset, sizeof(m_SliderInset));
        ZeroMemory(&m_TrackInset, sizeof(m_TrackInset));
        if (!FrameMargins(L"widgets/scrollbar", L"slider", &Slider))
            return;
        FrameMargins(L"widgets/scrollbar", L"background-vertical", &Track);
        if (m_Engine->ElementSize(m_Style, L"widgets/scrollbar", L"hint-scrollbar-size", m_Dpi, &Hint) != S_OK)
            Hint.cx = 0;
        m_Engine->FrameInsets(m_Style, L"widgets/scrollbar", L"slider", m_Dpi, &m_SliderInset);
        m_Engine->FrameInsets(m_Style, L"widgets/scrollbar", L"background-vertical", m_Dpi, &m_TrackInset);
        HandleW = max(Hint.cx, Slider.Left + Slider.Right);
        TrackW = max(Hint.cx, Track.Left + Track.Right);
        m_BarW = max(TrackW + m_TrackInset.Left + m_TrackInset.Right,
                     HandleW + m_SliderInset.Left + m_SliderInset.Right);
    }

    VOID BuildCategories()
    {
        KOCATEGORY Category;
        WCHAR szText[64];

        m_Categories.SetCount(0);
        if (m_Page == 0)
        {
            LoadStringW(hExplorerInstance, IDS_KO_FAVORITES, szText, _countof(szText));
            Category.Text = szText;
            Category.Glyph = L"star_20_regular";
            Category.Folder = NULL;
            m_Categories.Add(Category);
            LoadStringW(hExplorerInstance, IDS_KO_ALLAPPS, szText, _countof(szText));
            Category.Text = szText;
            Category.Glyph = L"apps_20_regular";
            m_Categories.Add(Category);
            for (SIZE_T i = 0; m_Data.Root && i < m_Data.Root->Children.GetCount(); i++)
            {
                SM2ITEM *pFolder = m_Data.Root->Children[i];
                CAtlArray<SM2ITEM *> Apps;

                if (!pFolder->bFolder)
                    continue;
                KoCollectApps(pFolder, Apps);
                if (!Apps.GetCount())
                    continue;
                Category.Text = pFolder->szName;
                Category.Glyph = NULL;
                Category.Folder = pFolder;
                m_Categories.Add(Category);
            }
        }
        else
        {
            static const struct
            {
                UINT Label;
                PCWSTR Glyph;
            } Places[] = { { IDS_KO_COMPUTER, L"desktop_20_regular" },
                           { IDS_KO_HISTORY, L"history_20_regular" },
                           { IDS_KO_FREQUENT, L"clock_20_regular" } };

            for (UINT i = 0; i < _countof(Places); i++)
            {
                LoadStringW(hExplorerInstance, Places[i].Label, szText, _countof(szText));
                Category.Text = szText;
                Category.Glyph = Places[i].Glyph;
                Category.Folder = NULL;
                m_Categories.Add(Category);
            }
        }
    }

    VOID AddEntry(KOKIND Kind, SM2ITEM *pItem, INT Place, PCWSTR pszText)
    {
        KOENTRY Entry;

        Entry.Kind = Kind;
        Entry.Item = pItem;
        Entry.Place = Place;
        Entry.Text = pszText;
        m_Entries.Add(Entry);
    }

    VOID AddPlace(INT nCmd, UINT Label, int csidl)
    {
        WCHAR szText[64], szPath[MAX_PATH];
        SM2ITEM *pItem;

        if (csidl >= 0 && FAILED(SHGetFolderPathW(NULL, csidl, NULL, SHGFP_TYPE_CURRENT, szPath)))
            return;
        pItem = new SM2ITEM;
        if (!pItem)
            return;
        LoadStringW(hExplorerInstance, Label, szText, _countof(szText));
        pItem->szName = szText;
        if (csidl >= 0)
            pItem->szPath = szPath;
        else
        {
            GetSystemDirectoryW(szPath, _countof(szPath));
            PathAppendW(szPath, L"SystemSettings.exe");
            pItem->szPath = szPath;
        }
        m_Places.Add(pItem);
        AddEntry(KOK_PLACE, pItem, nCmd, szText);
    }

    VOID BuildEntries()
    {
        CAtlArray<SM2ITEM *> Apps;

        m_Entries.SetCount(0);
        ClearPlaces();
        m_Scroll = 0;
        if (!m_Query.IsEmpty())
        {
            const CAtlArray<SM2ITEM *> *Results = StartMenu2_Search(m_Query);
            WCHAR szText[64];

            if (Results && Results->GetCount())
            {
                LoadStringW(hExplorerInstance, IDS_KO_RESULTS, szText, _countof(szText));
                AddEntry(KOK_SECTION, NULL, 0, szText);
                for (SIZE_T i = 0; i < Results->GetCount(); i++)
                    AddEntry(KOK_APP, (*Results)[i], 0, (*Results)[i]->szName);
            }
        }
        else if (m_Page == 0 && m_Category == 0)
        {
            for (SIZE_T i = 0; i < m_Favorites.GetCount(); i++)
                AddEntry(KOK_APP, m_Favorites[i], 0, m_Favorites[i]->szName);
        }
        else if (m_Page == 0)
        {
            if (m_Category == 1 && m_Data.Root)
                KoCollectApps(m_Data.Root, Apps);
            else if (m_Category > 1 && (SIZE_T)m_Category < m_Categories.GetCount())
                KoCollectApps(m_Categories[m_Category].Folder, Apps);
            if (Apps.GetCount() > 1)
                qsort(Apps.GetData(), Apps.GetCount(), sizeof(SM2ITEM *), KoCompareItems);
            for (SIZE_T i = 0; i < Apps.GetCount(); i++)
            {
                if (m_Category == 1)
                {
                    WCHAR Letter[2] = { (WCHAR)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)Apps[i]->szName[0]), 0 };

                    if (!m_Entries.GetCount() || m_Entries[m_Entries.GetCount() - 1].Kind == KOK_APP)
                    {
                        if (!i || towupper(Apps[i - 1]->szName[0]) != Letter[0])
                            AddEntry(KOK_SECTION, NULL, 0, Letter);
                    }
                }
                AddEntry(KOK_APP, Apps[i], 0, Apps[i]->szName);
            }
        }
        else if (m_Category == 0)
        {
            AddPlace(SM2C_CONTROL, IDS_KO_SETTINGS, -1);
            AddPlace(SM2C_PROFILE, IDS_KO_HOME, CSIDL_PROFILE);
            AddPlace(SM2C_DOCUMENTS, IDS_KO_DOCUMENTS, CSIDL_PERSONAL);
            AddPlace(SM2C_PICTURES, IDS_KO_PICTURES, CSIDL_MYPICTURES);
            AddPlace(SM2C_MUSIC, IDS_KO_MUSIC, CSIDL_MYMUSIC);
            AddPlace(SM2C_COMPUTER, IDS_KO_THISPC, CSIDL_DRIVES);
        }
        else
        {
            const CAtlArray<SM2ITEM *> *List = m_Category == 1 ? m_Data.RecentFiles : m_Data.Recent;

            for (SIZE_T i = 0; List && i < List->GetCount(); i++)
                AddEntry(KOK_APP, (*List)[i], 0, (*List)[i]->szName);
        }
        m_Current = -1;
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            if (m_Entries[i].Kind != KOK_SECTION)
            {
                m_Current = (INT)i;
                break;
            }
        }
    }

    BOOL IsGrid() const
    {
        return m_Query.IsEmpty() && m_Page == 0 && m_Category == 0;
    }

    INT EntryHeight(SIZE_T i) const
    {
        return m_Entries[i].Kind == KOK_SECTION ? m_CompactH : m_ListH;
    }

    INT ContentHeight()
    {
        INT Height = m_ListItem.Top + m_ListItem.Bottom;

        if (IsGrid())
        {
            INT Columns = max(1, (INT)((m_rcContent.right - m_rcContent.left - m_Pad.Left - m_Pad.Right) / m_Cell));
            return Height + (INT)((m_Entries.GetCount() + Columns - 1) / Columns) * m_Cell;
        }
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
            Height += EntryHeight(i);
        return Height;
    }

    VOID LayoutLeave(HDC hdc)
    {
        static const struct
        {
            INT Cmd;
            UINT Label;
            PCWSTR Glyph;
        } Actions[] = { { SM2F_SLEEP, IDS_KO_SLEEP, L"weather_moon_20_regular" },
                        { SM2F_HIBERNATE, IDS_KO_HIBERNATE, L"sleep_20_regular" },
                        { SM2F_RESTART, IDS_KO_RESTART, L"arrow_counterclockwise_20_regular" },
                        { SM2F_SHUTDOWN, IDS_KO_SHUTDOWN, L"power_20_regular" } };
        INT Spacing = m_Pad.Left, Small = Sc(4), IconSm = Sc(22), Grid = Sc(18), RowW = 0, Right, MaxW, TextW, OverflowW;
        INT OverflowIconW = max(Grid, IconSm) + m_Tool.Left + m_Tool.Right, Top, Bottom;
        WCHAR szText[64];

        m_Leave.SetCount(0);
        for (UINT i = 0; i < _countof(Actions); i++)
        {
            KOLEAVE Leave;

            if ((Actions[i].Cmd == SM2F_SLEEP || Actions[i].Cmd == SM2F_HIBERNATE) &&
                !StartMenu2_IsPowerCommandAllowed(Actions[i].Cmd))
            {
                continue;
            }
            Leave.Cmd = Actions[i].Cmd;
            Leave.Label = Actions[i].Label;
            Leave.Glyph = Actions[i].Glyph;
            LoadStringW(hExplorerInstance, Leave.Label, szText, _countof(szText));
            TextW = TextWidth(hdc, m_hFont, szText);
            SetRect(&Leave.rc, 0, 0, max(Grid + m_Tool.Left + m_Tool.Right, m_Tool.Left + IconSm + Small + TextW + m_Tool.Right), 0);
            RowW += Leave.rc.right + (m_Leave.GetCount() ? Spacing : 0);
            m_Leave.Add(Leave);
        }
        LoadStringW(hExplorerInstance, IDS_KO_SESSION, szText, _countof(szText));
        OverflowW = m_Tool.Left + IconSm + Small + TextWidth(hdc, m_hFont, szText) + m_Tool.Right;
        MaxW = (m_rcFooter.right - m_rcFooter.left) - m_Pad.Left - m_Pad.Right - m_SideW - Spacing;
        m_bCollapseButtons = RowW + OverflowIconW + Spacing > MaxW;
        m_bCollapseOverflow = !m_bCollapseButtons && RowW + OverflowW + Spacing > MaxW;

        Top = m_rcFooter.top + 2 * Small;
        Bottom = Top + m_LeaveH;
        Right = m_rcFooter.right - m_Pad.Right;
        SetRect(&m_rcOverflow, Right - (m_bCollapseOverflow || m_bCollapseButtons ? OverflowIconW : OverflowW), Top,
                Right, Bottom);
        Right = m_rcOverflow.left - 2 * Spacing;
        for (SIZE_T i = m_Leave.GetCount(); i-- > 0;)
        {
            INT Width = m_Leave[i].rc.right;

            SetRect(&m_Leave[i].rc, Right - Width, Top, Right, Bottom);
            Right -= Width + Spacing;
        }
    }

    VOID Layout()
    {
        INT Small = Sc(4), Spacing = m_Pad.Left, ContentW, X0, X1, Y, LayoutH, LayoutTop, SideBarW, InitialSideH;
        HDC hdc;
        MONITORINFO Monitor = { sizeof(Monitor) };

        GetMonitorInfoW(MonitorFromWindow(m_hwndPanel, MONITOR_DEFAULTTONEAREST), &Monitor);
        SideBarW = m_SideW + m_Pad.Left;
        ContentW = m_Cell * m_Columns + m_Pad.Left + m_Pad.Right;
        m_Size.cx = (m_Dialog.Left - m_Pad.Left) + SideBarW + m_VLine.cx + ContentW + (m_Dialog.Right - m_Pad.Right);

        InitialSideH = m_ListItem.Top + m_ListItem.Bottom;
        for (SIZE_T i = 0; i < m_Categories.GetCount(); i++)
            InitialSideH += m_CategoryH + (i ? Small : 0);
        m_ContentH = max(m_ListItem.Top + m_Cell * m_GridRows + m_ListItem.Bottom,
                         min(InitialSideH, (Monitor.rcWork.bottom - Monitor.rcWork.top) * 3 / 4));
        m_Size.cy = m_Dialog.Top + m_HeaderH + m_ContentH + m_FooterH + (m_Dialog.Bottom - m_Pad.Bottom);

        SetRect(&m_rcHeader, 0, 0, m_Size.cx, m_Dialog.Top + m_HeaderH);
        X0 = m_Dialog.Left + m_Pad.Left;
        X1 = m_Size.cx - m_Dialog.Right - m_Pad.Right;
        LayoutH = max(m_SearchH, m_ToolH);
        LayoutTop = m_Dialog.Top + (m_HeaderH - m_Dialog.Bottom - LayoutH) / 2;
        SetRect(&m_rcAvatar, X0, LayoutTop, X0 + LayoutH, LayoutTop + LayoutH);
        SetRect(&m_rcName, m_rcAvatar.right + Spacing, LayoutTop, X0 + m_SideW - m_Pad.Left, LayoutTop + LayoutH);
        Y = LayoutTop + (LayoutH - m_ToolH) / 2;
        SetRect(&m_rcPin, X1 - m_ToolW, Y, X1, Y + m_ToolH);
        SetRect(&m_rcConfigure, m_rcPin.left - Spacing - m_ToolW, Y, m_rcPin.left - Spacing, Y + m_ToolH);
        Y = LayoutTop + (LayoutH - m_SearchH) / 2;
        SetRect(&m_rcSearch, m_rcName.right + m_Pad.Left, Y, m_rcConfigure.left - Spacing, Y + m_SearchH);

        SetRect(&m_rcBody, m_Dialog.Left - m_Pad.Left, m_rcHeader.bottom, m_Size.cx - (m_Dialog.Right - m_Pad.Right),
                m_Size.cy - (m_Dialog.Bottom - m_Pad.Bottom));
        SetRect(&m_rcSide, m_rcBody.left, m_rcBody.top, m_rcBody.left + SideBarW, m_rcBody.top + m_ContentH);
        SetRect(&m_rcLine, m_rcSide.right, m_rcSide.top, m_rcSide.right + m_VLine.cx, m_rcSide.bottom);
        SetRect(&m_rcContent, m_rcLine.right, m_rcSide.top, m_rcBody.right, m_rcSide.bottom);
        SetRect(&m_rcFooter, m_rcBody.left, m_rcSide.bottom, m_rcBody.right, m_rcBody.bottom);
        for (INT i = 0; i < 2; i++)
        {
            SetRect(&m_rcTabs[i], m_rcFooter.left + m_Pad.Left + i * m_TabW, m_rcFooter.top,
                    m_rcFooter.left + m_Pad.Left + (i + 1) * m_TabW, m_rcFooter.bottom);
        }
        hdc = GetDC();
        LayoutLeave(hdc);
        ReleaseDC(hdc);
        if (!m_Query.IsEmpty())
        {
            m_rcSide.right = m_rcSide.left;
            m_rcLine.left = m_rcLine.right = m_rcSide.left;
            m_rcContent.left = m_rcBody.left;
            m_rcContent.bottom = m_rcBody.bottom;
        }
        if (m_hwndEdit)
        {
            ::SetWindowPos(m_hwndEdit, NULL, m_rcSearch.left + m_LineEdit.Left + Sc(8) + KoRoundedIconSize(m_FontH),
                           m_rcSearch.top + (m_SearchH - m_FontH) / 2,
                           (m_rcSearch.right - m_LineEdit.Right) - (m_rcSearch.left + m_LineEdit.Left + Sc(8) +
                                                                    KoRoundedIconSize(m_FontH)),
                           m_FontH, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    RECT GridCell(SIZE_T i)
    {
        INT Avail = m_rcContent.right - m_rcContent.left, Columns = max(1, (Avail - m_Pad.Left - m_Pad.Right) / m_Cell);
        INT GridW = min(Avail, Columns * m_Cell + m_Pad.Left + m_Pad.Right);
        INT Left = m_rcContent.left + (Avail - GridW) / 2 + m_Pad.Left;
        RECT rc;

        rc.left = Left + (INT)(i % Columns) * m_Cell;
        rc.top = m_rcContent.top + m_ListItem.Top + (INT)(i / Columns) * m_Cell - m_Scroll;
        rc.right = rc.left + m_Cell;
        rc.bottom = rc.top + m_Cell;
        return rc;
    }

    RECT ListRow(SIZE_T Index)
    {
        RECT rc;
        INT Y = m_rcContent.top + m_ListItem.Top - m_Scroll;

        for (SIZE_T i = 0; i < Index; i++)
            Y += EntryHeight(i);
        SetRect(&rc, m_rcContent.left + m_Pad.Left, Y, m_rcContent.right - m_Pad.Right - (m_bBar ? m_BarW : 0),
                Y + EntryHeight(Index));
        return rc;
    }

    VOID UpdateScrollBar()
    {
        m_bBar = m_BarW > 0 && ContentHeight() > m_rcContent.bottom - m_rcContent.top;
        SetRect(&m_rcBar, m_rcContent.right - m_BarW, m_rcContent.top, m_rcContent.right, m_rcContent.bottom);
        if (!m_bBar)
            SetRectEmpty(&m_rcBar);
    }

    RECT SliderRect()
    {
        RECT rc = { m_rcBar.left + m_SliderInset.Left, m_rcBar.top + m_SliderInset.Top, m_rcBar.right - m_SliderInset.Right,
                    m_rcBar.bottom - m_SliderInset.Bottom };
        INT ViewH = m_rcContent.bottom - m_rcContent.top, Total = max(1, ContentHeight()), Area = rc.bottom - rc.top;
        INT Length = max(MulDiv(Area, ViewH, Total), MulDiv(Area, m_BarW, max(1, ViewH))), Range = Total - ViewH;

        Length = min(Length, Area);
        rc.top += Range > 0 ? MulDiv(Area - Length, m_Scroll, Range) : 0;
        rc.bottom = rc.top + Length;
        return rc;
    }

    VOID DrawScrollBar(HDC hdc)
    {
        RECT rcTrack, rcSlider;
        BOOL bHot = m_HotKind == KOH_SCROLLBAR || m_bDragBar;

        if (!m_bBar)
            return;
        if (bHot)
        {
            SetRect(&rcTrack, m_rcBar.left + m_TrackInset.Left, m_rcBar.top + m_TrackInset.Top,
                    m_rcBar.right - m_TrackInset.Right, m_rcBar.bottom - m_TrackInset.Bottom);
            DrawFrame(hdc, rcTrack, L"widgets/scrollbar", L"background-vertical", LntColorSetWindow);
        }
        rcSlider = SliderRect();
        DrawFrame(hdc, rcSlider, L"widgets/scrollbar",
                  bHot && m_Engine->HasFrame(m_Style, L"widgets/scrollbar", L"mouseover-slider") == S_OK
                      ? L"mouseover-slider" : L"slider",
                  LntColorSetWindow);
    }

    INT SideHeight()
    {
        INT Height = m_ListItem.Top + m_ListItem.Bottom;

        for (SIZE_T i = 0; i < m_Categories.GetCount(); i++)
            Height += m_CategoryH + (i ? Sc(4) : 0);
        return Height;
    }

    VOID SetSideScroll(INT Scroll)
    {
        Scroll = max(0, min(Scroll, SideHeight() - (m_rcSide.bottom - m_rcSide.top)));
        if (Scroll != m_SideScroll)
        {
            m_SideScroll = Scroll;
            InvalidateRect(NULL, FALSE);
        }
    }

    RECT EntryRect(SIZE_T i)
    {
        return IsGrid() ? GridCell(i) : ListRow(i);
    }

    RECT CategoryRect(SIZE_T i)
    {
        RECT rc;
        INT Y = m_rcSide.top + m_ListItem.Top + (INT)i * (m_CategoryH + Sc(4)) - m_SideScroll;

        SetRect(&rc, m_rcSide.left + m_Pad.Left, Y, m_rcSide.right - m_Pad.Right, Y + m_CategoryH);
        return rc;
    }

    DWORD HeadingBorders() const
    {
        return LNT_FRAME_BORDER_TOP | LNT_FRAME_BORDER_BOTTOM | (m_Borders & (LNT_FRAME_BORDER_LEFT | LNT_FRAME_BORDER_RIGHT));
    }

    VOID DrawFocusFrame(HDC hdc, const RECT &rc)
    {
        LNT_FRAME_MARGINS Margins;
        RECT rcFocus = rc;

        if (!FrameMargins(L"widgets/button", L"toolbutton-focus", &Margins))
            return;
        InflateRect(&rcFocus, Margins.Left, Margins.Top);
        DrawFrame(hdc, rcFocus, L"widgets/button", L"toolbutton-focus", LntColorSetButton);
    }

    VOID DrawToolButton(HDC hdc, const RECT &rc, KOHIT Kind, PCWSTR Glyph, BOOL bChecked, COLORREF Ink, BOOL bFocus)
    {
        INT IconSm = Sc(22);
        BOOL bPressed = bChecked || (m_PressKind == Kind && m_HotKind == Kind);

        if (bFocus && !bPressed)
            DrawFocusFrame(hdc, rc);

        if (m_HotKind == Kind && m_ToolHover)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolHover, LntColorSetButton);
        if (bPressed && m_ToolPressed)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolPressed, LntColorSetButton);
        DrawGlyph(hdc, Glyph, (rc.left + rc.right - IconSm) / 2, (rc.top + rc.bottom - IconSm) / 2, IconSm, Ink);
    }

    VOID DrawAvatar(HDC hdc, COLORREF Back, COLORREF Ink)
    {
        static const COLORREF Palette[] = { RGB(0xe9, 0x3a, 0x9a), RGB(0xe9, 0x3d, 0x58), RGB(0xe9, 0x64, 0x3a),
                                            RGB(0xef, 0x97, 0x3c), RGB(0xe8, 0xcb, 0x2d), RGB(0xb6, 0xe5, 0x21),
                                            RGB(0x3d, 0xd4, 0x25), RGB(0x00, 0xd4, 0x85), RGB(0x00, 0xd3, 0xb8),
                                            RGB(0x3d, 0xae, 0xe9), RGB(0xb8, 0x75, 0xdc), RGB(0x92, 0x6e, 0xe4) };
        PCWSTR pszName = m_Data.UserName ? m_Data.UserName : L"";
        COLORREF Accent;
        RECT rc = m_rcAvatar;
        WCHAR Initial[2] = { 0, 0 };

        Accent = Palette[KoNameHash(pszName) % (_countof(Palette) - 1)];
        if (m_HotKind == KOH_AVATAR || FocusShown(KOF_AVATAR))
        {
            InflateRect(&rc, 1, 1);
            ShellFrame::FillRoundSmooth(hdc, rc, (float)(rc.right - rc.left) / 2.0f,
                                        Color(LntColorSetSelection, LntBackgroundNormal));
            rc = m_rcAvatar;
        }
        ShellFrame::FillRoundSmooth(hdc, rc, (float)(rc.right - rc.left) / 2.0f, Accent);
        InflateRect(&rc, -1, -1);
        ShellFrame::FillRoundSmooth(hdc, rc, (float)(rc.right - rc.left) / 2.0f, Mix(Accent, Back, 18));
        if (pszName[0])
        {
            Initial[0] = (WCHAR)(UINT_PTR)CharUpperW((LPWSTR)(UINT_PTR)pszName[0]);
            DrawText2(hdc, Initial, rc, Accent, m_hFont, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        UNREFERENCED_PARAMETER(Ink);
    }

    VOID DrawHeader(HDC hdc)
    {
        COLORREF Back = Color(LntColorSetHeader, LntBackgroundNormal), Ink = Color(LntColorSetHeader, LntForegroundNormal);
        INT LabelIcon = KoRoundedIconSize(m_FontH);
        RECT rc;

        if (m_Engine->HasFrame(m_Style, L"widgets/plasmoidheading", L"header") == S_OK)
            DrawFrame(hdc, m_rcHeader, L"widgets/plasmoidheading", L"header", LntColorSetHeader, 255, HeadingBorders());
        DrawAvatar(hdc, Back, Ink);
        if (m_HotKind == KOH_NAME)
        {
            WCHAR szInfo[MAX_PATH], szHost[MAX_COMPUTERNAME_LENGTH + 1];
            DWORD cchHost = _countof(szHost);

            if (!GetComputerNameW(szHost, &cchHost))
                szHost[0] = 0;
            StringCchPrintfW(szInfo, _countof(szInfo), L"%s@%s (LiberNT)", m_Data.UserName ? m_Data.UserName : L"",
                             szHost);
            DrawText2(hdc, szInfo, m_rcName, Ink, m_hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        else if (m_Data.UserName)
        {
            DrawText2(hdc, m_Data.UserName, m_rcName, Ink, m_hHeading,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
        DrawFrame(hdc, m_rcSearch, L"widgets/lineedit", L"base", LntColorSetView);
        if (::GetFocus() == m_hwndEdit && m_Engine->HasFrame(m_Style, L"widgets/lineedit", L"focus") == S_OK)
        {
            rc = m_rcSearch;
            InflateRect(&rc, 0, 0);
            DrawFrame(hdc, rc, L"widgets/lineedit", L"focus", LntColorSetView);
        }
        DrawGlyph(hdc, LabelIcon >= Sc(20) ? L"search_20_regular" : L"search_16_regular",
                  m_rcSearch.left + Sc(8), (m_rcSearch.top + m_rcSearch.bottom - LabelIcon) / 2 +
                      (m_LineEdit.Top - m_LineEdit.Bottom) / 2,
                  LabelIcon, Color(LntColorSetView, LntForegroundNormal));
        DrawToolButton(hdc, m_rcConfigure, KOH_CONFIGURE, L"settings_20_regular", FALSE, Ink, FocusShown(KOF_CONFIGURE));
        DrawToolButton(hdc, m_rcPin, KOH_PIN, L"pin_20_regular", m_bPinned, Ink, FocusShown(KOF_PIN));
    }

    VOID DrawCategory(HDC hdc, SIZE_T i, COLORREF Ink)
    {
        RECT rc = CategoryRect(i), rcText;
        INT IconSm = Sc(22);

        if (rc.top >= m_rcSide.bottom)
            return;
        if ((INT)i == m_Category || (m_HotKind == KOH_CATEGORY && m_HotIndex == (INT)i))
            DrawFrame(hdc, rc, L"widgets/viewitem", L"hover", LntColorSetWindow, FocusShown(KOF_SIDEBAR) ? 255 : 153);
        if (m_Categories[i].Glyph)
            DrawGlyph(hdc, m_Categories[i].Glyph, rc.left + m_ListItem.Left, (rc.top + rc.bottom - IconSm) / 2, IconSm, Ink);
        else if (m_Categories[i].Folder)
        {
            HICON hIcon = ItemIcon(m_Categories[i].Folder, IconSm);

            if (hIcon)
                DrawIconEx(hdc, rc.left + m_ListItem.Left, (rc.top + rc.bottom - IconSm) / 2, hIcon, IconSm, IconSm, 0,
                           NULL, DI_NORMAL);
        }
        SetRect(&rcText, rc.left + m_ListItem.Left + IconSm + 2 * m_ListItem.Left, rc.top,
                rc.right - m_ListItem.Right - m_Descent, rc.bottom);
        DrawText2(hdc, m_Categories[i].Text, rcText, Ink, m_hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    VOID DrawEntry(HDC hdc, SIZE_T i, COLORREF Ink, COLORREF Back)
    {
        RECT rc = EntryRect(i), rcText;
        const KOENTRY &Entry = m_Entries[i];
        BOOL bDown = m_PressKind == KOH_ITEM && m_PressIndex == (INT)i && m_HotIndex == (INT)i;
        COLORREF TextInk = bDown ? Color(LntColorSetSelection, LntForegroundNormal) : Ink;
        HICON hIcon;

        if (rc.bottom <= m_rcContent.top || rc.top >= m_rcContent.bottom)
            return;
        if (Entry.Kind == KOK_SECTION)
        {
            HGDIOBJ hOld = SelectObject(hdc, m_hSection);
            SIZE Size = { 0, 0 };
            INT Top = rc.top + Sc(12), Mid;

            GetTextExtentPoint32W(hdc, Entry.Text, Entry.Text.GetLength(), &Size);
            SelectObject(hdc, hOld);
            SetRect(&rcText, rc.left, Top, min(rc.right, rc.left + Size.cx), rc.bottom);
            DrawText2(hdc, Entry.Text, rcText, Mix(Ink, Back, 191), m_hSection,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            Mid = (Top + rc.bottom - m_HLine.cy) / 2;
            if (m_HLine.cy && rcText.right + Sc(8) < rc.right)
            {
                RECT rcLine = { rcText.right + Sc(8), Mid, rc.right, Mid + m_HLine.cy };
                m_Engine->DrawElement(m_Style, hdc, &rcLine, L"widgets/line", L"horizontal-line", LntColorSetWindow,
                                      LntSvgStatusNormal);
            }
            return;
        }
        if ((INT)i == m_Current)
        {
            DrawFrame(hdc, rc, L"widgets/viewitem", bDown ? L"selected+hover" : L"hover", LntColorSetWindow,
                      ::GetFocus() == m_hwndEdit || FocusShown(KOF_CONTENT) ? 255 : 153);
        }
        if (IsGrid())
        {
            INT Icon = Sc(48), Top = rc.top + Sc(8);

            hIcon = ItemIcon(Entry.Item, Icon);
            if (hIcon)
                DrawIconEx(hdc, (rc.left + rc.right - Icon) / 2, Top, hIcon, Icon, Icon, 0, NULL, DI_NORMAL);
            SetRect(&rcText, rc.left + m_ListItem.Left, Top + Icon + m_Descent, rc.right - m_ListItem.Right,
                    Top + Icon + m_Descent + 2 * m_FontH);
            DrawText2(hdc, Entry.Text, rcText, TextInk, m_hFont, DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_EDITCONTROL);
            return;
        }
        {
            INT Icon = Sc(32);

            hIcon = ItemIcon(Entry.Item, Icon);
            if (hIcon)
                DrawIconEx(hdc, rc.left + m_ListItem.Left, (rc.top + rc.bottom - Icon) / 2, hIcon, Icon, Icon, 0, NULL,
                           DI_NORMAL);
            SetRect(&rcText, rc.left + m_ListItem.Left + Icon + 2 * m_ListItem.Left, rc.top,
                    rc.right - m_ListItem.Right - m_Descent, rc.bottom);
            DrawText2(hdc, Entry.Text, rcText, TextInk, m_hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        }
    }

    VOID DrawLeaveButton(HDC hdc, const RECT &rc, KOHIT Kind, INT Index, PCWSTR Glyph, UINT Label, BOOL bText,
                         COLORREF Ink)
    {
        INT IconSm = Sc(22), Small = Sc(4), Width, X;
        WCHAR szText[64] = L"";
        RECT rcText;
        HDC hdcScreen;

        if (FocusShown(KOF_LEAVE, Kind == KOH_OVERFLOW ? LeaveCount() - 1 : Index) &&
            !(m_PressKind == Kind && m_PressIndex == Index))
            DrawFocusFrame(hdc, rc);
        if (m_HotKind == Kind && m_HotIndex == Index && m_ToolHover)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolHover, LntColorSetButton);
        if (m_PressKind == Kind && m_PressIndex == Index && m_HotKind == Kind && m_HotIndex == Index && m_ToolPressed)
            DrawFrame(hdc, rc, L"widgets/button", m_ToolPressed, LntColorSetButton);
        if (!bText)
        {
            DrawGlyph(hdc, Glyph, (rc.left + rc.right - IconSm) / 2, (rc.top + rc.bottom - IconSm) / 2, IconSm, Ink);
            return;
        }
        LoadStringW(hExplorerInstance, Label, szText, _countof(szText));
        hdcScreen = hdc;
        Width = IconSm + Small + TextWidth(hdcScreen, m_hFont, szText);
        X = rc.left + m_Tool.Left + max(0, ((rc.right - m_Tool.Right) - (rc.left + m_Tool.Left) - Width) / 2);
        DrawGlyph(hdc, Glyph, X, (rc.top + rc.bottom - IconSm) / 2, IconSm, Ink);
        SetRect(&rcText, X + IconSm + Small, rc.top, rc.right - m_Tool.Right, rc.bottom);
        DrawText2(hdc, szText, rcText, Ink, m_hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    VOID DrawFooter(HDC hdc)
    {
        static const struct
        {
            UINT Label;
            PCWSTR Glyph;
        } Tabs[] = { { IDS_KO_APPLICATIONS, L"apps_20_regular" }, { IDS_KO_PLACES, L"compass_northwest_20_regular" } };
        COLORREF Ink = Color(LntColorSetWindow, LntForegroundNormal);
        INT IconSm = Sc(22), Small = Sc(4);

        if (m_Engine->HasFrame(m_Style, L"widgets/plasmoidheading", L"footer") == S_OK)
            DrawFrame(hdc, m_rcFooter, L"widgets/plasmoidheading", L"footer", LntColorSetWindow, 255, HeadingBorders());
        DrawFrame(hdc, m_rcTabs[m_Page], L"widgets/tabbar", L"south-active-tab", LntColorSetWindow);
        for (INT i = 0; i < 2; i++)
        {
            WCHAR szText[64];
            RECT rcText;
            INT Width, X;

            LoadStringW(hExplorerInstance, Tabs[i].Label, szText, _countof(szText));
            Width = IconSm + Small + TextWidth(hdc, m_hFont, szText);
            X = m_rcTabs[i].left + m_Tab.Left +
                max(0, ((m_rcTabs[i].right - m_Tab.Right) - (m_rcTabs[i].left + m_Tab.Left) - Width) / 2);
            DrawGlyph(hdc, Tabs[i].Glyph, X,
                      m_rcTabs[i].top + m_Tab.Top +
                          ((m_rcTabs[i].bottom - m_Tab.Bottom) - (m_rcTabs[i].top + m_Tab.Top) - IconSm) / 2,
                      IconSm, Ink);
            SetRect(&rcText, X + IconSm + Small, m_rcTabs[i].top + m_Tab.Top, m_rcTabs[i].right - m_Tab.Right,
                    m_rcTabs[i].bottom - m_Tab.Bottom);
            DrawText2(hdc, szText, rcText, Ink, m_hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            if (i == m_Page && FocusShown(KOF_TABS))
            {
                INT Bottom = (rcText.top + rcText.bottom + m_FontH) / 2;
                RECT rcLine = { rcText.left, Bottom, min(rcText.right, rcText.left + TextWidth(hdc, m_hFont, szText)),
                                Bottom + 1 };
                HBRUSH hbr = CreateSolidBrush(Color(LntColorSetSelection, LntBackgroundNormal));

                FillRect(hdc, &rcLine, hbr);
                DeleteObject(hbr);
            }
        }
        if (!m_bCollapseButtons)
        {
            for (SIZE_T i = 0; i < m_Leave.GetCount(); i++)
                DrawLeaveButton(hdc, m_Leave[i].rc, KOH_LEAVE, (INT)i, m_Leave[i].Glyph, m_Leave[i].Label, TRUE, Ink);
        }
        DrawLeaveButton(hdc, m_rcOverflow, KOH_OVERFLOW, 0, L"sign_out_20_regular", IDS_KO_SESSION,
                        !m_bCollapseButtons && !m_bCollapseOverflow, Ink);
    }

    VOID Paint(HDC hdc)
    {
        COLORREF Back = Color(LntColorSetWindow, LntBackgroundNormal), Ink = Color(LntColorSetWindow, LntForegroundNormal);
        HRGN hClip;

        SetBkMode(hdc, TRANSPARENT);
        DrawHeader(hdc);
        ShellPlasmaPrintChildren(m_hWnd, hdc, Color(LntColorSetView, LntForegroundNormal));
        if (m_Query.IsEmpty())
        {
            hClip = CreateRectRgnIndirect(&m_rcSide);
            SelectClipRgn(hdc, hClip);
            for (SIZE_T i = 0; i < m_Categories.GetCount(); i++)
                DrawCategory(hdc, i, Ink);
            SelectClipRgn(hdc, NULL);
            DeleteObject(hClip);
            if (m_VLine.cx)
                m_Engine->DrawElement(m_Style, hdc, &m_rcLine, L"widgets/line", L"vertical-line", LntColorSetWindow,
                                      LntSvgStatusNormal);
        }
        hClip = CreateRectRgnIndirect(&m_rcContent);
        SelectClipRgn(hdc, hClip);
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
            DrawEntry(hdc, i, Ink, Back);
        DrawScrollBar(hdc);
        if (!m_Query.IsEmpty() && !m_Entries.GetCount())
        {
            WCHAR szText[64];

            LoadStringW(hExplorerInstance, IDS_KO_NOMATCH, szText, _countof(szText));
            DrawText2(hdc, szText, m_rcContent, Ink, m_hHeading, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
        SelectClipRgn(hdc, NULL);
        DeleteObject(hClip);
        if (m_Query.IsEmpty())
            DrawFooter(hdc);
    }

    static VOID PaintContent(PVOID Context, HDC hdc)
    {
        ((CKickoffWnd *)Context)->Paint(hdc);
    }

    VOID Redraw()
    {
        if (m_hbmFrame)
            DeleteObject(m_hbmFrame);
        m_hbmFrame = m_Style && m_Engine ? ShellComposePlasmaDialog(m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders,
                                                                    PaintContent, this)
                                         : NULL;
        if (m_hbmFrame)
            ShellPlasmaSlideLayered(m_hWnd, m_hbmFrame, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen,
                                    m_SlideValue);
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        PAINTSTRUCT ps;

        BeginPaint(&ps);
        EndPaint(&ps);
        Redraw();
        return 0;
    }

    LRESULT OnPrintClient(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        HDC hdcMem;
        HGDIOBJ hOld;

        if (!m_hbmFrame)
            return 0;
        hdcMem = CreateCompatibleDC((HDC)wParam);
        if (!hdcMem)
            return 0;
        hOld = SelectObject(hdcMem, m_hbmFrame);
        BitBlt((HDC)wParam, 0, 0, m_Size.cx, m_Size.cy, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOld);
        DeleteDC(hdcMem);
        return 0;
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return 1;
    }

    INT ViewHeight() const
    {
        return m_rcContent.bottom - m_rcContent.top;
    }

    VOID SetScroll(INT Scroll)
    {
        INT Max = max(0, ContentHeight() - ViewHeight());

        Scroll = max(0, min(Scroll, Max));
        if (Scroll != m_Scroll)
        {
            m_Scroll = Scroll;
            InvalidateRect(NULL, FALSE);
        }
    }

    VOID EnsureVisible(INT i)
    {
        RECT rc;

        if (i < 0)
            return;
        rc = EntryRect(i);
        if (rc.top < m_rcContent.top)
            SetScroll(m_Scroll - (m_rcContent.top - rc.top));
        else if (rc.bottom > m_rcContent.bottom)
            SetScroll(m_Scroll + (rc.bottom - m_rcContent.bottom));
    }

    VOID HitTest(POINT pt, KOHIT *Kind, INT *Index)
    {
        *Kind = KOH_NONE;
        *Index = -1;
        if (PtInRect(&m_rcAvatar, pt))
            *Kind = KOH_AVATAR;
        else if (PtInRect(&m_rcName, pt))
            *Kind = KOH_NAME;
        else if (PtInRect(&m_rcConfigure, pt))
            *Kind = KOH_CONFIGURE;
        else if (PtInRect(&m_rcPin, pt))
            *Kind = KOH_PIN;
        else if (m_bBar && PtInRect(&m_rcBar, pt))
            *Kind = KOH_SCROLLBAR;
        else if (PtInRect(&m_rcContent, pt))
        {
            for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
            {
                RECT rc = EntryRect(i);

                if (m_Entries[i].Kind != KOK_SECTION && PtInRect(&rc, pt))
                {
                    *Kind = KOH_ITEM;
                    *Index = (INT)i;
                    return;
                }
            }
        }
        else if (m_Query.IsEmpty() && PtInRect(&m_rcSide, pt))
        {
            for (SIZE_T i = 0; i < m_Categories.GetCount(); i++)
            {
                RECT rc = CategoryRect(i);

                if (PtInRect(&rc, pt))
                {
                    *Kind = KOH_CATEGORY;
                    *Index = (INT)i;
                    return;
                }
            }
        }
        else if (m_Query.IsEmpty() && PtInRect(&m_rcFooter, pt))
        {
            for (INT i = 0; i < 2; i++)
            {
                if (PtInRect(&m_rcTabs[i], pt))
                {
                    *Kind = KOH_TAB;
                    *Index = i;
                    return;
                }
            }
            for (SIZE_T i = 0; !m_bCollapseButtons && i < m_Leave.GetCount(); i++)
            {
                if (PtInRect(&m_Leave[i].rc, pt))
                {
                    *Kind = KOH_LEAVE;
                    *Index = (INT)i;
                    return;
                }
            }
            if (PtInRect(&m_rcOverflow, pt))
                *Kind = KOH_OVERFLOW;
        }
    }

    VOID RefreshEntries()
    {
        BuildEntries();
        UpdateScrollBar();
        InvalidateRect(NULL, FALSE);
    }

    VOID SelectPage(INT Page)
    {
        if (Page == m_Page)
            return;
        m_Page = Page;
        m_Category = 0;
        m_SideScroll = 0;
        BuildCategories();
        RefreshEntries();
    }

    VOID SelectCategory(INT Category)
    {
        RECT rc;

        if (Category < 0 || (SIZE_T)Category >= m_Categories.GetCount())
            return;
        m_Category = Category;
        rc = CategoryRect(Category);
        if (rc.top < m_rcSide.top)
            SetSideScroll(m_SideScroll - (m_rcSide.top - rc.top));
        else if (rc.bottom > m_rcSide.bottom)
            SetSideScroll(m_SideScroll + (rc.bottom - m_rcSide.bottom));
        RefreshEntries();
    }

    VOID Activate(INT i)
    {
        const KOENTRY *pEntry;

        if (i < 0 || (SIZE_T)i >= m_Entries.GetCount() || m_Entries[i].Kind == KOK_SECTION)
            return;
        pEntry = &m_Entries[i];
        if (pEntry->Kind == KOK_PLACE)
        {
            if (pEntry->Place == SM2C_CONTROL || pEntry->Place == SM2C_COMPUTER)
                StartMenu2_OpenPlace(pEntry->Place);
            else
                ShellExecuteW(NULL, L"open", pEntry->Item->szPath, NULL, NULL, SW_SHOWNORMAL);
        }
        else
            StartMenu2_LaunchItem(pEntry->Item);
        if (!m_bPinned)
            Hide();
    }

    BOOL CreateDesktopShortcut(SM2ITEM *pItem)
    {
        WCHAR szDesktop[MAX_PATH], szTarget[MAX_PATH];
        CComPtr<IShellLinkW> pLink;
        CComPtr<IPersistFile> pFile;

        if (FAILED(SHGetFolderPathW(NULL, CSIDL_DESKTOPDIRECTORY, NULL, SHGFP_TYPE_CURRENT, szDesktop)))
            return FALSE;
        if (!lstrcmpiW(PathFindExtensionW(pItem->szPath), L".lnk"))
            return PathCombineW(szTarget, szDesktop, PathFindFileNameW(pItem->szPath)) &&
                   CopyFileW(pItem->szPath, szTarget, TRUE);
        if (FAILED(StringCchPrintfW(szTarget, _countof(szTarget), L"%s\\%s.lnk", szDesktop, (PCWSTR)pItem->szName)) ||
            FAILED(pLink.CoCreateInstance(CLSID_ShellLink, IID_IShellLinkW)) || FAILED(pLink->SetPath(pItem->szPath)) ||
            FAILED(pLink->QueryInterface(IID_PPV_ARG(IPersistFile, &pFile))))
        {
            return FALSE;
        }
        return SUCCEEDED(pFile->Save(szTarget, TRUE));
    }

    static BOOL CALLBACK NotifyTaskbarChild(HWND hwnd, LPARAM lParam)
    {
        ::PostMessageW(hwnd, (UINT)lParam, 0, 0);
        return TRUE;
    }

    VOID ShowItemMenu(INT i, POINT pt)
    {
        SM2ITEM *pItem;
        HMENU hMenu;
        WCHAR szText[128];
        CStringW Target;
        UINT uCmd;
        INT Favorite;

        if (i < 0 || (SIZE_T)i >= m_Entries.GetCount() || m_Entries[i].Kind != KOK_APP || !m_Entries[i].Item ||
            (m_Query.IsEmpty() && m_Page == 1 && m_Category == 1))
        {
            return;
        }
        pItem = m_Entries[i].Item;
        Favorite = FavoriteIndex(pItem);
        hMenu = CreatePopupMenu();
        if (!hMenu)
            return;
        LoadStringW(hExplorerInstance, Favorite >= 0 ? IDS_KO_REMOVEFAV : IDS_KO_ADDFAV, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING, KO_FAVORITE, szText);
        if (Favorite > 0 && LoadStringW(hExplorerInstance, IDS_SM2_MOVELEFT, szText, _countof(szText)))
            AppendMenuW(hMenu, MF_STRING, KO_MOVELEFT, szText);
        if (Favorite >= 0 && (SIZE_T)Favorite + 1 < m_Favorites.GetCount() &&
            LoadStringW(hExplorerInstance, IDS_SM2_MOVERIGHT, szText, _countof(szText)))
            AppendMenuW(hMenu, MF_STRING, KO_MOVERIGHT, szText);
        LoadStringW(hExplorerInstance, IDS_KO_ADDDESKTOP, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING, KO_DESKTOP, szText);
        if (!TaskbarPin_IsDisabled() && TaskbarPin_IsPinnable(pItem->szPath, &Target) && FAILED(TaskbarPin_Find(Target)))
        {
            LoadStringW(hExplorerInstance, IDS_KO_PINTASK, szText, _countof(szText));
            AppendMenuW(hMenu, MF_STRING, KO_TASKBAR, szText);
        }
        AppendMenuW(hMenu, MF_SEPARATOR, 0, NULL);
        LoadStringW(hExplorerInstance, IDS_KO_EDITAPP, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING, KO_EDIT, szText);
        LoadStringW(hExplorerInstance, IDS_KO_MANAGE, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING, KO_MANAGE, szText);
        m_bInMenu = TRUE;
        uCmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, m_hWnd, NULL);
        m_bInMenu = FALSE;
        DestroyMenu(hMenu);
        switch (uCmd)
        {
            case KO_FAVORITE:
                if (Favorite >= 0)
                {
                    for (SIZE_T j = Favorite; j + 1 < m_Favorites.GetCount(); j++)
                        m_Favorites[j] = m_Favorites[j + 1];
                    m_Favorites.SetCount(m_Favorites.GetCount() - 1);
                }
                else
                    m_Favorites.Add(pItem);
                SaveFavorites();
                if (m_Query.IsEmpty() && m_Page == 0 && m_Category == 0)
                    RefreshEntries();
                break;
            case KO_MOVELEFT:
            case KO_MOVERIGHT:
            {
                INT Other = uCmd == KO_MOVELEFT ? Favorite - 1 : Favorite + 1;

                m_Favorites[Favorite] = m_Favorites[Other];
                m_Favorites[Other] = pItem;
                SaveFavorites();
                if (m_Query.IsEmpty() && m_Page == 0 && m_Category == 0)
                    RefreshEntries();
                break;
            }
            case KO_DESKTOP:
                CreateDesktopShortcut(pItem);
                break;
            case KO_TASKBAR:
                if (SUCCEEDED(TaskbarPin_Create(pItem->szPath)))
                    EnumChildWindows(m_hwndTray, NotifyTaskbarChild, RegisterWindowMessageW(TASKBAR_PIN_CHANGED_MESSAGE));
                break;
            case KO_EDIT:
                if (!m_bPinned)
                    Hide();
                SHObjectProperties(NULL, SHOP_FILEPATH, pItem->szPath, NULL);
                break;
            case KO_MANAGE:
                if (!m_bPinned)
                    Hide();
                ShellExecuteW(NULL, NULL, L"ms-settings:appsfeatures", NULL, NULL, SW_SHOWNORMAL);
                break;
        }
    }

    VOID ShowSessionMenu()
    {
        HMENU hMenu = CreatePopupMenu();
        WCHAR szText[64];
        UINT uCmd;
        POINT pt = { m_rcOverflow.right, m_rcOverflow.top };

        if (!hMenu)
            return;
        if (m_bCollapseButtons)
        {
            for (SIZE_T i = 0; i < m_Leave.GetCount(); i++)
            {
                LoadStringW(hExplorerInstance, m_Leave[i].Label, szText, _countof(szText));
                AppendMenuW(hMenu, MF_STRING, 0x100 + m_Leave[i].Cmd, szText);
            }
        }
        LoadStringW(hExplorerInstance, IDS_KO_LOCK, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING, KO_LOCK, szText);
        LoadStringW(hExplorerInstance, IDS_KO_LOGOUT, szText, _countof(szText));
        AppendMenuW(hMenu, MF_STRING, KO_LOGOUT, szText);
        ClientToScreen(&pt);
        m_bInMenu = TRUE;
        uCmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_BOTTOMALIGN | TPM_NONOTIFY, pt.x, pt.y, 0,
                              m_hWnd, NULL);
        m_bInMenu = FALSE;
        DestroyMenu(hMenu);
        if (!uCmd)
            return;
        Hide();
        if (uCmd == KO_LOCK)
            StartMenu2_DoPowerCommand(m_hwndTray, SM2F_LOCK);
        else if (uCmd == KO_LOGOUT)
            StartMenu2_DoPowerCommand(m_hwndTray, SM2F_LOGOFF);
        else
            StartMenu2_DoPowerCommand(m_hwndTray, (INT)uCmd - 0x100);
    }

    VOID Trigger(KOHIT Kind, INT Index)
    {
        switch (Kind)
        {
            case KOH_AVATAR:
                Hide();
                ShellExecuteW(NULL, NULL, L"ms-settings:yourinfo", NULL, NULL, SW_SHOWNORMAL);
                break;
            case KOH_CONFIGURE:
                Hide();
                ShellExecuteW(NULL, NULL, L"ms-settings:personalization-start", NULL, NULL, SW_SHOWNORMAL);
                break;
            case KOH_PIN:
                m_bPinned = !m_bPinned;
                InvalidateRect(NULL, FALSE);
                break;
            case KOH_CATEGORY:
                SelectCategory(Index);
                break;
            case KOH_ITEM:
                Activate(Index);
                break;
            case KOH_TAB:
                SelectPage(Index);
                break;
            case KOH_LEAVE:
            {
                INT Cmd = m_Leave[Index].Cmd;

                if (!m_bPinned)
                    Hide();
                StartMenu2_DoPowerCommand(m_hwndTray, Cmd);
                break;
            }
            case KOH_OVERFLOW:
                ShowSessionMenu();
                break;
            default:
                break;
        }
    }

    VOID DragScroll(INT Y)
    {
        RECT rcSlider = SliderRect();
        INT Area = (m_rcBar.bottom - m_SliderInset.Bottom) - (m_rcBar.top + m_SliderInset.Top);
        INT Free = Area - (rcSlider.bottom - rcSlider.top), Range = ContentHeight() - ViewHeight();

        if (Free > 0)
            SetScroll(MulDiv(Y - m_DragOffset - (m_rcBar.top + m_SliderInset.Top), Range, Free));
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        KOHIT Kind;
        INT Index;

        if (m_bDragBar)
        {
            DragScroll(pt.y);
            return 0;
        }
        if (!m_bTracking)
        {
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, m_hWnd, 0 };

            m_bTracking = TrackMouseEvent(&Track);
        }
        HitTest(pt, &Kind, &Index);
        if (Kind == KOH_ITEM && Index != m_Current)
            m_Current = Index;
        if (Kind != m_HotKind || Index != m_HotIndex || Kind == KOH_ITEM)
        {
            m_HotKind = Kind;
            m_HotIndex = Index;
            InvalidateRect(NULL, FALSE);
        }
        return 0;
    }

    LRESULT OnMouseLeave(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_bTracking = FALSE;
        m_HotKind = KOH_NONE;
        m_HotIndex = -1;
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

        HitTest(pt, &m_PressKind, &m_PressIndex);
        m_HotKind = m_PressKind;
        m_HotIndex = m_PressIndex;
        if (m_PressKind == KOH_SCROLLBAR)
        {
            RECT rcSlider = SliderRect();

            if (pt.y < rcSlider.top)
                SetScroll(m_Scroll - ViewHeight());
            else if (pt.y >= rcSlider.bottom)
                SetScroll(m_Scroll + ViewHeight());
            else
            {
                m_bDragBar = TRUE;
                m_DragOffset = pt.y - rcSlider.top;
            }
        }
        if (m_PressKind != KOH_NONE)
            SetCapture();
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        KOHIT Kind, Pressed = m_PressKind;
        INT Index, PressedIndex = m_PressIndex;

        if (GetCapture() == m_hWnd)
            ReleaseCapture();
        m_bDragBar = FALSE;
        HitTest(pt, &Kind, &Index);
        m_PressKind = KOH_NONE;
        m_PressIndex = -1;
        InvalidateRect(NULL, FALSE);
        if (Kind != KOH_NONE && Kind != KOH_SCROLLBAR && Kind == Pressed && Index == PressedIndex)
            Trigger(Kind, Index);
        return 0;
    }

    LRESULT OnRButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        KOHIT Kind;
        INT Index;

        HitTest(pt, &Kind, &Index);
        if (Kind == KOH_ITEM)
        {
            m_Current = Index;
            InvalidateRect(NULL, FALSE);
            ClientToScreen(&pt);
            ShowItemMenu(Index, pt);
        }
        return 0;
    }

    LRESULT OnMouseWheel(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        UINT Lines = 3;
        INT Delta;

        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &Lines, 0);
        Delta = GET_WHEEL_DELTA_WPARAM(wParam) * Sc(20) * (INT)Lines / WHEEL_DELTA;
        ScreenToClient(&pt);
        if (m_Query.IsEmpty() && PtInRect(&m_rcSide, pt))
            SetSideScroll(m_SideScroll - Delta);
        else
            SetScroll(m_Scroll - Delta);
        return 0;
    }

    INT GridColumns()
    {
        return IsGrid() ? max(1, (INT)((m_rcContent.right - m_rcContent.left - m_Pad.Left - m_Pad.Right) / m_Cell)) : 1;
    }

    BOOL MoveCurrent(UINT vk)
    {
        INT Count = (INT)m_Entries.GetCount(), Next = m_Current, Columns = GridColumns();

        if (!Count)
            return FALSE;
        switch (vk)
        {
            case VK_LEFT:
                if (!IsGrid() || m_Current % Columns == 0)
                    return FALSE;
                Next--;
                break;
            case VK_RIGHT:
                if (!IsGrid() || m_Current % Columns == Columns - 1)
                    return FALSE;
                Next++;
                break;
            case VK_UP:
                Next -= Columns;
                break;
            case VK_DOWN:
                Next += Columns;
                break;
            case VK_HOME:
                Next = 0;
                break;
            case VK_END:
                Next = Count - 1;
                break;
            default:
                return FALSE;
        }
        if (Next < 0 || Next >= Count)
            return FALSE;
        while (m_Entries[Next].Kind == KOK_SECTION)
        {
            Next += (vk == VK_UP || vk == VK_LEFT || vk == VK_END) ? -1 : 1;
            if (Next < 0 || Next >= Count)
                return FALSE;
        }
        m_Current = Next;
        EnsureVisible(Next);
        InvalidateRect(NULL, FALSE);
        return TRUE;
    }

    INT LeaveCount() const
    {
        return (m_bCollapseButtons ? 0 : (INT)m_Leave.GetCount()) + 1;
    }

    BOOL FocusShown(KOFOCUS Focus, INT Index = -1) const
    {
        return m_Focus == Focus && (Index < 0 || m_FocusIndex == Index) && ::GetFocus() == m_hWnd;
    }

    VOID SetFocusArea(KOFOCUS Focus, INT Index)
    {
        m_Focus = Focus;
        m_FocusIndex = Index;
        ::SetFocus(Focus == KOF_SEARCH ? m_hwndEdit : m_hWnd);
        InvalidateRect(NULL, FALSE);
    }

    VOID TabFocus(BOOL bBack)
    {
        static const KOFOCUS Order[] = { KOF_AVATAR, KOF_SEARCH, KOF_CONFIGURE, KOF_PIN,
                                         KOF_SIDEBAR, KOF_CONTENT, KOF_TABS, KOF_LEAVE };
        INT i = 0, n = _countof(Order);

        if (m_Focus == KOF_LEAVE && !bBack && m_FocusIndex + 1 < LeaveCount())
        {
            SetFocusArea(KOF_LEAVE, m_FocusIndex + 1);
            return;
        }
        if (m_Focus == KOF_LEAVE && bBack && m_FocusIndex > 0)
        {
            SetFocusArea(KOF_LEAVE, m_FocusIndex - 1);
            return;
        }
        while (i < n && Order[i] != m_Focus)
            i++;
        do
        {
            i = (i + (bBack ? n - 1 : 1)) % n;
        } while (!m_Query.IsEmpty() && (Order[i] == KOF_SIDEBAR || Order[i] == KOF_TABS || Order[i] == KOF_LEAVE));
        SetFocusArea(Order[i], Order[i] == KOF_LEAVE && bBack ? LeaveCount() - 1 : 0);
    }

    VOID ActivateFocus()
    {
        switch (m_Focus)
        {
            case KOF_AVATAR:
                Trigger(KOH_AVATAR, -1);
                break;
            case KOF_CONFIGURE:
                Trigger(KOH_CONFIGURE, -1);
                break;
            case KOF_PIN:
                Trigger(KOH_PIN, -1);
                break;
            case KOF_SEARCH:
            case KOF_CONTENT:
                Activate(m_Current);
                break;
            case KOF_LEAVE:
                if (m_FocusIndex < LeaveCount() - 1)
                    Trigger(KOH_LEAVE, m_FocusIndex);
                else
                    Trigger(KOH_OVERFLOW, 0);
                break;
            default:
                break;
        }
    }

    VOID ItemMenuFromKeyboard()
    {
        RECT rc;
        POINT pt;

        if (m_Current < 0)
            return;
        rc = EntryRect(m_Current);
        pt.x = rc.left;
        pt.y = rc.bottom;
        ClientToScreen(&pt);
        ShowItemMenu(m_Current, pt);
    }

    BOOL OnKey(UINT vk)
    {
        switch (vk)
        {
            case VK_TAB:
                TabFocus(GetKeyState(VK_SHIFT) < 0);
                return TRUE;
            case VK_ESCAPE:
                if (::GetWindowTextLengthW(m_hwndEdit))
                {
                    ::SetWindowTextW(m_hwndEdit, L"");
                    SetFocusArea(KOF_SEARCH, 0);
                }
                else
                    Hide();
                return TRUE;
            case VK_RETURN:
                ActivateFocus();
                return TRUE;
            case VK_SPACE:
                if (m_Focus == KOF_SEARCH)
                    return FALSE;
                ActivateFocus();
                return TRUE;
            case VK_APPS:
                if (m_Focus == KOF_SEARCH || m_Focus == KOF_CONTENT)
                    ItemMenuFromKeyboard();
                return TRUE;
        }
        switch (m_Focus)
        {
            case KOF_SEARCH:
                if (vk == VK_DOWN)
                {
                    SetFocusArea(KOF_CONTENT, 0);
                    return TRUE;
                }
                return FALSE;
            case KOF_AVATAR:
            case KOF_CONFIGURE:
            case KOF_PIN:
                if (vk == VK_LEFT || vk == VK_RIGHT)
                {
                    static const KOFOCUS Row[] = { KOF_AVATAR, KOF_SEARCH, KOF_CONFIGURE, KOF_PIN };
                    INT i = 0;

                    while (Row[i] != m_Focus)
                        i++;
                    i += vk == VK_RIGHT ? 1 : -1;
                    if (i >= 0 && i < (INT)_countof(Row))
                        SetFocusArea(Row[i], 0);
                }
                else if (vk == VK_DOWN)
                    SetFocusArea(m_Query.IsEmpty() ? KOF_SIDEBAR : KOF_CONTENT, 0);
                return TRUE;
            case KOF_SIDEBAR:
                if (vk == VK_UP)
                {
                    if (m_Category > 0)
                        SelectCategory(m_Category - 1);
                    else
                        SetFocusArea(KOF_SEARCH, 0);
                }
                else if (vk == VK_DOWN)
                {
                    if ((SIZE_T)m_Category + 1 < m_Categories.GetCount())
                        SelectCategory(m_Category + 1);
                    else
                        SetFocusArea(KOF_TABS, 0);
                }
                else if (vk == VK_RIGHT)
                    SetFocusArea(KOF_CONTENT, 0);
                return TRUE;
            case KOF_CONTENT:
                if (MoveCurrent(vk))
                    return TRUE;
                if (vk == VK_LEFT && m_Query.IsEmpty())
                    SetFocusArea(KOF_SIDEBAR, 0);
                else if (vk == VK_UP)
                    SetFocusArea(KOF_SEARCH, 0);
                else if (vk == VK_DOWN && m_Query.IsEmpty())
                    SetFocusArea(KOF_LEAVE, 0);
                return TRUE;
            case KOF_TABS:
                if (vk == VK_LEFT || vk == VK_RIGHT)
                    SelectPage(vk == VK_RIGHT ? 1 : 0);
                else if (vk == VK_UP)
                    SetFocusArea(KOF_SIDEBAR, 0);
                InvalidateRect(NULL, FALSE);
                return TRUE;
            case KOF_LEAVE:
                if (vk == VK_LEFT && m_FocusIndex > 0)
                    SetFocusArea(KOF_LEAVE, m_FocusIndex - 1);
                else if (vk == VK_RIGHT && m_FocusIndex + 1 < LeaveCount())
                    SetFocusArea(KOF_LEAVE, m_FocusIndex + 1);
                else if (vk == VK_UP)
                    SetFocusArea(KOF_CONTENT, 0);
                return TRUE;
        }
        return FALSE;
    }

    BOOL OnEditKey(UINT vk)
    {
        DWORD Start = 0, End = 0;

        if (vk == VK_LEFT || vk == VK_RIGHT)
        {
            ::SendMessageW(m_hwndEdit, EM_GETSEL, (WPARAM)&Start, (LPARAM)&End);
            if (vk == VK_LEFT && Start == 0 && End == 0)
            {
                SetFocusArea(KOF_AVATAR, 0);
                return TRUE;
            }
            if (vk == VK_RIGHT && Start == (DWORD)::GetWindowTextLengthW(m_hwndEdit))
            {
                SetFocusArea(KOF_CONFIGURE, 0);
                return TRUE;
            }
            return FALSE;
        }
        if (vk == VK_UP || vk == VK_HOME || vk == VK_END)
            return FALSE;
        m_Focus = KOF_SEARCH;
        return OnKey(vk);
    }

    static LRESULT CALLBACK EditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uId,
                                             DWORD_PTR dwRef)
    {
        CKickoffWnd *pThis = (CKickoffWnd *)dwRef;

        switch (uMsg)
        {
            case WM_KEYDOWN:
                if (pThis->OnEditKey((UINT)wParam))
                    return 0;
                break;
            case WM_CHAR:
                if (wParam == L'\r' || wParam == 27 || wParam == L'\t')
                    return 0;
                break;
            case WM_GETDLGCODE:
                return DLGC_WANTALLKEYS | DefSubclassProc(hWnd, uMsg, wParam, lParam);
            case WM_MOUSEWHEEL:
                return ::SendMessageW(pThis->m_hWnd, uMsg, wParam, lParam);
            case WM_SETFOCUS:
                pThis->m_Focus = KOF_SEARCH;
                ::InvalidateRect(pThis->m_hWnd, NULL, FALSE);
                break;
            case WM_KILLFOCUS:
                ::InvalidateRect(pThis->m_hWnd, NULL, FALSE);
                break;
            case WM_PRINTCLIENT:
            {
                LRESULT lr = DefSubclassProc(hWnd, uMsg, wParam, lParam);

                if (::GetWindowTextLengthW(hWnd) == 0)
                {
                    HDC hdc = (HDC)wParam;
                    WCHAR szText[64];
                    RECT rc;

                    ::GetClientRect(hWnd, &rc);
                    LoadStringW(hExplorerInstance, IDS_KO_SEARCH, szText, _countof(szText));
                    SetBkMode(hdc, TRANSPARENT);
                    pThis->DrawText2(hdc, szText, rc,
                                     pThis->Color(LntColorSetView, LntForegroundNormal, LntColorStateDisabled),
                                     pThis->m_hFont, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
                }
                return lr;
            }
        }
        return DefSubclassProc(hWnd, uMsg, wParam, lParam);
    }

    LRESULT OnKeyDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (!OnKey((UINT)wParam))
            bHandled = FALSE;
        return 0;
    }

    LRESULT OnChar(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (wParam >= L' ' && wParam != 127)
        {
            SetFocusArea(KOF_SEARCH, 0);
            ::SendMessageW(m_hwndEdit, WM_CHAR, wParam, lParam);
        }
        return 0;
    }

    LRESULT OnGetDlgCode(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        return DLGC_WANTALLKEYS;
    }

    LRESULT OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (LOWORD(wParam) == KO_IDC_SEARCH && HIWORD(wParam) == EN_CHANGE)
        {
            WCHAR szText[256];
            BOOL bWasSearching = !m_Query.IsEmpty();

            ::GetWindowTextW(m_hwndEdit, szText, _countof(szText));
            m_Query = szText;
            m_Query.Trim();
            if (m_Query.IsEmpty() && bWasSearching)
            {
                m_Page = 0;
                m_Category = 0;
                m_SideScroll = 0;
                BuildCategories();
            }
            if (bWasSearching != !m_Query.IsEmpty())
                Layout();
            RefreshEntries();
        }
        return 0;
    }

    LRESULT OnCtlColorEdit(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        HDC hdc = (HDC)wParam;

        SetTextColor(hdc, Color(LntColorSetView, LntForegroundNormal));
        SetBkColor(hdc, Color(LntColorSetView, LntBackgroundNormal));
        return (LRESULT)m_hEditBrush;
    }

    LRESULT OnActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (LOWORD(wParam) == WA_INACTIVE && !m_bInMenu && !m_bPinned && IsWindowVisible())
        {
            m_LastDismiss = GetTickCount64();
            Hide();
        }
        return 0;
    }

    LRESULT OnSetFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        if (m_Focus == KOF_SEARCH && m_hwndEdit)
            ::SetFocus(m_hwndEdit);
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnKillFocus(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        m_hwndEdit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, 0, 0, 10, 10,
                                     m_hWnd, (HMENU)(INT_PTR)KO_IDC_SEARCH, hExplorerInstance, NULL);
        if (m_hwndEdit)
        {
            SetWindowSubclass(m_hwndEdit, EditSubclassProc, 1, (DWORD_PTR)this);
            ShellPlasmaAttachChild(m_hwndEdit, m_hWnd);
        }
        return 0;
    }

    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        KillTimer(KO_TIMER_ANIM);
        if (m_hwndEdit)
            RemoveWindowSubclass(m_hwndEdit, EditSubclassProc, 1);
        m_hwndEdit = NULL;
        return 0;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        ULONGLONG Elapsed = GetTickCount64() - m_AnimT0;

        if (wParam != KO_TIMER_ANIM)
            return 0;
        m_SlideValue = ShellPlasmaSlideValue(Elapsed, FALSE);
        ShellPlasmaSlideLayered(m_hWnd, NULL, m_hwndPanel, m_uEdge, m_ptFinal, m_Size, m_SlideLen, m_SlideValue);
        if (Elapsed >= SHELL_PLASMA_SLIDE_MS)
            KillTimer(KO_TIMER_ANIM);
        return 0;
    }

    HRESULT Popup(HLNTSTYLE Style, ITrayWindow *Tray, HWND hwndTray, HWND hwndPanel, const RECT *prcBtn, UINT uPos,
                  BOOL bFromClick)
    {
        MONITORINFO Monitor = { sizeof(Monitor) };
        RECT rcTray, rcFinal;
        POINT ptRef = { prcBtn->left, prcBtn->top };
        INT x, y;

        if (IsWindowVisible() || (bFromClick && GetTickCount64() - m_LastDismiss < 300))
        {
            ShellClosePlasmaStyle(&Style);
            return S_FALSE;
        }
        TakeStyle(Style);
        m_Tray = Tray;
        m_hwndTray = hwndTray;
        m_hwndPanel = hwndPanel;
        ClearIcons();
        ClearOwned();
        if (!StartMenu2_RefreshData(&m_Data))
            ZeroMemory(&m_Data, sizeof(m_Data));
        LoadFavorites();
        CreateFonts();
        if (m_hwndEdit)
        {
            ::SendMessageW(m_hwndEdit, WM_SETFONT, (WPARAM)m_hFont, FALSE);
            ::SetWindowTextW(m_hwndEdit, L"");
        }
        m_Query.Empty();
        m_Page = 0;
        m_Category = 0;
        m_SideScroll = 0;
        m_Focus = KOF_SEARCH;
        m_FocusIndex = 0;
        m_HotKind = m_PressKind = KOH_NONE;
        m_HotIndex = m_PressIndex = -1;
        GetMonitorInfoW(MonitorFromPoint(ptRef, MONITOR_DEFAULTTONEAREST), &Monitor);
        Measure(Monitor.rcWork);
        BuildCategories();
        Layout();
        RefreshEntries();

        ::GetWindowRect(hwndPanel, &rcTray);
        switch (uPos)
        {
            case ABE_TOP:
                x = prcBtn->left;
                y = rcTray.bottom;
                break;
            case ABE_LEFT:
                x = rcTray.right;
                y = prcBtn->top;
                break;
            case ABE_RIGHT:
                x = rcTray.left - m_Size.cx;
                y = prcBtn->top;
                break;
            default:
                x = prcBtn->left;
                y = rcTray.top - m_Size.cy;
                break;
        }
        x = max(Monitor.rcMonitor.left, min(x, Monitor.rcMonitor.right - m_Size.cx));
        y = max(Monitor.rcMonitor.top, min(y, Monitor.rcMonitor.bottom - m_Size.cy));
        SetRect(&rcFinal, x, y, x + m_Size.cx, y + m_Size.cy);
        m_Borders = ShellPlasmaDialogBorders(NULL, &rcFinal);
        m_ptFinal.x = x;
        m_ptFinal.y = y;
        m_uEdge = uPos;
        m_SlideLen = 8 * m_FontH;
        m_AnimT0 = GetTickCount64();

        ShellClearBackdrop(m_hWnd);
        SetWindowPos(HWND_TOPMOST, x, y, m_Size.cx, m_Size.cy, SWP_NOACTIVATE);
        ShellPlasmaShadow(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders);
        m_SlideValue = ShellPlasmaAnimations() ? 0.0 : 1.0;
        Redraw();
        ShellPlasmaBlurBehind(m_hWnd, m_Style, m_Size.cx, m_Size.cy, m_Dpi, m_Borders);
        ShowWindow(SW_SHOWNOACTIVATE);
        ::SetForegroundWindow(m_hWnd);
        ::SetFocus(m_hwndEdit);
        ShellPlasmaSlideLayered(m_hWnd, NULL, m_hwndTray, m_uEdge, m_ptFinal, m_Size, m_SlideLen, m_SlideValue);
        UpdateWindow();
        if (m_SlideValue < 1.0)
            SetTimer(KO_TIMER_ANIM, 10, NULL);
        return S_OK;
    }

    VOID Hide()
    {
        if (!IsWindow() || !IsWindowVisible())
            return;
        KillTimer(KO_TIMER_ANIM);
        if (m_hbmFrame)
        {
            ShellPlasmaSlideOutLayered(m_hbmFrame, m_Style, m_Dpi, m_Borders, m_hwndPanel, m_uEdge, m_ptFinal, m_Size,
                                       m_SlideLen);
            m_hbmFrame = NULL;
        }
        ShowWindow(SW_HIDE);
        if (m_hwndEdit)
            ::SetWindowTextW(m_hwndEdit, L"");
        ClearIcons();
        if (m_Tray)
            Tray_OnStartMenuDismissed(m_Tray);
    }

    LRESULT OnSettingsPoint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL &bHandled)
    {
        WCHAR szSettings[MAX_PATH];

        if (!IsWindowVisible())
            return 0;
        SettingsPath(szSettings, _countof(szSettings));
        for (SIZE_T i = 0; i < m_Entries.GetCount(); i++)
        {
            const KOENTRY &Entry = m_Entries[i];

            if ((Entry.Kind == KOK_APP && Entry.Item && !Entry.Item->szPath.CompareNoCase(szSettings)) ||
                (Entry.Kind == KOK_PLACE && Entry.Place == SM2C_CONTROL))
            {
                RECT rc = EntryRect(i);
                RECT rcVisible;

                if (!IntersectRect(&rcVisible, &rc, &m_rcContent))
                    continue;
                return MAKELRESULT((rcVisible.left + rcVisible.right) / 2, (rcVisible.top + rcVisible.bottom) / 2);
            }
        }
        return 0;
    }

    BEGIN_MSG_MAP(CKickoffWnd)
        MESSAGE_HANDLER(g_uKoSettingsPoint, OnSettingsPoint)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
        MESSAGE_HANDLER(WM_PRINTCLIENT, OnPrintClient)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_MOUSELEAVE, OnMouseLeave)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_RBUTTONUP, OnRButtonUp)
        MESSAGE_HANDLER(WM_MOUSEWHEEL, OnMouseWheel)
        MESSAGE_HANDLER(WM_KEYDOWN, OnKeyDown)
        MESSAGE_HANDLER(WM_CHAR, OnChar)
        MESSAGE_HANDLER(WM_GETDLGCODE, OnGetDlgCode)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_COMMAND, OnCommand)
        MESSAGE_HANDLER(WM_CTLCOLOREDIT, OnCtlColorEdit)
        MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
        MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
        MESSAGE_HANDLER(WM_KILLFOCUS, OnKillFocus)
    END_MSG_MAP()
};

static CKickoffWnd *g_pKickoff;

HRESULT Kickoff_Popup(IN ITrayWindow *Tray, IN HWND hwndTray, IN HWND hwndPanel, IN const RECT *prcStartBtn,
                      IN UINT uPosition, IN BOOL bFromClick)
{
    HLNTSTYLE Style = ShellOpenPlasmaDialogStyle(LNT_STYLE_TRANSLUCENT);

    if (!Style)
        return E_NOTIMPL;
    if (!g_pKickoff)
    {
        g_pKickoff = new CKickoffWnd();
        if (!g_pKickoff)
        {
            ShellClosePlasmaStyle(&Style);
            return E_OUTOFMEMORY;
        }
        if (!g_pKickoff->Create(NULL, CWindow::rcDefault, NULL))
        {
            delete g_pKickoff;
            g_pKickoff = NULL;
            ShellClosePlasmaStyle(&Style);
            return E_FAIL;
        }
    }
    return g_pKickoff->Popup(Style, Tray, hwndTray, hwndPanel, prcStartBtn, uPosition, bFromClick);
}

BOOL Kickoff_IsVisible(VOID)
{
    return g_pKickoff && g_pKickoff->IsWindow() && g_pKickoff->IsWindowVisible();
}

VOID Kickoff_Hide(VOID)
{
    if (g_pKickoff)
        g_pKickoff->Hide();
}

VOID Kickoff_Destroy(VOID)
{
    if (g_pKickoff)
    {
        if (g_pKickoff->IsWindow())
            g_pKickoff->DestroyWindow();
        delete g_pKickoff;
        g_pKickoff = NULL;
    }
}
