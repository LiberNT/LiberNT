/*
 * PROJECT:     ReactOS Explorer
 * LICENSE:     LGPL-2.1-or-later (https://spdx.org/licenses/LGPL-2.1-or-later)
 * PURPOSE:     Tray window implementation
 * COPYRIGHT:   Copyright 2006-2007 Thomas Weidenmueller <w3seek@reactos.org>
 *              Copyright 2018-2025 Katayama Hirofumi MZ <katayama.hirofumi.mz@gmail.com>
 *              Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <math.h>
#include <menuglyphs.h>
#include <commoncontrols.h>
#include <cfgmgr32.h>
#include <regstr.h>
#include "appbar.h"
#include <dwmapi.h>
#include <libernt/dwmframe.h>
#include <libernt/shelltoast.h>
#include <libernt/windowrefit.h>

HRESULT TrayWindowCtxMenuCreator(ITrayWindow * TrayWnd, IContextMenu ** ppCtxMenu);

#define WM_APP_TRAYDESTROY    (WM_APP + 0x100)
#define WM_APP_THEME_RELAYOUT (WM_APP + 0x101)
#define TWM_UPDATEDOCKSOLID   (WM_APP + 0x104)
#define TWM_SETDOCKPROGRESS   (WM_APP + 0x105)
#define TWM_HOLDDOCKBAND      (WM_APP + 0x106)
#define TWM_SETDOCKLUMA       (WM_APP + 0x107)

#define TIMER_ID_AUTOHIDE 1
#define TIMER_ID_MOUSETRACK 2
#define TIMER_ID_DOCKBAND 3
#define TIMER_ID_DOCKLUMA 4
#define DOCK_BAND_MS 320
#define DOCK_LUMA_MS 420
#define MOUSETRACK_INTERVAL 100
#define AUTOHIDE_DELAY_HIDE 2000
#define AUTOHIDE_DELAY_SHOW 50
#define AUTOHIDE_INTERVAL_ANIMATING 10

#define AUTOHIDE_SPEED_SHOW 10
#define AUTOHIDE_SPEED_HIDE 1

#define TIMER_ID_STARTLOGO 1
#define STARTLOGO_INTERVAL 15
#define STARTLOGO_PRESS_MS 50
#define STARTLOGO_RELEASE_MS 250
#define STARTLOGO_PRESSED_SCALE (5.0 / 6.0)

#define AUTOHIDE_HIDDEN 0
#define AUTOHIDE_SHOWING 1
#define AUTOHIDE_SHOWN 2
#define AUTOHIDE_HIDING 3

#define IDHK_RUN 0x1f4
#define IDHK_MINIMIZE_ALL 0x1f5
#define IDHK_RESTORE_ALL 0x1f6
#define IDHK_HELP 0x1f7
#define IDHK_EXPLORE 0x1f8
#define IDHK_FIND 0x1f9
#define IDHK_FIND_COMPUTER 0x1fa
#define IDHK_NEXT_TASK 0x1fb
#define IDHK_PREV_TASK 0x1fc
#define IDHK_SYS_PROPERTIES 0x1fd
#define IDHK_DESKTOP 0x1fe
#define IDHK_PAGER 0x1ff
#define IDHK_ACTIVATE_TASK 0x209
#define IDHK_QUICK_SETTINGS 0x20a
#define IDHK_SETTINGS 0x20b
#define IDHK_ACCESSIBILITY 0x20c
#define IDHK_SCREENSHOT 0x20d

enum { NONE, TILED, CASCADED } g_Arrangement = NONE;

struct WINDOWPOSBACKUPDATA
{
    HWND hwnd;
    WINDOWPLACEMENT wplt;
};
CSimpleArray<WINDOWPOSBACKUPDATA> g_WindowPosBackup;

static BOOL CALLBACK BackupWindowsPosProc(HWND hwnd, LPARAM lParam)
{
    WINDOWPOSBACKUPDATA wposdata;
    HWND hDesk = GetDesktopWindow();
    if (IsWindowVisible(hwnd) && !IsIconic(hwnd) && (hwnd != hDesk))
    {
        wposdata.hwnd = hwnd;
        wposdata.wplt.length = sizeof(wposdata.wplt);
        GetWindowPlacement(hwnd, &(wposdata.wplt));
        g_WindowPosBackup.Add(wposdata);
    }

    return TRUE;
}

VOID BackupWindowPos()
{
    EnumWindows(BackupWindowsPosProc, NULL);
}

VOID RestoreWindowPos()
{
    g_Arrangement = NONE;

    for (INT i = g_WindowPosBackup.GetSize() - 1; i >= 0; --i)
    {
        SetWindowPlacement(g_WindowPosBackup[i].hwnd, &(g_WindowPosBackup[i].wplt));
    }

    g_WindowPosBackup.RemoveAll();
}

static BOOL IsRaisedDesktop(HWND hwnd)
{
    return ::GetPropW(hwnd, L"DesktopWindow") != NULL;
}

static BOOL ShouldMinimize(HWND hwnd)
{
    if (!::IsWindowVisible(hwnd) || ::IsIconic(hwnd) || !::IsWindowEnabled(hwnd) || ::IsHungAppWindow(hwnd) ||
        ShellTrayOnPanel(hwnd))
    {
        return FALSE;
    }

    DWORD style = (DWORD)::GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (!(style & WS_MINIMIZEBOX))
        return FALSE;
    if ((style & (WS_CAPTION | WS_SYSMENU)) != (WS_CAPTION | WS_SYSMENU))
        return TRUE;

    HMENU hMenu = ::GetSystemMenu(hwnd, FALSE);
    if (!hMenu)
        return FALSE;
    UINT state = ::GetMenuState(hMenu, SC_MINIMIZE, MF_BYCOMMAND);
    return state == (UINT)-1 || !(state & MF_DISABLED);
}

BOOL CanBeMinimized(HWND hwnd)
{
    if (!IsRaisedDesktop(hwnd) && ::IsWindowVisible(hwnd) && !::IsIconic(hwnd) && ::IsWindowEnabled(hwnd) &&
        !::IsHungAppWindow(hwnd) && !ShellTrayOnPanel(hwnd))
    {
        if (::GetClassLongPtrW(hwnd, GCW_ATOM) == (ULONG_PTR)WC_DIALOG)
            return TRUE;

        DWORD exstyle = (DWORD)::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (!(exstyle & WS_EX_TOPMOST))
            return TRUE;
    }
    return FALSE;
}

struct EFFECTIVE_INFO
{
    HWND hwndFound;
    HWND hwndDesktop;
    HWND hwndProgman;
    HWND hTrayWnd;
    BOOL bMustBeInMonitor;
};

static BOOL CALLBACK
FindEffectiveProc(HWND hwnd, LPARAM lParam)
{
    EFFECTIVE_INFO *pei = (EFFECTIVE_INFO *)lParam;

    if (!CanBeMinimized(hwnd))
        return TRUE;    // continue

    if (pei->hTrayWnd == hwnd || pei->hwndDesktop == hwnd ||
        pei->hwndProgman == hwnd)
    {
        return TRUE;    // continue
    }

    if (pei->bMustBeInMonitor)
    {
        // is the window in the nearest monitor?
        HMONITOR hMon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (hMon)
        {
            MONITORINFO info;
            ZeroMemory(&info, sizeof(info));
            info.cbSize = sizeof(info);
            if (GetMonitorInfoW(hMon, &info))
            {
                RECT rcWindow, rcMonitor, rcIntersect;
                rcMonitor = info.rcMonitor;

                GetWindowRect(hwnd, &rcWindow);

                if (!IntersectRect(&rcIntersect, &rcMonitor, &rcWindow))
                    return TRUE;    // continue
            }
        }
    }

    pei->hwndFound = hwnd;
    return FALSE;   // stop if found
}

static BOOL
IsThereAnyEffectiveWindow(BOOL bMustBeInMonitor)
{
    EFFECTIVE_INFO ei;
    ei.hwndFound = NULL;
    ei.hwndDesktop = GetDesktopWindow();
    ei.hTrayWnd = FindWindowW(L"Shell_TrayWnd", NULL);
    ei.hwndProgman = FindWindowW(L"Progman", NULL);
    ei.bMustBeInMonitor = bMustBeInMonitor;

    EnumWindows(FindEffectiveProc, (LPARAM)&ei);
    return ei.hwndFound != NULL;
}

/* Minimized window position info */
struct MINWNDPOS
{
    HWND hwnd;
    WINDOWPLACEMENT wndpl;
};
CSimpleArray<MINWNDPOS>  g_MinimizedAll;

/*
 * ITrayWindow
 */

const GUID IID_IShellDesktopTray = { 0x213e2df9, 0x9a14, 0x4328, { 0x99, 0xb1, 0x69, 0x61, 0xf9, 0x14, 0x3c, 0xe9 } };

class CStartButton
    : public CWindowImpl<CStartButton>
{
    HIMAGELIST m_ImageList;
    SIZE       m_Size;
    HFONT      m_Font;

    BOOL m_bOrbIcon;
    BOOL m_bMaterial;
    BOOL m_bModernTaskbar;
    BOOL m_bWhiteLogo;
    BOOL m_bThemeLogo;
    BOOL m_bInitialized;
    COLORREF m_crMaterial;

    HBITMAP m_OrbSource[3];
    double m_OrbNormalize[3];
    INT m_OrbSize;
    INT m_LogoSize;
    BOOL m_bPressed;
    double m_LogoScale;
    double m_AnimFrom;
    double m_AnimTo;
    ULONGLONG m_AnimStart;
    UINT m_AnimDuration;
    LONG m_PressTime;
    HLNTSTYLE m_PlasmaStyle;

public:
    CStartButton()
        : m_ImageList(NULL),
          m_Font(NULL),
          m_bOrbIcon(FALSE),
          m_bMaterial(FALSE),
          m_bModernTaskbar(FALSE),
          m_bWhiteLogo(FALSE),
          m_bThemeLogo(FALSE),
          m_bInitialized(FALSE),
          m_crMaterial(0),
          m_OrbSize(0),
          m_LogoSize(0),
          m_bPressed(FALSE),
          m_LogoScale(1.0),
          m_AnimFrom(1.0),
          m_AnimTo(1.0),
          m_AnimStart(0),
          m_AnimDuration(0),
          m_PressTime(0),
          m_PlasmaStyle(NULL)
    {
        m_Size.cx = 0;
        m_Size.cy = 0;
        for (UINT i = 0; i < _countof(m_OrbSource); ++i)
        {
            m_OrbSource[i] = NULL;
            m_OrbNormalize[i] = 1.0;
        }
    }

    virtual ~CStartButton()
    {
        ClearOrbSources();
        ClosePlasmaStyle();

        if (m_ImageList != NULL)
            ImageList_Destroy(m_ImageList);

        if (m_Font != NULL)
            DeleteObject(m_Font);
    }

    VOID ClearOrbSources()
    {
        for (UINT i = 0; i < _countof(m_OrbSource); ++i)
        {
            if (m_OrbSource[i])
                DeleteObject(m_OrbSource[i]);
            m_OrbSource[i] = NULL;
            m_OrbNormalize[i] = 1.0;
        }
        m_OrbSize = 0;
    }

    VOID CreateOrbSources(INT Size)
    {
        static const UINT Resources[] = { IDI_STARTORB, IDI_STARTORB_HOVER, IDI_STARTORB_PRESSED };
        INT Extent[_countof(Resources)];

        ClearOrbSources();
        for (UINT i = 0; i < _countof(Resources); ++i)
        {
            m_OrbSource[i] = CreateStartOrbBitmap(Size * 4, Resources[i], m_bWhiteLogo);
            Extent[i] = GetStartOrbExtent(m_OrbSource[i]);
        }
        if (!Extent[0])
        {
            ClearOrbSources();
            return;
        }
        for (UINT i = 1; i < _countof(Resources); ++i)
        {
            if (Extent[i])
            {
                m_OrbNormalize[i] = (double)Extent[0] / Extent[i];
            }
            else if (m_OrbSource[i])
            {
                DeleteObject(m_OrbSource[i]);
                m_OrbSource[i] = NULL;
            }
        }
        m_OrbSize = Size;
    }

    SIZE GetSize()
    {
        return m_Size;
    }

    BOOL IsModernTaskbar()
    {
        return m_bModernTaskbar;
    }

    VOID UpdateSize()
    {
        SIZE Size = { 0, 0 };
        BUTTON_IMAGELIST bil = { 0 };
        INT cxImage, cyImage;

        /* A push button without a caption reports its current size as its ideal size */
        if (m_ImageList != NULL && GetWindowTextLength() == 0 &&
            SendMessageW(BCM_GETIMAGELIST, 0, (LPARAM)&bil) && bil.himl != NULL &&
            ImageList_GetIconSize(bil.himl, &cxImage, &cyImage))
        {
            Size.cx = cxImage + bil.margin.left + bil.margin.right + 2 * GetSystemMetrics(SM_CXEDGE);
            Size.cy = cyImage + bil.margin.top + bil.margin.bottom + 2 * GetSystemMetrics(SM_CYEDGE);
        }
        else if (m_ImageList == NULL ||
                 !SendMessageW(BCM_GETIDEALSIZE, 0, (LPARAM) &Size))
        {
            Size.cx = 2 * GetSystemMetrics(SM_CXEDGE) + GetSystemMetrics(SM_CYCAPTION) * 3;
        }

        Size.cy = max(Size.cy, GetSystemMetrics(SM_CYCAPTION));

        if (m_bModernTaskbar)
            Size.cy = max(ShellScaleForDpi(40), 2 * GetSystemMetrics(SM_CYCAPTION));

        /* Save the size of the start button */
        m_Size = Size;
    }

    VOID UpdateFont()
    {
        /* Get the system fonts, we use the caption font, always bold, though. */
        NONCLIENTMETRICS ncm = {sizeof(ncm)};
        if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, FALSE))
            return;

        if (m_Font)
            DeleteObject(m_Font);

        ncm.lfCaptionFont.lfWeight = FW_BOLD;
        m_Font = CreateFontIndirect(&ncm.lfCaptionFont);

        SetFont(m_Font, FALSE);
    }

    VOID ClearImageList()
    {
        BUTTON_IMAGELIST bil = { 0 };

        SendMessageW(BCM_SETIMAGELIST, 0, (LPARAM)&bil);
        if (m_ImageList)
        {
            ImageList_Destroy(m_ImageList);
            m_ImageList = NULL;
        }
        m_bOrbIcon = FALSE;
        ClearOrbSources();
    }

    VOID ClosePlasmaStyle()
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();

        if (Engine && m_PlasmaStyle)
            Engine->CloseStyle(m_PlasmaStyle);
        m_PlasmaStyle = NULL;
    }

    BOOL IsInDock()
    {
        return m_PlasmaStyle && ::SendMessageW(GetParent(), TWM_GETDOCKCELL, 0, 0);
    }

    BOOL DrawDockPlate(HDC hdc, const RECT *prc, BOOL bOpen)
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        PCWSTR State = bOpen ? L"focus" : L"hover";
        WCHAR Prefix[32];

        if (!Engine || !m_PlasmaStyle)
            return FALSE;
        StringCchPrintfW(Prefix, _countof(Prefix), L"%s-%s", ShellPlasmaEdgePrefix(m_hWnd), State);
        if (Engine->HasFrame(m_PlasmaStyle, L"widgets/tasks", Prefix) != S_OK)
            StringCchCopyW(Prefix, _countof(Prefix), State);
        if (Engine->HasFrame(m_PlasmaStyle, L"widgets/tasks", Prefix) != S_OK)
            return FALSE;
        Engine->DrawFrame(m_PlasmaStyle, hdc, prc, L"widgets/tasks", Prefix, LNT_FRAME_BORDER_ALL,
                          GetDeviceCaps(hdc, LOGPIXELSY), LntColorSetWindow, LntSvgStatusNormal);
        return TRUE;
    }

    VOID UpdateThemeAppearance()
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        HLNTSTYLE ActiveStyle = NULL;
        COLORREF crMaterial = 0;
        BOOL bModernTaskbar = ShellGetTaskbarMaterial(&crMaterial);
        BOOL bThemeStyle = Engine && Engine->OpenActiveStyle(0, &ActiveStyle) == S_OK && ActiveStyle;
        BOOL bWhiteLogo = bModernTaskbar && !bThemeStyle && !ShellColorIsLight(crMaterial);
        /* The logo in the 40 px button of a flat bar is 26 px wide, and 28 px elsewhere */
        INT LogoSize = ShellScaleForDpi(!bModernTaskbar ? 20 : ShellOnFlatBar(m_hWnd) ? 38 : 42);
        HICON hThemeLogo = ShellLoadThemeIcon(L"start-logo", 16);
        BOOL bThemeLogo = hThemeLogo != NULL;
        BOOL bRebuildImages = (bModernTaskbar != m_bModernTaskbar || bWhiteLogo != m_bWhiteLogo ||
                               bThemeLogo != m_bThemeLogo ||
                               LogoSize != m_LogoSize || !m_ImageList);
        WCHAR szStartCaption[32];

        if (ActiveStyle)
            Engine->CloseStyle(ActiveStyle);
        m_bModernTaskbar = bModernTaskbar;
        m_bWhiteLogo = bWhiteLogo;
        m_bThemeLogo = bThemeLogo;
        if (hThemeLogo)
            DestroyIcon(hThemeLogo);
        m_crMaterial = crMaterial;
        ClosePlasmaStyle();
        if (ShellOpenTaskbarStyle(0, &m_PlasmaStyle) != S_OK)
            m_PlasmaStyle = NULL;

        if (bRebuildImages)
        {
            ClearImageList();
            m_LogoSize = LogoSize;
            m_ImageList = CreateStartOrbImageList(LogoSize, m_bWhiteLogo);
            if (m_ImageList)
            {
                const INT Margin = ShellScaleForDpi(1);
                BUTTON_IMAGELIST bil = {m_ImageList,
                                        {Margin, Margin, Margin, Margin},
                                        BUTTON_IMAGELIST_ALIGN_CENTER};
                SendMessageW(BCM_SETIMAGELIST, 0, (LPARAM)&bil);
                m_bOrbIcon = TRUE;
                if (m_bModernTaskbar)
                    CreateOrbSources(LogoSize);
            }
            else if (!m_bModernTaskbar)
            {
                m_ImageList = ImageList_LoadImageW(hExplorerInstance,
                                                   MAKEINTRESOURCEW(IDB_START),
                                                   0, 0, 0,
                                                   IMAGE_BITMAP,
                                                   LR_LOADTRANSPARENT | LR_CREATEDIBSECTION);
                if (m_ImageList)
                {
                    const INT Margin = ShellScaleForDpi(1);
                    BUTTON_IMAGELIST bil = {m_ImageList,
                                            {Margin, Margin, Margin, Margin},
                                            BUTTON_IMAGELIST_ALIGN_LEFT};
                    SendMessageW(BCM_SETIMAGELIST, 0, (LPARAM)&bil);
                }
            }
        }

        if (!LoadStringW(hExplorerInstance, IDS_START, szStartCaption,
                         _countof(szStartCaption)))
        {
            wcscpy(szStartCaption, L"Start");
        }
        if (m_bModernTaskbar || m_bOrbIcon)
            szStartCaption[0] = UNICODE_NULL;
        SetWindowTextW(szStartCaption);

        m_bMaterial = m_bModernTaskbar && m_bOrbIcon;
        UpdateSize();
        InvalidateRect(NULL, TRUE);
    }

    VOID Initialize()
    {
        // HACK & FIXME: CORE-18016
        HWND hWnd = m_hWnd;
        m_hWnd = NULL;
        SubclassWindow(hWnd);

        SetWindowTheme(m_hWnd, L"Start", NULL);
        m_bInitialized = TRUE;
        UpdateThemeAppearance();
    }

    HWND Create(HWND hwndParent)
    {
        WCHAR szStartCaption[32];
        if (!LoadStringW(hExplorerInstance,
                         IDS_START,
                         szStartCaption,
                         _countof(szStartCaption)))
        {
            wcscpy(szStartCaption, L"Start");
        }

        DWORD dwStyle = WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | BS_PUSHBUTTON | BS_LEFT | BS_VCENTER;

        // HACK & FIXME: CORE-18016
        m_hWnd = CreateWindowEx(
            0,
            WC_BUTTON,
            szStartCaption,
            dwStyle,
            0, 0, 0, 0,
            hwndParent,
            (HMENU) IDC_STARTBTN,
            hExplorerInstance,
            NULL);

        if (m_hWnd)
            Initialize();

        return m_hWnd;
    }

    LRESULT OnLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (uMsg == WM_KEYUP && wParam != VK_SPACE)
            return 0;

        if (!m_bMaterial)
        {
            GetParent().PostMessage(TWM_OPENSTARTMENU, TRUE, GetMessageTime());
            return 0;
        }

        SetCapture();
        m_bPressed = TRUE;
        m_PressTime = GetMessageTime();
        AnimateLogo(STARTLOGO_PRESSED_SCALE, STARTLOGO_PRESS_MS);
        return 0;
    }

    LRESULT OnLButtonDblClk(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (!m_bMaterial)
        {
            bHandled = FALSE;
            return 0;
        }
        return OnLButtonDown(uMsg, wParam, lParam, bHandled);
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT rc;

        if (!m_bPressed)
        {
            bHandled = FALSE;
            return 0;
        }

        GetClientRect(&rc);
        EndPress();
        ReleaseCapture();
        if (PtInRect(&rc, pt))
            GetParent().PostMessage(TWM_OPENSTARTMENU, TRUE, m_PressTime);
        return 0;
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (!m_bPressed)
        {
            bHandled = FALSE;
            return 0;
        }
        return DefWindowProc(uMsg, wParam & ~MK_LBUTTON, lParam);
    }

    LRESULT OnCaptureChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        EndPress();
        bHandled = FALSE;
        return 0;
    }

    VOID EndPress()
    {
        if (!m_bPressed)
            return;
        m_bPressed = FALSE;
        AnimateLogo(1.0, STARTLOGO_RELEASE_MS);
    }

    VOID AnimateLogo(double Target, UINT Duration)
    {
        m_AnimFrom = m_LogoScale;
        m_AnimTo = Target;
        m_AnimStart = GetTickCount64();
        m_AnimDuration = Duration;
        SetTimer(TIMER_ID_STARTLOGO, STARTLOGO_INTERVAL, NULL);
        InvalidateRect(NULL, FALSE);
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (wParam != TIMER_ID_STARTLOGO)
        {
            bHandled = FALSE;
            return 0;
        }

        ULONGLONG Elapsed = GetTickCount64() - m_AnimStart;
        if (Elapsed >= m_AnimDuration)
        {
            m_LogoScale = m_AnimTo;
            KillTimer(TIMER_ID_STARTLOGO);
        }
        else
        {
            double s = pow((double)Elapsed / m_AnimDuration, 1.0 / 3.0);
            m_LogoScale = m_AnimFrom + (m_AnimTo - m_AnimFrom) * s * s * (3.0 - 2.0 * s);
        }
        InvalidateRect(NULL, FALSE);
        return 0;
    }

    static double PlateCoverage(INT x, INT y, INT w, INT h, INT r)
    {
        if (x < 0 || y < 0 || x >= w || y >= h)
            return 0.0;

        double px = x + 0.5, py = y + 0.5;
        double dx = (px < r) ? r - px : (px > w - r) ? px - (w - r) : 0.0;
        double dy = (py < r) ? r - py : (py > h - r) ? py - (h - r) : 0.0;
        if (dx <= 0.0 || dy <= 0.0)
            return 1.0;

        double c = r + 0.5 - sqrt(dx * dx + dy * dy);
        return (c < 0.0) ? 0.0 : (c > 1.0) ? 1.0 : c;
    }

    VOID DrawPlate(HDC hdc, const RECT *prc, INT Fill, INT EdgeTop, INT EdgeSide, INT EdgeBottom)
    {
        INT w = prc->right - prc->left, h = prc->bottom - prc->top;
        INT r = ShellScaleForDpi(4);
        BITMAPINFO bmi = {};
        DWORD *pBits = NULL;

        if (w <= 2 || h <= 2)
            return;

        bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        HBITMAP hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, (void **)&pBits, NULL, 0);
        HDC hdcMem = CreateCompatibleDC(hdc);
        if (hbm && hdcMem && pBits)
        {
            HGDIOBJ hbmOld = SelectObject(hdcMem, hbm);

            if (BitBlt(hdcMem, 0, 0, w, h, hdc, prc->left, prc->top, SRCCOPY))
            {
                GdiFlush();
                for (INT y = 0; y < h; ++y)
                {
                    double py = y + 0.5;
                    double dy = (py < r) ? r - py : (py > h - r) ? py - (h - r) : 0.0;
                    INT EdgeY = (y < h / 2) ? EdgeTop : EdgeBottom;

                    for (INT x = 0; x < w; ++x)
                    {
                        double Outer = PlateCoverage(x, y, w, h, r);
                        if (Outer <= 0.0)
                            continue;

                        double px = x + 0.5;
                        double dx = (px < r) ? r - px : (px > w - r) ? px - (w - r) : 0.0;
                        double Edge = (dx + dy > 0.0) ? (EdgeSide * dx + EdgeY * dy) / (dx + dy) : EdgeSide;
                        double Inner = PlateCoverage(x - 1, y - 1, w - 2, h - 2, r - 1);
                        INT Lift = (INT)floor(Fill * Inner + Edge * (Outer - Inner) + 0.5);
                        DWORD Pixel = pBits[y * w + x];
                        INT cr = max(0, min(255, (INT)((Pixel >> 16) & 0xFF) + Lift));
                        INT cg = max(0, min(255, (INT)((Pixel >> 8) & 0xFF) + Lift));
                        INT cb = max(0, min(255, (INT)(Pixel & 0xFF) + Lift));

                        pBits[y * w + x] = (Pixel & 0xFF000000) | ((DWORD)cr << 16) | ((DWORD)cg << 8) | (DWORD)cb;
                    }
                }
                BitBlt(hdc, prc->left, prc->top, w, h, hdcMem, 0, 0, SRCCOPY);
            }
            SelectObject(hdcMem, hbmOld);
        }
        if (hdcMem)
            DeleteDC(hdcMem);
        if (hbm)
            DeleteObject(hbm);
    }

    VOID DrawFlagPane(HDC hdc, int x0, int x1, double t0, double t1, int yTop, int h, int skew, int w)
    {
        POINT pts[4];
        pts[0].x = x0; pts[0].y = yTop + (int)(skew * (1.0 - t0));
        pts[1].x = x1; pts[1].y = yTop + (int)(skew * (1.0 - t1));
        pts[2].x = x1; pts[2].y = yTop + h - (int)(skew * (1.0 - t1));
        pts[3].x = x0; pts[3].y = yTop + h - (int)(skew * (1.0 - t0));
        Polygon(hdc, pts, 4);
    }

    VOID DrawWin8Flag(HDC hdc)
    {
        RECT rc;
        GetClientRect(&rc);

        int w = ShellScaleForDpi(22);
        int h = ShellScaleForDpi(17);
        int skew = ShellScaleForDpi(2);
        int gap = ShellScaleForDpi(2);
        int xBase = ((rc.right - w) / 2);
        int yBase = ((rc.bottom - h) / 2);

        HBRUSH hbr = CreateSolidBrush(RGB(255, 255, 255));
        HGDIOBJ hbrOld = SelectObject(hdc, hbr);
        HGDIOBJ hpenOld = SelectObject(hdc, GetStockObject(NULL_PEN));

        int xm = w * 42 / 100;
        double tm0 = (double)xm / w;
        double tm1 = (double)(xm + gap) / w;

        int hPane = (h - gap) / 2;

        SetViewportOrgEx(hdc, xBase, yBase, NULL);
        DrawFlagPane(hdc, 0, xm, 0.0, tm0, 0, hPane, skew, w);
        DrawFlagPane(hdc, xm + gap, w, tm1, 1.0, 0, hPane, skew, w);
        DrawFlagPane(hdc, 0, xm, 0.0, tm0, hPane + gap, hPane, skew, w);
        DrawFlagPane(hdc, xm + gap, w, tm1, 1.0, hPane + gap, hPane, skew, w);
        SetViewportOrgEx(hdc, 0, 0, NULL);

        SelectObject(hdc, hpenOld);
        SelectObject(hdc, hbrOld);
        DeleteObject(hbr);
    }

    VOID DrawLogo(HDC hdc, const RECT *prc, UINT iArt)
    {
        if (m_OrbSize > 0)
        {
            if (!m_OrbSource[iArt])
                iArt = 0;
            if (DrawStartOrbBitmap(hdc, m_OrbSource[iArt],
                                   (prc->right - m_OrbSize) / 2, (prc->bottom - m_OrbSize) / 2,
                                   m_OrbSize, m_LogoScale * m_OrbNormalize[iArt]))
            {
                return;
            }
        }

        int cx = 0, cy = 0;
        int iImage = (iArt == 2) ? PBS_PRESSED - 1 : (iArt == 1) ? PBS_HOT - 1 : PBS_NORMAL - 1;
        ImageList_GetIconSize(m_ImageList, &cx, &cy);
        if (ImageList_GetImageCount(m_ImageList) == 1)
            iImage = 0;
        ImageList_Draw(m_ImageList, iImage, hdc,
                       (prc->right - cx) / 2, (prc->bottom - cy) / 2,
                       ILD_TRANSPARENT);
    }

    VOID DrawMaterial(HDC hdc, const RECT *prc)
    {
        LRESULT state = SendMessageW(BM_GETSTATE, 0, 0);
        BOOL bEnabled = IsWindowEnabled();
        BOOL bOpen = bEnabled && (state & BST_PUSHED);
        BOOL bHot = bEnabled && (state & BST_HOT);
        BOOL bLight = ShellColorIsLight(m_crMaterial);
        INT HoverFill = bLight ? 9 : 13;
        INT PressedFill = bLight ? 5 : 7;
        UINT iArt = 0;
        RECT rcBack = *prc;
        BOOL bDock = IsInDock();

        DrawThemeParentBackground(m_hWnd, hdc, &rcBack);
        if ((m_bPressed || bOpen || bHot) && !(bDock && DrawDockPlate(hdc, prc, bOpen)))
        {
            INT Size = ShellScaleForDpi(40);
            INT Fill = HoverFill;
            RECT rcPlate;

            rcPlate.left = (prc->right - Size) / 2;
            rcPlate.top = (prc->bottom - Size) / 2;
            rcPlate.right = rcPlate.left + Size;
            rcPlate.bottom = rcPlate.top + Size;
            if (m_bPressed)
            {
                Fill = PressedFill;
            }
            else if (m_LogoScale < 1.0)
            {
                double t = (m_LogoScale - STARTLOGO_PRESSED_SCALE) / (1.0 - STARTLOGO_PRESSED_SCALE);
                Fill = PressedFill + (INT)floor((HoverFill - PressedFill) * max(0.0, t) + 0.5);
            }
            if (bLight)
                DrawPlate(hdc, &rcPlate, Fill, -7, -7, -21);
            else
                DrawPlate(hdc, &rcPlate, Fill, 23, Fill, Fill);
        }

        if (bDock)
            iArt = 0;
        else if (m_bPressed || bOpen || m_LogoScale < 1.0)
            iArt = 2;
        else if (bHot)
            iArt = 1;
        DrawLogo(hdc, prc, iArt);
    }

    LRESULT OnEraseBkgnd(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (!m_bMaterial)
        {
            bHandled = FALSE;
            return 0;
        }
        return 1;
    }

    LRESULT OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        LRESULT Result = DefWindowProc(uMsg, wParam, lParam);

        if (m_bInitialized)
            UpdateThemeAppearance();
        return Result;
    }

    LRESULT OnPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_bMaterial)
        {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(&ps);
            if (hdc)
            {
                RECT rc;
                GetClientRect(&rc);
                HDC hdcMem = CreateCompatibleDC(hdc);
                HBITMAP hbm = hdcMem ? CreateCompatibleBitmap(hdc, rc.right, rc.bottom) : NULL;
                if (hbm)
                {
                    HGDIOBJ hbmOld = SelectObject(hdcMem, hbm);
                    DrawMaterial(hdcMem, &rc);
                    BitBlt(hdc, 0, 0, rc.right, rc.bottom, hdcMem, 0, 0, SRCCOPY);
                    SelectObject(hdcMem, hbmOld);
                    DeleteObject(hbm);
                }
                else
                {
                    DrawMaterial(hdc, &rc);
                }
                if (hdcMem)
                    DeleteDC(hdcMem);
                EndPaint(&ps);
            }
            return 0;
        }

        LRESULT lr = DefWindowProc(uMsg, wParam, lParam);
        if (m_bModernTaskbar && !m_bOrbIcon)
        {
            HDC hdc = GetDC();
            if (hdc)
            {
                DrawWin8Flag(hdc);
                ReleaseDC(hdc);
            }
        }
        return lr;
    }

    BEGIN_MSG_MAP(CStartButton)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, OnLButtonDown)
        MESSAGE_HANDLER(WM_LBUTTONDBLCLK, OnLButtonDblClk)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnCaptureChanged)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBkgnd)
        MESSAGE_HANDLER(WM_THEMECHANGED, OnThemeChanged)
        MESSAGE_HANDLER(WM_PAINT, OnPaint)
    END_MSG_MAP()
};

#define TRAY_PANEL_KEY RGB(0, 0, 0)

class CTrayPanelWindow :
    public CWindowImpl<CTrayPanelWindow, CWindow, CControlWinTraits>
{
    HWND m_hwndTray;
    RECT m_rcBox;
    RECT m_rcPeek;

public:
    CTrayPanelWindow() : m_hwndTray(NULL)
    {
        SetRectEmpty(&m_rcBox);
        SetRectEmpty(&m_rcPeek);
    }

    VOID SetInteractive(const RECT *prcBox, const RECT *prcPeek)
    {
        m_rcBox = *prcBox;
        m_rcPeek = *prcPeek;
    }

    LRESULT OnNcHitTest(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

        ScreenToClient(&pt);
        return (PtInRect(&m_rcBox, pt) || PtInRect(&m_rcPeek, pt)) ? HTCLIENT : HTTRANSPARENT;
    }

    VOID SetSolid(BOOL bSolid)
    {
        ATLASSERT(m_hWnd != NULL);
        if (bSolid)
            SetPropW(m_hWnd, SHELL_TRAY_PANEL_SOLID, (HANDLE)1);
        else
            RemovePropW(m_hWnd, SHELL_TRAY_PANEL_SOLID);
        RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }

    HWND Open(HWND hwndTray)
    {
        DWORD ExStyle = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (g_TaskbarSettings.sr.AlwaysOnTop ? WS_EX_TOPMOST : 0);
        RECT rcPanel = { 0, 0, 0, 0 };

        ATLASSERT(::IsWindow(hwndTray));
        ATLASSERT(m_hWnd == NULL);
        m_hwndTray = hwndTray;
        if (!Create(hwndTray, rcPanel, NULL, WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, ExStyle))
            return NULL;
        ATLASSERT(GetWindow(GW_OWNER) == hwndTray);
        SetPropW(m_hWnd, DWM_PROP_SYSTEM_BACKDROP_TYPE, (HANDLE)(ULONG_PTR)DWM_BACKDROP_TRANSIENT);
        SetPropW(m_hWnd, DWM_PROP_BACKDROP_REGION, (HANDLE)(ULONG_PTR)DWM_BACKDROP_REGION_WINDOW);
        SetPropW(m_hWnd, DWM_PROP_BACKDROP_COLOR, (HANDLE)(ULONG_PTR)(TRAY_PANEL_KEY + 1));
        SetPropW(m_hWnd, DWM_PROP_BACKDROP_COLORIZATION, (HANDLE)(ULONG_PTR)(TRAY_PANEL_KEY + 1));
        SetPropW(m_hWnd, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)1);
        SetPropW(m_hWnd, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(0, 100));
        return m_hWnd;
    }

    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HBRUSH hbr = CreateSolidBrush(TRAY_PANEL_KEY);
        RECT rcClient;

        GetClientRect(&rcClient);
        if (hbr)
        {
            FillRect((HDC)wParam, &rcClient, hbr);
            DeleteObject(hbr);
        }
        if (ShellTrayOnWallpaper(m_hWnd))
        {
            HWND hwndNotify = FindWindowExW(m_hWnd, NULL, L"TrayNotifyWnd", NULL);
            HWND hwndClock = FindWindowExW(hwndNotify ? hwndNotify : m_hWnd, NULL, L"TrayClockWClass", NULL);
            POINT pt = { 0, 0 };

            if (hwndClock && ::IsWindowVisible(hwndClock))
            {
                ::MapWindowPoints(hwndClock, m_hWnd, &pt, 1);
                ::SendMessageW(hwndClock, TNWM_DRAWTEXTSHADOW, wParam, (LPARAM)&pt);
            }
        }
        return TRUE;
    }

    LRESULT OnForward(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        ATLASSERT(::IsWindow(m_hwndTray));
        return ::SendMessageW(m_hwndTray, uMsg, wParam, lParam);
    }

    LRESULT OnMouseActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return MA_NOACTIVATE;
    }

    DECLARE_WND_CLASS_EX(SHELL_TRAY_PANEL_CLASS, CS_DBLCLKS, COLOR_3DFACE)

    BEGIN_MSG_MAP(CTrayPanelWindow)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_NCHITTEST, OnNcHitTest)
        MESSAGE_HANDLER(WM_NOTIFY, OnForward)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnForward)
        MESSAGE_HANDLER(WM_COMMAND, OnForward)
        MESSAGE_HANDLER(WM_MOUSEACTIVATE, OnMouseActivate)
    END_MSG_MAP()
};

#define TRAY_MAX_SECONDARY 7

/* The taskbar of a monitor that does not hold the main taskbar. It shows the main taskbar's task buttons and the
 * clock; its Start button opens the Start menu of the main taskbar. */
class CSecondaryTrayWindow :
    public CComCoClass<CSecondaryTrayWindow>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CWindowImpl<CSecondaryTrayWindow, CWindow, CControlWinTraits>,
    public ITrayWindow
{
    CStartButton m_StartButton;
    CTrayPanelWindow m_ClockPanel;
    CComPtr<IUnknown> m_TaskSwitchInstance;
    CComPtr<IUnknown> m_ClockInstance;
    HWND m_TaskSwitch;
    HWND m_Clock;
    HTHEME m_Theme;
    ITrayWindow *m_Primary;
    RECT m_rcMonitor;
    HLNTSTYLE m_PlasmaStyle;
    LNT_PANEL_LAYOUT m_Layout;
    LONG m_Thickness;
    INT m_RegionRadius;
    COLORREF m_DockTint;
    BOOL m_Dock;
    BOOL m_DockGlass;
    BOOL m_ClockSplit;
    BOOL m_ClockLeft;
    BOOL m_Flat;
    BOOL m_Placing;
    RECT m_rcPlace;
    DWORD m_Edge;
    UINT m_HideState;
    LONG m_HideOffset;
    BOOL m_bAutoHide;

    BOOL IsEdgeHorizontal() const
    {
        return m_Edge == ABE_TOP || m_Edge == ABE_BOTTOM;
    }

    /* How far the taskbar moves to leave only a strip on the display */
    LONG GetHideLimit() const
    {
        LONG Reach;

        switch (m_Edge)
        {
            case ABE_LEFT:
                Reach = m_rcPlace.right - m_rcMonitor.left;
                break;
            case ABE_TOP:
                Reach = m_rcPlace.bottom - m_rcMonitor.top;
                break;
            case ABE_RIGHT:
                Reach = m_rcMonitor.right - m_rcPlace.left;
                break;
            default:
                Reach = m_rcMonitor.bottom - m_rcPlace.top;
                break;
        }
        return max(0, Reach - GetSystemMetrics(IsEdgeHorizontal() ? SM_CYSIZEFRAME : SM_CXSIZEFRAME));
    }

    /* A taskbar that hides slides past its edge of the display */
    POINT GetHideShift() const
    {
        LONG Shift = m_Edge == ABE_LEFT || m_Edge == ABE_TOP ? -m_HideOffset : m_HideOffset;
        POINT pt = { IsEdgeHorizontal() ? 0 : Shift, IsEdgeHorizontal() ? Shift : 0 };

        return pt;
    }

    /* Keeps a taskbar that slides past its edge off the next display */
    VOID ClipToDisplay()
    {
        HRGN hRgn = NULL, hClip;
        RECT rcTray, rcClip;

        GetWindowRect(&rcTray);
        if (m_RegionRadius != 0)
        {
            hRgn = CreateRoundRectRgn(0, 0, rcTray.right - rcTray.left + 1, rcTray.bottom - rcTray.top + 1,
                                      2 * m_RegionRadius, 2 * m_RegionRadius);
        }
        if (m_HideOffset != 0 && IntersectRect(&rcClip, &rcTray, &m_rcMonitor))
        {
            OffsetRect(&rcClip, -rcTray.left, -rcTray.top);
            hClip = CreateRectRgnIndirect(&rcClip);
            if (hRgn != NULL && hClip != NULL)
                CombineRgn(hClip, hClip, hRgn, RGN_AND);
            if (hRgn != NULL)
                DeleteObject(hRgn);
            hRgn = hClip;
        }
        SetWindowRgn(hRgn, TRUE);
    }

    VOID PlaceWindow()
    {
        RECT rcTray, rcNew = m_rcPlace;
        POINT ptShift = GetHideShift();

        ATLASSERT(m_HideOffset >= 0 && m_HideOffset <= GetHideLimit());
        OffsetRect(&rcNew, ptShift.x, ptShift.y);
        if (GetWindowRect(&rcTray) && EqualRect(&rcTray, &rcNew))
            return;
        SetWindowPos(NULL, rcNew.left, rcNew.top, rcNew.right - rcNew.left, rcNew.bottom - rcNew.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        if (rcTray.right - rcTray.left != rcNew.right - rcNew.left || rcTray.bottom - rcTray.top != rcNew.bottom - rcNew.top)
            ShapeDock();
        else
            ClipToDisplay();
    }

    VOID TrackPointer()
    {
        RECT rcTray;
        POINT pt;
        BOOL bOver = GetCursorPos(&pt) && GetWindowRect(&rcTray) && PtInRect(&rcTray, pt);

        if (!bOver && m_ClockPanel.m_hWnd != NULL && m_ClockPanel.IsWindowVisible())
            bOver = m_ClockPanel.SendMessage(WM_NCHITTEST, 0, MAKELPARAM(pt.x, pt.y)) == HTCLIENT;
        if (m_StartButton.SendMessage(BM_GETSTATE, 0, 0) != BST_UNCHECKED)
            bOver = TRUE;
        if (bOver && (m_HideState == AUTOHIDE_HIDING || m_HideState == AUTOHIDE_HIDDEN))
        {
            SetTimer(TIMER_ID_AUTOHIDE, m_HideState == AUTOHIDE_HIDDEN ? AUTOHIDE_DELAY_SHOW : AUTOHIDE_INTERVAL_ANIMATING, NULL);
            m_HideState = AUTOHIDE_SHOWING;
        }
        else if (!bOver && (m_HideState == AUTOHIDE_SHOWING || m_HideState == AUTOHIDE_SHOWN))
        {
            SetTimer(TIMER_ID_AUTOHIDE, m_HideState == AUTOHIDE_SHOWN ? AUTOHIDE_DELAY_HIDE : AUTOHIDE_INTERVAL_ANIMATING, NULL);
            m_HideState = AUTOHIDE_HIDING;
        }
        if (!bOver)
            KillTimer(TIMER_ID_MOUSETRACK);
    }

    VOID StepAutoHide()
    {
        LONG Limit = GetHideLimit();

        ATLASSERT(m_bAutoHide);
        if (m_HideState == AUTOHIDE_HIDING)
            m_HideOffset = min(Limit, m_HideOffset + AUTOHIDE_SPEED_HIDE);
        else if (m_HideState == AUTOHIDE_SHOWING)
            m_HideOffset = max(0, m_HideOffset - AUTOHIDE_SPEED_SHOW);
        if (m_HideState == AUTOHIDE_HIDING && m_HideOffset == Limit)
            m_HideState = AUTOHIDE_HIDDEN;
        else if (m_HideState == AUTOHIDE_SHOWING && m_HideOffset == 0)
            m_HideState = AUTOHIDE_SHOWN;
        if (m_HideState == AUTOHIDE_HIDDEN || m_HideState == AUTOHIDE_SHOWN)
            KillTimer(TIMER_ID_AUTOHIDE);
        else
            SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_INTERVAL_ANIMATING, NULL);
        PlaceWindow();
        if (m_ClockPanel.m_hWnd != NULL)
            AlignClockPanel();
    }

    INT DockScale(INT Value)
    {
        return MulDiv(Value, m_hWnd ? GetDpiForWindow(m_hWnd) : 96, 96);
    }

    INT DockGap()
    {
        return DockScale(8);
    }

    VOID MarkFlat()
    {
        BOOL bWasFlat = m_Flat;

        ShellResetThemeIcons();
        m_Flat = m_Dock && m_Layout.LengthMode != LntPanelLengthFit && !m_ClockSplit && ShellThemeIsFlat();
        ShellMarkFlatBar(m_hWnd, m_StartButton.m_hWnd, bWasFlat, m_Flat);
    }

    INT DockCellSize()
    {
        if (m_Flat)
            return DockScale(max(16, (INT)m_Layout.Height - SHELL_FLAT_BAR_MARGIN));
        return DockScale((m_Layout.Flags & LNT_PANEL_CUSTOMIZED) ? MulDiv(m_Layout.Height, 48, LNT_PANEL_HEIGHT_DEFAULT) : 48);
    }

    INT DockInset()
    {
        return max(0, (DockScale(m_Layout.Height) - DockCellSize()) / 2);
    }

    BOOL DockFloats()
    {
        return m_Dock && m_Layout.LengthMode == LntPanelLengthFit;
    }

    LONG Band()
    {
        if (!m_Dock)
            return m_Thickness;
        ATLASSERT(m_Edge == ABE_BOTTOM);
        return DockScale(m_Layout.Height) + (DockFloats() ? 2 * DockGap() : 0);
    }

    INT ClockWidth(BOOL Modern)
    {
        SIZE Size = { 0, m_Dock ? DockScale(m_Layout.Height) : m_Thickness };

        if (m_Clock == NULL || GetHideClock())
            return 0;
        ::SendMessageW(m_Clock, TNWM_GETMINIMUMSIZE, Modern ? TNWM_MINSIZE_MODERN : TRUE, (LPARAM)&Size);
        return Size.cx;
    }

    INT ClockPanelWidth(SIZE *Clock)
    {
        Clock->cx = 0;
        Clock->cy = DockScale(36);
        if (m_ClockPanel.m_hWnd == NULL || GetHideClock())
            return 0;
        ::SendMessageW(m_Clock, TNWM_GETMINIMUMSIZE, TNWM_MINSIZE_MODERN, (LPARAM)Clock);
        return 2 * DockScale(8) + Clock->cx + DockScale(12);
    }

    INT TasksWidth()
    {
        return m_TaskSwitch ? (INT)::SendMessageW(m_TaskSwitch, TSWM_GETIDEALWIDTH, 0, 0) : 0;
    }

    INT DockContentWidth()
    {
        INT Tasks = TasksWidth(), Width = 2 * DockInset() + DockCellSize() + (Tasks > 0 ? DockScale(2) + Tasks : 0);

        return Width + (m_ClockSplit ? 0 : ClockWidth(TRUE));
    }

    INT DockLeft(INT Available, INT Width, INT Gap)
    {
        if (m_Layout.Alignment == LntPanelAlignLeft)
            return max(0, min(Gap, Available - Width));
        if (m_Layout.Alignment == LntPanelAlignRight)
            return max(0, Available - Width - Gap);
        return max(0, (Available - Width) / 2);
    }

    /* The strip along the edge of the display that the taskbar takes up, with the gaps around a floating dock */
    VOID BandRect(RECT *prc)
    {
        *prc = m_rcMonitor;
        switch (m_Edge)
        {
            case ABE_LEFT:
                prc->right = prc->left + Band();
                break;
            case ABE_TOP:
                prc->bottom = prc->top + Band();
                break;
            case ABE_RIGHT:
                prc->left = prc->right - Band();
                break;
            default:
                prc->top = prc->bottom - Band();
                break;
        }
    }

    VOID TrayRect(RECT *prc)
    {
        INT Available = m_rcMonitor.right - m_rcMonitor.left, Width, Panel;
        SIZE Clock;

        BandRect(prc);
        if (!DockFloats())
            return;
        Panel = ClockPanelWidth(&Clock);
        if (Panel > 0)
            Panel += DockGap();
        Width = min(DockContentWidth(), max(0, Available - (m_Layout.Alignment == LntPanelAlignCenter ? 2 : 1) * Panel));
        prc->left += DockLeft(Available, Width, DockGap());
        prc->right = prc->left + Width;
        InflateRect(prc, 0, -DockGap());
    }

    VOID ReloadStyle()
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        LNT_PANEL_LAYOUT Tray;
        UINT Panel;

        if (Engine && m_PlasmaStyle)
            Engine->CloseStyle(m_PlasmaStyle);
        m_PlasmaStyle = NULL;
        m_Dock = m_DockGlass = m_ClockSplit = m_ClockLeft = FALSE;
        ZeroMemory(&m_Layout, sizeof(m_Layout));
        if (!Engine || ShellOpenTaskbarStyle(0, &m_PlasmaStyle) != S_OK)
            m_PlasmaStyle = NULL;
        m_Dock = m_PlasmaStyle && m_Edge == ABE_BOTTOM && ShellActiveDock(&m_Layout);
        if (!m_Dock)
        {
            ZeroMemory(&m_Layout, sizeof(m_Layout));
            MarkFlat();
            ShellClearBackdrop(m_hWnd);
            return;
        }
        m_ClockSplit = ShellTrayPanelSplit();
        MarkFlat();
        if (m_ClockSplit && Engine->ActiveWidgetPanel(L"org.kde.plasma.systemtray", &Tray, &Panel) == S_OK)
            m_ClockLeft = Tray.Alignment == LntPanelAlignLeft;
        if (ShellPlasmaComposited() && Engine->StyleBlurBehind(m_PlasmaStyle) == S_OK)
        {
            HLNTSTYLE Translucent = NULL;

            if (ShellOpenTaskbarStyle(LNT_STYLE_TRANSLUCENT, &Translucent) == S_OK && Translucent)
            {
                Engine->CloseStyle(m_PlasmaStyle);
                m_PlasmaStyle = Translucent;
            }
            m_DockGlass = ShellPlasmaGlass(m_hWnd, m_PlasmaStyle, L"widgets/panel-background", L"south",
                                           3 * DockScale(m_Layout.Height), DockScale(m_Layout.Height),
                                           GetDpiForWindow(m_hWnd), &m_DockTint);
        }
        if (!m_DockGlass)
            ShellClearBackdrop(m_hWnd);
    }

    /* Beside a floating dock the clock has a panel of its own in the corner, as on the main taskbar */
    VOID UpdateClockPanel()
    {
        BOOL bPanel = m_ClockSplit && DockFloats();
        HWND hwndHost;

        if (m_Clock == NULL)
            return;
        if (bPanel && m_ClockPanel.m_hWnd == NULL && !m_ClockPanel.Open(m_hWnd))
            bPanel = m_ClockSplit = FALSE;
        hwndHost = bPanel ? m_ClockPanel.m_hWnd : m_hWnd;
        if (::GetParent(m_Clock) != hwndHost)
            ::SetParent(m_Clock, hwndHost);
        if (!bPanel && m_ClockPanel.m_hWnd != NULL)
            m_ClockPanel.DestroyWindow();
        ATLASSERT(::GetParent(m_Clock) == hwndHost);
        ATLASSERT(bPanel == (m_ClockPanel.m_hWnd != NULL));
    }

    VOID AlignClockPanel()
    {
        INT Height = Band(), Box = DockScale(48), Edge = DockScale(12), Spread = DockScale(SHELL_TEXT_SHADOW_SPREAD);
        INT Width, Left, Top = (Height - Box) / 2;
        RECT rcBox, rcSpread, rcPeek = { 0, 0, 0, 0 };
        HRGN hRgn, hSpread, hShown;
        SIZE Clock;

        Width = ClockPanelWidth(&Clock);
        if (Width == 0)
        {
            m_ClockPanel.ShowWindow(SW_HIDE);
            return;
        }
        Left = (m_ClockLeft ? Edge : 0) + DockScale(8);
        ::SetWindowPos(m_Clock, NULL, Left, Top + (Box - Clock.cy) / 2, Clock.cx, Clock.cy,
                       SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetRect(&rcBox, m_ClockLeft ? Edge : 0, Top, m_ClockLeft ? Width : Width - Edge, Top + Box);
        m_ClockPanel.SetInteractive(&rcBox, &rcPeek);
        SetRect(&rcSpread, Left, Top + (Box - Clock.cy) / 2, Left + Clock.cx, Top + (Box - Clock.cy) / 2 + Clock.cy);
        InflateRect(&rcSpread, Spread, Spread);
        hRgn = CreateRectRgnIndirect(&rcBox);
        hSpread = CreateRectRgn(max(0L, rcSpread.left), max(0L, rcSpread.top), min((LONG)Width, rcSpread.right),
                                min((LONG)Height, rcSpread.bottom));
        hShown = CreateRectRgn(0, 0, Width, max(0, Height - m_HideOffset));
        if (hRgn && hSpread && hShown && CombineRgn(hRgn, hRgn, hSpread, RGN_OR) != ERROR &&
            CombineRgn(hRgn, hRgn, hShown, RGN_AND) != ERROR)
        {
            m_ClockPanel.SetWindowRgn(hRgn, FALSE);
            hRgn = NULL;
        }
        if (hRgn)
            DeleteObject(hRgn);
        if (hSpread)
            DeleteObject(hSpread);
        if (hShown)
            DeleteObject(hShown);
        m_ClockPanel.SetWindowPos(NULL, m_ClockLeft ? m_rcMonitor.left : m_rcMonitor.right - Width,
                                  m_rcMonitor.bottom - Height + m_HideOffset,
                                  Width, Height, SWP_NOZORDER | SWP_NOACTIVATE | (IsWindowVisible() ? SWP_SHOWWINDOW : 0));
        m_ClockPanel.RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }

    VOID ShapeDock()
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        INT Width, Height, Radius;
        SIZE Corner;
        RECT rc;

        GetWindowRect(&rc);
        Width = rc.right - rc.left;
        Height = rc.bottom - rc.top;
        RemovePropW(m_hWnd, DWM_PROP_CORNER_RADIUS);
        m_RegionRadius = 0;
        if (!DockFloats() || !Engine)
        {
            ShellPlasmaShadowImage(m_hWnd, NULL, L"widgets/panel-background", 0, 0, 0, 0);
            ClipToDisplay();
            return;
        }
        Radius = Height / 2;
        if (Engine->ElementSize(m_PlasmaStyle, L"widgets/panel-background", L"topleft", GetDpiForWindow(m_hWnd), &Corner) == S_OK)
            Radius = min(Radius, (INT)Corner.cx);
        ShellPlasmaShadowImage(m_hWnd, m_PlasmaStyle, L"widgets/panel-background", Width, Height, GetDpiForWindow(m_hWnd),
                               LNT_FRAME_BORDER_ALL);
        if (ShellPlasmaComposited() && Radius <= (INT)DWM_CORNER_RADIUS_MAX)
        {
            SetPropW(m_hWnd, DWM_PROP_CORNER_RADIUS, (HANDLE)(ULONG_PTR)Radius);
            ClipToDisplay();
            return;
        }
        m_RegionRadius = Radius;
        ClipToDisplay();
    }

    VOID Place()
    {
        if (m_Placing)
            return;
        m_Placing = TRUE;
        TrayRect(&m_rcPlace);
        m_HideOffset = min(m_HideOffset, GetHideLimit());
        PlaceWindow();
        AlignControls();
        m_Placing = FALSE;
    }

    VOID AlignDock(const RECT *prcClient)
    {
        INT Cell = DockCellSize(), Inset = DockInset(), Top = (prcClient->bottom - Cell) / 2;
        INT Clock = m_ClockPanel.m_hWnd ? 0 : ClockWidth(TRUE), Tasks = TasksWidth(), Left = Inset, Right, ClockX;

        if (!DockFloats())
            Left += DockLeft(prcClient->right, min(DockContentWidth(), (INT)prcClient->right), DockGap());
        if (m_Flat)
            Left = DockScale(SHELL_FLAT_BAR_MARGIN);
        Right = prcClient->right - (m_ClockSplit && m_ClockLeft ? 0 : Clock) -
                (m_Flat && Clock > 0 ? DockScale(SHELL_FLAT_TRAY_EDGE) : 0);
        if (m_ClockSplit && m_ClockLeft)
            Left = max(Left, Clock);
        m_StartButton.SetWindowPos(NULL, Left, Top, Cell, Cell, SWP_NOZORDER | SWP_NOACTIVATE);
        Left += Cell + DockScale(m_Flat ? SHELL_FLAT_BAR_GAP : 2);
        Tasks = max(0, min(Tasks, Right - Left));
        if (m_TaskSwitch != NULL)
            ::SetWindowPos(m_TaskSwitch, NULL, Left, Top, Tasks, Cell, SWP_NOZORDER | SWP_NOACTIVATE);
        if (m_Flat)
            ClockX = Right;
        else if (!m_ClockSplit)
            ClockX = min(Left + Tasks, (INT)prcClient->right - Clock);
        else
            ClockX = m_ClockLeft ? 0 : prcClient->right - Clock;
        if (m_ClockPanel.m_hWnd != NULL)
        {
            AlignClockPanel();
        }
        else if (m_Clock != NULL)
        {
            ::SetWindowPos(m_Clock, NULL, ClockX, 0, Clock, prcClient->bottom,
                           SWP_NOZORDER | SWP_NOACTIVATE | (GetHideClock() ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
        }
        if (m_TaskSwitch != NULL)
            ::SendMessageW(m_TaskSwitch, TSWM_UPDATETASKBARPOS, 0, 0);
    }

    VOID AlignControls()
    {
        RECT rcClient, rcClock;
        SIZE StartSize, ClockSize;
        BOOL Modern, Horizontal;

        if (!GetClientRect(&rcClient) || m_StartButton.m_hWnd == NULL)
            return;
        if (m_Dock)
        {
            AlignDock(&rcClient);
            return;
        }
        m_StartButton.UpdateSize();
        Modern = m_StartButton.IsModernTaskbar();
        Horizontal = IsEdgeHorizontal();
        StartSize = m_StartButton.GetSize();
        if (Horizontal)
        {
            StartSize.cy = rcClient.bottom;
            if (Modern)
                StartSize.cx = MulDiv(StartSize.cy, 6, 5);
        }
        StartSize.cx = min(StartSize.cx, rcClient.right);
        m_StartButton.SetWindowPos(NULL, 0, 0, StartSize.cx, StartSize.cy, SWP_NOZORDER | SWP_NOACTIVATE);

        SetRect(&rcClock, rcClient.right, rcClient.bottom, rcClient.right, rcClient.bottom);
        if (m_Clock != NULL)
        {
            ClockSize.cx = Horizontal ? 0 : rcClient.right;
            ClockSize.cy = Horizontal ? rcClient.bottom : 0;
            if (!GetHideClock())
            {
                ::SendMessageW(m_Clock, TNWM_GETMINIMUMSIZE, Horizontal && Modern ? TNWM_MINSIZE_MODERN : Horizontal,
                               (LPARAM)&ClockSize);
            }
            if (Horizontal)
                SetRect(&rcClock, rcClient.right - ClockSize.cx, 0, rcClient.right, rcClient.bottom);
            else
                SetRect(&rcClock, 0, rcClient.bottom - ClockSize.cy, rcClient.right, rcClient.bottom);
            ::SetWindowPos(m_Clock, NULL, rcClock.left, rcClock.top, rcClock.right - rcClock.left, rcClock.bottom - rcClock.top,
                           SWP_NOZORDER | SWP_NOACTIVATE | (GetHideClock() ? SWP_HIDEWINDOW : SWP_SHOWWINDOW));
        }
        if (m_TaskSwitch != NULL)
        {
            INT Left = Horizontal ? StartSize.cx + GetSystemMetrics(SM_CXSIZEFRAME) : 0;
            INT Top = Horizontal ? 0 : StartSize.cy + GetSystemMetrics(SM_CYSIZEFRAME);

            ::SetWindowPos(m_TaskSwitch, NULL, Left, Top, max(0, (Horizontal ? rcClock.left : rcClient.right) - Left),
                           max(0, (Horizontal ? rcClient.bottom : rcClock.top) - Top), SWP_NOZORDER | SWP_NOACTIVATE);
            ::SendMessageW(m_TaskSwitch, TSWM_UPDATETASKBARPOS, 0, 0);
        }
    }

    /* The work area of the monitor ends where its taskbar begins */
    VOID SetWorkArea(BOOL bReserve)
    {
        MONITORINFO mi = { sizeof(mi) };
        RECT rcWork = m_rcMonitor;

        RECT rcBand;

        if (bReserve && !m_bAutoHide)
        {
            BandRect(&rcBand);
            SubtractRect(&rcWork, &m_rcMonitor, &rcBand);
        }
        if (GetMonitorInfoW(MonitorFromRect(&m_rcMonitor, MONITOR_DEFAULTTONULL), &mi) && EqualRect(&mi.rcWork, &rcWork))
            return;
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &rcWork, SPIF_SENDCHANGE);
    }

public:
    CSecondaryTrayWindow()
        : m_TaskSwitch(NULL),
          m_Clock(NULL),
          m_Theme(NULL),
          m_Primary(NULL),
          m_PlasmaStyle(NULL),
          m_Thickness(0),
          m_RegionRadius(0),
          m_DockTint(0),
          m_Dock(FALSE),
          m_DockGlass(FALSE),
          m_ClockSplit(FALSE),
          m_ClockLeft(FALSE),
          m_Flat(FALSE),
          m_Placing(FALSE),
          m_Edge(ABE_BOTTOM),
          m_HideState(AUTOHIDE_SHOWN),
          m_HideOffset(0),
          m_bAutoHide(FALSE)
    {
        SetRectEmpty(&m_rcMonitor);
        ZeroMemory(&m_Layout, sizeof(m_Layout));
        SetRectEmpty(&m_rcPlace);
    }

    HRESULT Initialize(ITrayWindow *Primary, const RECT *prcMonitor, DWORD Edge, LONG Thickness)
    {
        DWORD ExStyle = WS_EX_TOOLWINDOW | (g_TaskbarSettings.sr.AlwaysOnTop ? WS_EX_TOPMOST : 0);

        ATLASSERT(Primary != NULL);
        ATLASSERT(Edge <= ABE_BOTTOM);
        ATLASSERT(Thickness > 0);
        m_Primary = Primary;
        m_Edge = Edge;
        m_rcMonitor = *prcMonitor;
        m_Thickness = Thickness;
        TrayRect(&m_rcPlace);
        if (Create(NULL, m_rcPlace, NULL, WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, ExStyle) == NULL)
            return E_FAIL;
        ReloadStyle();
        UpdateClockPanel();
        Place();
        ShowWindow(SW_SHOWNOACTIVATE);
        return S_OK;
    }

    VOID Close(BOOL bRestoreWorkArea)
    {
        if (m_hWnd == NULL)
            return;
        if (bRestoreWorkArea)
            SetWorkArea(FALSE);
        DestroyWindow();
    }

    BOOL IsOn(const RECT *prcMonitor)
    {
        return m_hWnd != NULL && EqualRect(&m_rcMonitor, prcMonitor);
    }

    BOOL Matches(DWORD Edge, LONG Thickness) const
    {
        return m_Edge == Edge && m_Thickness == Thickness;
    }

    /* The taskbar moved with its display when the displays were laid out again */
    BOOL StaysOnItsDisplay(const RECT *prcMainMonitor, DWORD Edge, LONG Thickness)
    {
        MONITORINFO mi = { sizeof(mi) };
        POINT ptShift = GetHideShift();
        RECT rcTray;

        if (m_hWnd == NULL || m_Edge != Edge || !GetWindowRect(&rcTray))
            return FALSE;
        OffsetRect(&rcTray, -ptShift.x, -ptShift.y);
        if (!GetMonitorInfoW(MonitorFromRect(&rcTray, MONITOR_DEFAULTTONULL), &mi) || EqualRect(&mi.rcMonitor, prcMainMonitor))
            return FALSE;
        m_rcMonitor = mi.rcMonitor;
        m_Thickness = Thickness;
        Place();
        return TRUE;
    }

    VOID Follow(const TaskbarSettings *Settings)
    {
        BOOL bAutoHide = Settings->sr.AutoHide, bTopMost = (GetExStyle() & WS_EX_TOPMOST) != 0;

        ATLASSERT(m_hWnd != NULL);
        if (bTopMost != !!Settings->sr.AlwaysOnTop)
        {
            SetWindowPos(Settings->sr.AlwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                         SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        }
        if (m_bAutoHide != bAutoHide)
        {
            m_bAutoHide = bAutoHide;
            m_HideState = AUTOHIDE_SHOWN;
            m_HideOffset = 0;
            KillTimer(TIMER_ID_AUTOHIDE);
            if (bAutoHide)
                SetTimer(TIMER_ID_MOUSETRACK, MOUSETRACK_INTERVAL, NULL);
            else
                KillTimer(TIMER_ID_MOUSETRACK);
            Place();
        }
        SetWorkArea(TRUE);
    }

    VOID RefreshTaskPlaces()
    {
        ATLASSERT(m_hWnd != NULL);
        ::SendMessageW(m_TaskSwitch, TSWM_REFRESHPLACES, 0, 0);
    }

    /* ITrayWindow */
    HRESULT STDMETHODCALLTYPE Open() override
    {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Close() override
    {
        return S_OK;
    }

    HWND STDMETHODCALLTYPE GetHWND() override
    {
        return m_hWnd;
    }

    BOOL STDMETHODCALLTYPE IsSpecialHWND(IN HWND hWnd) override
    {
        return hWnd == m_hWnd || hWnd == m_StartButton.m_hWnd || hWnd == m_TaskSwitch || hWnd == m_Clock ||
               (hWnd != NULL && hWnd == m_ClockPanel.m_hWnd) || m_Primary->IsSpecialHWND(hWnd);
    }

    BOOL STDMETHODCALLTYPE IsHorizontal() override
    {
        return IsEdgeHorizontal();
    }

    HWND STDMETHODCALLTYPE DisplayProperties() override
    {
        return m_Primary->DisplayProperties();
    }

    BOOL STDMETHODCALLTYPE ExecContextMenuCmd(IN UINT uiCmd) override
    {
        return m_Primary->ExecContextMenuCmd(uiCmd);
    }

    BOOL STDMETHODCALLTYPE Lock(IN BOOL bLock) override
    {
        return m_Primary->Lock(bLock);
    }

    BOOL STDMETHODCALLTYPE IsTaskWnd(HWND hWnd) override
    {
        return m_Primary->IsTaskWnd(hWnd);
    }

    HRESULT STDMETHODCALLTYPE NotifyFullScreenToAppBars(HMONITOR hMonitor, BOOL bFullOpening) override
    {
        return m_Primary->NotifyFullScreenToAppBars(hMonitor, bFullOpening);
    }

    LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HRESULT hr;

        SetWindowTheme(m_hWnd, L"TaskBar", NULL);
        m_Theme = OpenThemeData(m_hWnd, L"TaskBar");
        if (m_StartButton.Create(m_hWnd) == NULL)
            return -1;
        hr = CTaskSwitchWnd_CreateInstance(m_hWnd, this, IID_PPV_ARG(IUnknown, &m_TaskSwitchInstance));
        if (SUCCEEDED(hr))
            hr = IUnknown_GetWindow(m_TaskSwitchInstance, &m_TaskSwitch);
        if (SUCCEEDED(hr))
            hr = CTrayClockWnd_CreateInstance(m_hWnd, IID_PPV_ARG(IUnknown, &m_ClockInstance));
        if (SUCCEEDED(hr))
            hr = IUnknown_GetWindow(m_ClockInstance, &m_Clock);
        return FAILED_UNEXPECTEDLY(hr) ? -1 : 0;
    }

    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_Theme)
            CloseThemeData(m_Theme);
        m_Theme = NULL;
        if (m_PlasmaStyle && ShellThemeEngine())
            ShellThemeEngine()->CloseStyle(m_PlasmaStyle);
        m_PlasmaStyle = NULL;
        m_Dock = FALSE;
        return 0;
    }

    BOOL DrawPlasmaBackground(HDC hdc)
    {
        static const PCWSTR Prefixes[] = { L"west", L"north", L"east", L"south" };
        static const DWORD Borders[] = { LNT_FRAME_BORDER_RIGHT, LNT_FRAME_BORDER_BOTTOM, LNT_FRAME_BORDER_LEFT,
                                         LNT_FRAME_BORDER_TOP };
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        COLORREF Base = m_DockTint;
        RECT rect;

        if (!Engine || !m_PlasmaStyle)
            return FALSE;
        ATLASSERT(m_Edge < _countof(Prefixes) && m_Edge < _countof(Borders));
        GetClientRect(&rect);
        if (m_DockGlass || SUCCEEDED(Engine->SchemeColor(Engine->StyleColors(m_PlasmaStyle), LntColorSetWindow,
                                                         LntColorStateActive, LntBackgroundNormal, &Base)))
        {
            HBRUSH hbr = CreateSolidBrush(Base);

            FillRect(hdc, &rect, hbr);
            DeleteObject(hbr);
        }
        Engine->DrawFrame(m_PlasmaStyle, hdc, &rect, L"widgets/panel-background", Prefixes[m_Edge],
                          DockFloats() ? LNT_FRAME_BORDER_ALL : Borders[m_Edge], GetDeviceCaps(hdc, LOGPIXELSY),
                          LntColorSetWindow, LntSvgStatusNormal);
        return TRUE;
    }

    LRESULT OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        AlignControls();
        return 0;
    }

    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HDC hdc = (HDC)wParam;
        COLORREF crMaterial;
        RECT rect;

        if (DrawPlasmaBackground(hdc))
            return TRUE;
        if (!m_Theme)
        {
            bHandled = FALSE;
            return 0;
        }
        GetClientRect(&rect);
        if (ShellGetTaskbarMaterial(&crMaterial) && ShellColorIsLight(crMaterial))
        {
            RECT rcEdge = { rect.left, rect.top, rect.right, rect.top + 1 };
            HBRUSH hbr = CreateSolidBrush(crMaterial);

            FillRect(hdc, &rect, hbr);
            DeleteObject(hbr);
            if (IsEdgeHorizontal())
            {
                hbr = CreateSolidBrush(RGB(190, 190, 190));
                FillRect(hdc, &rcEdge, hbr);
                DeleteObject(hbr);
            }
        }
        else
        {
            static const INT Parts[] = { TBP_BACKGROUNDLEFT, TBP_BACKGROUNDTOP, TBP_BACKGROUNDRIGHT, TBP_BACKGROUNDBOTTOM };

            ATLASSERT(m_Edge < _countof(Parts));
            DrawThemeBackground(m_Theme, hdc, Parts[m_Edge], 0, &rect, 0);
        }
        return TRUE;
    }

    LRESULT OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_Theme)
            CloseThemeData(m_Theme);
        m_Theme = OpenThemeData(m_hWnd, L"TaskBar");
        /* SetWindowTheme sends this before the Start button exists */
        if (m_StartButton.m_hWnd == NULL)
            return 0;
        ReloadStyle();
        UpdateClockPanel();
        m_StartButton.SendMessage(WM_THEMECHANGED, 0, 0);
        if (!IsRectEmpty(&m_rcMonitor) && m_Thickness > 0)
        {
            Place();
            ShapeDock();
            SetWorkArea(TRUE);
        }
        RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_ALLCHILDREN);
        return 0;
    }

    LRESULT OnGetDockCell(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return m_Dock ? MAKELRESULT(DockCellSize(), m_Flat ? MulDiv(DockCellSize(), 3, 5) : MulDiv(DockCellSize(), 3, 4)) : 0;
    }

    LRESULT OnDockContentChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_Dock && m_TaskSwitch != NULL)
            Place();
        return 0;
    }

    LRESULT OnCtlColorBtn(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        SetBkMode((HDC)wParam, TRANSPARENT);
        return (LRESULT)GetStockObject(HOLLOW_BRUSH);
    }

    LRESULT OnOpenStartMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        ::SendMessageW(m_Primary->GetHWND(), TWM_OPENSTARTMENU, (WPARAM)m_StartButton.m_hWnd, 0);
        return 0;
    }

    LRESULT OnContextMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HWND hwndPrimary = m_Primary->GetHWND();

        return ::SendMessageW(hwndPrimary, WM_CONTEXTMENU, (WPARAM)hwndPrimary, lParam);
    }

    LRESULT OnNotify(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        const NMHDR *pnmh = (const NMHDR *)lParam;

        if (pnmh != NULL && pnmh->code == NTNWM_REALIGN)
        {
            if (m_Dock)
                Place();
            else
                AlignControls();
        }
        bHandled = FALSE;
        return 0;
    }

    LRESULT OnForwardToChildren(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_TaskSwitch != NULL)
            ::SendMessageW(m_TaskSwitch, uMsg, wParam, lParam);
        if (m_Clock != NULL)
            ::SendMessageW(m_Clock, uMsg, wParam, lParam);
        AlignControls();
        return 0;
    }

    /* The controls cover the taskbar, and this comes from each of them when the pointer moves over it */
    LRESULT OnSetCursor(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_bAutoHide)
            SetTimer(TIMER_ID_MOUSETRACK, MOUSETRACK_INTERVAL, NULL);
        bHandled = FALSE;
        return 0;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_bAutoHide && wParam == TIMER_ID_MOUSETRACK)
            TrackPointer();
        else if (m_bAutoHide && wParam == TIMER_ID_AUTOHIDE)
            StepAutoHide();
        return 0;
    }

    DECLARE_WND_CLASS_EX(L"Shell_SecondaryTrayWnd", CS_DBLCLKS, COLOR_3DFACE)

    BEGIN_MSG_MAP(CSecondaryTrayWindow)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_THEMECHANGED, OnThemeChanged)
        MESSAGE_HANDLER(WM_CTLCOLORBTN, OnCtlColorBtn)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
        MESSAGE_HANDLER(WM_NOTIFY, OnNotify)
        MESSAGE_HANDLER(WM_TIMECHANGE, OnForwardToChildren)
        MESSAGE_HANDLER(TWM_SETTINGSCHANGED, OnForwardToChildren)
        MESSAGE_HANDLER(TWM_OPENSTARTMENU, OnOpenStartMenu)
        MESSAGE_HANDLER(TWM_GETDOCKCELL, OnGetDockCell)
        MESSAGE_HANDLER(TWM_DOCKCONTENTCHANGED, OnDockContentChanged)
        MESSAGE_HANDLER(WM_SETCURSOR, OnSetCursor)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
    END_MSG_MAP()

    DECLARE_NOT_AGGREGATABLE(CSecondaryTrayWindow)
    DECLARE_PROTECT_FINAL_CONSTRUCT()
    BEGIN_COM_MAP(CSecondaryTrayWindow)
    END_COM_MAP()
};

class CTrayGlassWindow :
    public CWindowImpl<CTrayGlassWindow, CWindow, CControlWinTraits>
{
    HLNTSTYLE m_Style;
    DWORD m_Borders;
    COLORREF m_Tint;
    BOOL m_Glass;
    INT m_Radius;

public:
    CTrayGlassWindow() : m_Style(NULL), m_Borders(0), m_Tint(0), m_Glass(FALSE), m_Radius(0)
    {
    }

    HWND Open()
    {
        DWORD ExStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                        (g_TaskbarSettings.sr.AlwaysOnTop ? WS_EX_TOPMOST : 0);
        RECT rcGlass = { 0, 0, 0, 0 };

        ATLASSERT(m_hWnd == NULL);
        if (!Create(NULL, rcGlass, NULL, WS_POPUP, ExStyle))
            return NULL;
        SetLayeredWindowAttributes(m_hWnd, 0, 0, LWA_ALPHA);
        return m_hWnd;
    }

    VOID Begin(HLNTSTYLE Style, DWORD Borders, INT Radius, INT SampleWidth, INT SampleHeight)
    {
        ATLASSERT(m_hWnd != NULL);
        ATLASSERT(Radius >= 0);
        m_Style = Style;
        m_Borders = Borders;
        m_Radius = Radius;
        m_Glass = ShellPlasmaGlass(m_hWnd, Style, L"widgets/panel-background", L"south", SampleWidth, SampleHeight,
                                   GetDpiForWindow(m_hWnd), &m_Tint);
        SetWindowRgn(NULL, FALSE);
        if (Radius && Radius <= (INT)DWM_CORNER_RADIUS_MAX)
            SetPropW(m_hWnd, DWM_PROP_CORNER_RADIUS, (HANDLE)(ULONG_PTR)Radius);
        else
            RemovePropW(m_hWnd, DWM_PROP_CORNER_RADIUS);
        RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE);
    }

    VOID Place(HWND hwndAbove, const RECT *prc, BYTE Alpha)
    {
        INT Width = prc->right - prc->left, Height = prc->bottom - prc->top;
        RECT rcOld;
        BOOL bResized;

        ATLASSERT(m_hWnd != NULL);
        GetWindowRect(&rcOld);
        bResized = rcOld.right - rcOld.left != Width || rcOld.bottom - rcOld.top != Height;
        SetLayeredWindowAttributes(m_hWnd, 0, Alpha, LWA_ALPHA);
        if (bResized && m_Radius > (INT)DWM_CORNER_RADIUS_MAX)
            SetWindowRgn(CreateRoundRectRgn(0, 0, Width + 1, Height + 1, 2 * m_Radius, 2 * m_Radius), FALSE);
        SetWindowPos(hwndAbove, prc->left, prc->top, Width, Height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        if (bResized)
            RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE);
        UpdateWindow();
    }

    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        HDC hdc = (HDC)wParam;
        COLORREF Base = m_Tint;
        RECT rect;

        GetClientRect(&rect);
        if (!Engine || !m_Style)
            return TRUE;
        if (m_Glass || SUCCEEDED(Engine->SchemeColor(Engine->StyleColors(m_Style), LntColorSetWindow,
                                                     LntColorStateActive, LntBackgroundNormal, &Base)))
        {
            HBRUSH hbr = CreateSolidBrush(Base);

            FillRect(hdc, &rect, hbr);
            DeleteObject(hbr);
        }
        Engine->DrawFrame(m_Style, hdc, &rect, L"widgets/panel-background", L"south", m_Borders,
                          GetDeviceCaps(hdc, LOGPIXELSY), LntColorSetWindow, LntSvgStatusNormal);
        return TRUE;
    }

    LRESULT OnNcHitTest(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return HTTRANSPARENT;
    }

    DECLARE_WND_CLASS_EX(L"PlasmaTaskbarGlass", 0, COLOR_WINDOW)

    BEGIN_MSG_MAP(CTrayGlassWindow)
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_NCHITTEST, OnNcHitTest)
    END_MSG_MAP()
};

#define TRAY_SCRIM_ALPHA  0x80
#define TRAY_SCRIM_STRENGTH 48

class CTrayScrimWindow :
    public CWindowImpl<CTrayScrimWindow, CWindow, CControlWinTraits>
{
    HBITMAP m_hbm;
    SIZE m_Size;

public:
    CTrayScrimWindow() : m_hbm(NULL)
    {
        m_Size.cx = m_Size.cy = 0;
    }

    ~CTrayScrimWindow()
    {
        if (m_hbm)
            DeleteObject(m_hbm);
    }

    HWND Open()
    {
        DWORD ExStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE |
                        (g_TaskbarSettings.sr.AlwaysOnTop ? WS_EX_TOPMOST : 0);
        DWM_BLURBEHIND Blur = { DWM_BB_ENABLE | DWM_BB_BLURREGION, TRUE, NULL, FALSE };
        RECT rcScrim = { 0, 0, 0, 0 };

        ATLASSERT(m_hWnd == NULL);
        if (!Create(NULL, rcScrim, NULL, WS_POPUP, ExStyle))
            return NULL;
        SetPropW(m_hWnd, DWM_PROP_BACKGROUND_EFFECT,
                 (HANDLE)(ULONG_PTR)DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_BOTTOM, TRAY_SCRIM_STRENGTH));
        DwmEnableBlurBehindWindow(m_hWnd, &Blur);
        return m_hWnd;
    }

    VOID Present(HWND hwndAbove, const RECT *prc, BYTE Opacity)
    {
        SIZE Size = { prc->right - prc->left, prc->bottom - prc->top };
        POINT ptDst = { prc->left, prc->top }, ptSrc = { 0, 0 };
        BLENDFUNCTION Blend = { AC_SRC_OVER, 0, Opacity, AC_SRC_ALPHA };
        HDC hdcScreen, hdcMem;
        HGDIOBJ hbmOld;

        ATLASSERT(m_hWnd != NULL);
        if (!Opacity || Size.cx <= 0 || Size.cy <= 0)
        {
            ShowWindow(SW_HIDE);
            return;
        }
        if (!m_hbm || Size.cx != m_Size.cx || Size.cy != m_Size.cy)
        {
            BITMAPINFO bmi = { { sizeof(BITMAPINFOHEADER), Size.cx, -Size.cy, 1, 32, BI_RGB } };
            PULONG pBits = NULL;

            if (m_hbm)
                DeleteObject(m_hbm);
            m_hbm = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, (PVOID *)&pBits, NULL, 0);
            m_Size.cx = m_Size.cy = 0;
            if (!m_hbm || !pBits)
                return;
            for (LONG y = 0; y < Size.cy; y++)
            {
                ULONG Alpha = (ULONG)floor(TRAY_SCRIM_ALPHA * (y + 0.5) / Size.cy + 0.5);

                for (LONG x = 0; x < Size.cx; x++)
                    pBits[y * Size.cx + x] = Alpha << 24;
            }
            m_Size = Size;
        }
        hdcScreen = ::GetDC(NULL);
        hdcMem = CreateCompatibleDC(hdcScreen);
        if (hdcMem)
        {
            hbmOld = SelectObject(hdcMem, m_hbm);
            UpdateLayeredWindow(m_hWnd, hdcScreen, &ptDst, &Size, hdcMem, &ptSrc, 0, &Blend, ULW_ALPHA);
            SelectObject(hdcMem, hbmOld);
            DeleteDC(hdcMem);
        }
        ::ReleaseDC(NULL, hdcScreen);
        SetWindowPos(hwndAbove, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (!IsWindowVisible())
            ShowWindow(SW_SHOWNOACTIVATE);
    }

    LRESULT OnNcHitTest(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return HTTRANSPARENT;
    }

    DECLARE_WND_CLASS_EX(L"PlasmaTaskbarScrim", 0, COLOR_WINDOW)

    BEGIN_MSG_MAP(CTrayScrimWindow)
        MESSAGE_HANDLER(WM_NCHITTEST, OnNcHitTest)
    END_MSG_MAP()
};

class CTrayWindow :
    public CComCoClass<CTrayWindow>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public CWindowImpl < CTrayWindow, CWindow, CControlWinTraits >,
    public CAppBarManager,
    public ITrayWindow,
    public IShellDesktopTray,
    public IOleWindow,
    public IContextMenu
{
    CStartButton m_StartButton;
    CTrayShowDesktopButton* m_pShowDesktopButton;
    CComObject<CSecondaryTrayWindow> *m_SecondaryTrays[TRAY_MAX_SECONDARY];
    UINT m_SecondaryTrayCount;
    BOOL m_SecondaryTraysUpdating;
    BOOL m_SecondaryTraysStale;
    BOOL m_DisplayChanging;
    BOOL m_DisplayChangePending;
    HWND m_StartAnchor;

    CComPtr<IMenuBand>  m_StartMenuBand;
    CComPtr<IMenuPopup> m_StartMenuPopup;

    CComPtr<IDeskBand> m_TaskBand;
    CComPtr<IContextMenu> m_ContextMenu;
    HTHEME m_Theme;
    HLNTSTYLE m_PlasmaStyle;
    BOOL m_Dock;
    BOOL m_DockRelayout;
    BOOL m_TrayPanelDeferred;
    INT m_DockHeight;
    LNT_PANEL_ALIGNMENT m_DockAlign;
    BOOL m_DockFill;
    BOOL m_Flat;
    BOOL m_DockCustom;
    BOOL m_TrayLeft;
    BOOL m_DockGlass;
    COLORREF m_DockTint;
    BOOL m_TraySplit;
    BOOL m_DockSolid;
    BOOL m_DockSolidApplying;
    INT m_DockBand;
    INT m_DockBandFrom;
    ULONGLONG m_DockBandStart;
    HWINEVENTHOOK m_SolidHooks[3];
    CTrayPanelWindow m_TrayPanel;
    CTrayScrimWindow m_Scrim;
    CTrayGlassWindow m_PlateGlass;
    CTrayGlassWindow m_CapsuleGlass;
    BOOL m_DockAnimating;
    BOOL m_DockBare;
    BOOL m_DockHold;
    double m_DockProgress;
    double m_DockLevelFrom;
    BOOL m_DockLumaValid;
    BOOL m_Realigning;
    ULONG m_DockLuma;
    ULONG m_DockLumaFrom;
    ULONG m_DockLumaTo;
    ULONGLONG m_DockLumaStart;

    HFONT m_Font;

    HWND m_DesktopWnd;
    HWND m_RaiseForeground;
    HWND m_ActivatedWhileRaising;
    BOOL m_DesktopRaised;
    BOOL m_DesktopRaising;
    BOOL m_ToggleDesktopAgain;
    HWND m_Rebar;
    HWND m_TaskSwitch;
    HWND m_TrayNotify;

    CComPtr<IUnknown> m_TrayNotifyInstance;

    DWORD    m_Position;
    HMONITOR m_Monitor;
    HMONITOR m_PreviousMonitor;
    DWORD    m_DraggingPosition;
    HMONITOR m_DraggingMonitor;

    RECT m_TrayRects[4];
    SIZE m_TraySize;

    HWND m_TrayPropertiesOwner;
    HWND m_RunFileDlgOwner;

    UINT m_AutoHideState;
    SIZE m_AutoHideOffset;
    TRACKMOUSEEVENT m_MouseTrackingInfo;

    HDPA m_ShellServices;
    BOOL m_StartMenuDismissed;
    LONG m_StartMenuDismissTime;

public:
    CComPtr<ITrayBandSite> m_TrayBandSite;

    union
    {
        DWORD Flags;
        struct
        {
            /* UI Status */
            DWORD InSizeMove : 1;
            DWORD IsDragging : 1;
            DWORD ThemeLayoutPending : 1;
        };
    };

public:
    CTrayWindow() :
        m_StartButton(),
        m_pShowDesktopButton(NULL),
        m_SecondaryTrayCount(0),
        m_SecondaryTraysUpdating(FALSE),
        m_SecondaryTraysStale(FALSE),
        m_DisplayChanging(FALSE),
        m_DisplayChangePending(FALSE),
        m_StartAnchor(NULL),
        m_Theme(NULL),
        m_PlasmaStyle(NULL),
        m_Dock(FALSE),
        m_DockRelayout(FALSE),
        m_TrayPanelDeferred(FALSE),
        m_DockHeight(0),
        m_DockAlign(LntPanelAlignCenter),
        m_DockFill(FALSE),
        m_Flat(FALSE),
        m_DockCustom(FALSE),
        m_TrayLeft(FALSE),
        m_DockGlass(FALSE),
        m_DockTint(0),
        m_TraySplit(FALSE),
        m_DockSolid(FALSE),
        m_DockSolidApplying(FALSE),
        m_DockBand(0),
        m_DockBandFrom(0),
        m_DockBandStart(0),
        m_DockAnimating(FALSE),
        m_DockBare(FALSE),
        m_DockHold(FALSE),
        m_DockProgress(1.0),
        m_DockLevelFrom(0.0),
        m_DockLumaValid(FALSE),
        m_Realigning(FALSE),
        m_DockLuma(0),
        m_DockLumaFrom(0),
        m_DockLumaTo(0),
        m_DockLumaStart(0),
        m_Font(NULL),
        m_DesktopWnd(NULL),
        m_RaiseForeground(NULL),
        m_ActivatedWhileRaising(NULL),
        m_DesktopRaised(FALSE),
        m_DesktopRaising(FALSE),
        m_ToggleDesktopAgain(FALSE),
        m_Rebar(NULL),
        m_TaskSwitch(NULL),
        m_TrayNotify(NULL),
        m_Position(0),
        m_Monitor(NULL),
        m_PreviousMonitor(NULL),
        m_DraggingPosition(0),
        m_DraggingMonitor(NULL),
        m_TrayPropertiesOwner(NULL),
        m_RunFileDlgOwner(NULL),
        m_AutoHideState(NULL),
        m_ShellServices(NULL),
        m_StartMenuDismissed(FALSE),
        m_StartMenuDismissTime(0),
        Flags(0)
    {
        ZeroMemory(m_SecondaryTrays, sizeof(m_SecondaryTrays));
        ZeroMemory(m_SolidHooks, sizeof(m_SolidHooks));
        ZeroMemory(&m_TrayRects, sizeof(m_TrayRects));
        ZeroMemory(&m_TraySize, sizeof(m_TraySize));
        ZeroMemory(&m_AutoHideOffset, sizeof(m_AutoHideOffset));
        ZeroMemory(&m_MouseTrackingInfo, sizeof(m_MouseTrackingInfo));
    }

    virtual ~CTrayWindow()
    {
        if (m_ShellServices != NULL)
        {
            ShutdownShellServices(m_ShellServices);
            m_ShellServices = NULL;
        }

        if (m_Font != NULL)
        {
            DeleteObject(m_Font);
            m_Font = NULL;
        }

        if (m_Theme)
        {
            CloseThemeData(m_Theme);
            m_Theme = NULL;
        }

        PostQuitMessage(0);
    }





    /**********************************************************
     *    ##### command handling #####
     */

    HRESULT ExecResourceCmd(int id)
    {
        WCHAR szCommand[256];
        WCHAR *pszParameters;

        if (!LoadStringW(hExplorerInstance,
                         id,
                         szCommand,
                         _countof(szCommand)))
        {
            return E_FAIL;
        }

        pszParameters = wcschr(szCommand, L'>');
        if (pszParameters)
        {
            *pszParameters = 0;
            pszParameters++;
        }

        ShellExecuteW(m_hWnd, NULL, szCommand, pszParameters, NULL, SW_SHOWNORMAL);
        return S_OK;
    }

    void SaveState()
    {
        if (SHRestricted(REST_NOSAVESET))
            return;

        if (m_DesktopWnd)
            ::SendMessageW(m_DesktopWnd, WM_PROGMAN_SAVESTATE, 0, 0);

        if (SHRestricted(REST_CLEARRECENTDOCSONEXIT))
            ClearRecentAndMru();
    }

    void RefreshStartMenuSettings()
    {
        if (m_StartMenuPopup)
            IUnknown_Exec(m_StartMenuPopup, CLSID_MenuBand, 0x10000000, 0, NULL, NULL);
    }

    LRESULT DoExitWindows()
    {
        if (SHRestricted(REST_NOCLOSE))
            return 0;

        if (GetAsyncKeyState(VK_SHIFT) < 0 ||
            !SHGetValueW(HKEY_CURRENT_USER, REGSTR_PATH_EXPLORER L"\\Advanced", L"StartMenuForceRefresh", NULL, NULL, NULL))
        {
            RefreshStartMenuSettings();
        }

        SaveState();

        /* Display the ReactOS Shutdown Dialog */
        ExitWindowsDialog(m_hWnd);

        /*
         * If the user presses CTRL+ALT+SHIFT while exiting
         * the shutdown dialog, exit the shell cleanly.
         */
        if ((GetKeyState(VK_CONTROL) & 0x8000) &&
            (GetKeyState(VK_SHIFT)   & 0x8000) &&
            (GetKeyState(VK_MENU)    & 0x8000))
        {
            PostMessage(WM_QUIT, 0, 0);
        }
        return 0;
    }

    DWORD WINAPI RunFileDlgThread()
    {
        HWND hwnd;
        RECT posRect;

        m_StartButton.GetWindowRect(&posRect);

        hwnd = CreateWindowEx(0,
                              WC_STATIC,
                              NULL,
                              WS_OVERLAPPED | WS_DISABLED | WS_CLIPSIBLINGS | WS_BORDER | SS_LEFT,
                              posRect.left,
                              posRect.top,
                              posRect.right - posRect.left,
                              posRect.bottom - posRect.top,
                              NULL,
                              NULL,
                              NULL,
                              NULL);

        m_RunFileDlgOwner = hwnd;

        // build the default directory from two environment variables
        CStringW strDefaultDir, strHomePath;
        strDefaultDir.GetEnvironmentVariable(L"HOMEDRIVE");
        strHomePath.GetEnvironmentVariable(L"HOMEPATH");
        strDefaultDir += strHomePath;

        RunFileDlg(hwnd, NULL, (LPCWSTR)strDefaultDir, NULL, NULL, RFF_CALCDIRECTORY);

        m_RunFileDlgOwner = NULL;
        ::DestroyWindow(hwnd);

        return 0;
    }

    static DWORD WINAPI s_RunFileDlgThread(IN OUT PVOID pParam)
    {
        CTrayWindow * This = (CTrayWindow*) pParam;
        return This->RunFileDlgThread();
    }

    void DisplayRunFileDlg()
    {
        HWND hRunDlg;
        if (m_RunFileDlgOwner)
        {
            hRunDlg = ::GetLastActivePopup(m_RunFileDlgOwner);
            if (hRunDlg != NULL &&
                hRunDlg != m_RunFileDlgOwner)
            {
                SetForegroundWindow(hRunDlg);
                return;
            }
        }

        HANDLE hThread = CreateThread(NULL, 0, s_RunFileDlgThread, this, 0, NULL);
        if (hThread)
            CloseHandle(hThread);
    }

    DWORD WINAPI TrayPropertiesThread()
    {
        HWND hwnd;
        RECT posRect;

        m_StartButton.GetWindowRect(&posRect);
        hwnd = CreateWindowEx(0,
                              WC_STATIC,
                              NULL,
                              WS_OVERLAPPED | WS_DISABLED | WS_CLIPSIBLINGS | WS_BORDER | SS_LEFT,
                              posRect.left,
                              posRect.top,
                              posRect.right - posRect.left,
                              posRect.bottom - posRect.top,
                              NULL,
                              NULL,
                              NULL,
                              NULL);

        m_TrayPropertiesOwner = hwnd;

        DisplayTrayProperties(hwnd, m_hWnd);

        m_TrayPropertiesOwner = NULL;
        ::DestroyWindow(hwnd);

        return 0;
    }

    static DWORD WINAPI s_TrayPropertiesThread(IN OUT PVOID pParam)
    {
        CTrayWindow *This = (CTrayWindow*) pParam;

        return This->TrayPropertiesThread();
    }

    HWND STDMETHODCALLTYPE DisplayProperties() override
    {
        HWND hTrayProp;

        if (m_TrayPropertiesOwner)
        {
            hTrayProp = ::GetLastActivePopup(m_TrayPropertiesOwner);
            if (hTrayProp != NULL &&
                hTrayProp != m_TrayPropertiesOwner)
            {
                SetForegroundWindow(hTrayProp);
                return NULL;
            }
        }

        HANDLE hThread = CreateThread(NULL, 0, s_TrayPropertiesThread, this, 0, NULL);
        if (hThread)
            CloseHandle(hThread);
        return NULL;
    }

    VOID OpenCommonStartMenuDirectory(IN HWND hWndOwner, IN LPCTSTR lpOperation)
    {
        WCHAR szDir[MAX_PATH];

        if (SHGetSpecialFolderPath(hWndOwner,
            szDir,
            CSIDL_COMMON_STARTMENU,
            FALSE))
        {
            ShellExecute(hWndOwner,
                         lpOperation,
                         szDir,
                         NULL,
                         NULL,
                         SW_SHOWNORMAL);
        }
    }

    VOID OpenTaskManager(IN HWND hWndOwner)
    {
        ShellExecute(hWndOwner,
                     TEXT("open"),
                     TEXT("taskmgr11.exe"),
                     NULL,
                     NULL,
                     SW_SHOWNORMAL);
    }

    VOID ToggleDesktop()
    {
        if (m_DesktopRaising)
            m_ToggleDesktopAgain = !m_ToggleDesktopAgain;
        else
            RaiseDesktop(!m_DesktopRaised, m_DesktopRaised);
    }

    BOOL STDMETHODCALLTYPE ExecContextMenuCmd(IN UINT uiCmd) override
    {
        switch (uiCmd)
        {
        case ID_SHELL_CMD_PROPERTIES:
            ShellExecuteW(m_hWnd, NULL, L"ms-settings:taskbar", NULL, NULL, SW_NORMAL);
            break;

        case ID_SHELL_CMD_OPEN_ALL_USERS:
            OpenCommonStartMenuDirectory(m_hWnd,
                                         TEXT("open"));
            break;

        case ID_SHELL_CMD_EXPLORE_ALL_USERS:
            OpenCommonStartMenuDirectory(m_hWnd,
                                         TEXT("explore"));
            break;

        case ID_SHELL_CMD_OPEN_TASKMGR:
        {
            WCHAR Path[MAX_PATH];
            const UINT Length = GetSystemDirectoryW(Path, ARRAYSIZE(Path));
            if (!Length || Length >= ARRAYSIZE(Path) ||
                !PathAppendW(Path, L"taskmgr11.exe") ||
                reinterpret_cast<INT_PTR>(ShellExecuteW(m_hWnd, L"open", Path, NULL, NULL, SW_SHOWNORMAL)) <= 32)
            {
                OpenTaskManager(m_hWnd);
            }
            break;
        }

        case ID_SHELL_CMD_UNDO_ACTION:
            RestoreWindowPos();
            break;

        case ID_SHELL_CMD_SHOW_DESKTOP:
            ShowDesktop();
            break;

        case ID_SHELL_CMD_TILE_WND_H:
            OnAppBarNotifyAll(NULL, NULL, ABN_WINDOWARRANGE, TRUE);
            if (g_Arrangement == NONE)
            {
                BackupWindowPos();
            }
            TileWindows(NULL, MDITILE_HORIZONTAL, NULL, 0, NULL);
            OnAppBarNotifyAll(NULL, NULL, ABN_WINDOWARRANGE, FALSE);
            g_Arrangement = TILED;
            break;

        case ID_SHELL_CMD_TILE_WND_V:
            OnAppBarNotifyAll(NULL, NULL, ABN_WINDOWARRANGE, TRUE);
            if (g_Arrangement == NONE)
            {
                BackupWindowPos();
            }
            TileWindows(NULL, MDITILE_VERTICAL, NULL, 0, NULL);
            OnAppBarNotifyAll(NULL, NULL, ABN_WINDOWARRANGE, FALSE);
            g_Arrangement = TILED;
            break;

        case ID_SHELL_CMD_CASCADE_WND:
            OnAppBarNotifyAll(NULL, NULL, ABN_WINDOWARRANGE, TRUE);
            if (g_Arrangement == NONE)
            {
                BackupWindowPos();
            }
            CascadeWindows(NULL, MDITILE_SKIPDISABLED, NULL, 0, NULL);
            OnAppBarNotifyAll(NULL, NULL, ABN_WINDOWARRANGE, FALSE);
            g_Arrangement = CASCADED;
            break;

        case ID_SHELL_CMD_CUST_NOTIF:
            ShowCustomizeNotifyIcons(hExplorerInstance, m_hWnd);
            break;

        case ID_SHELL_CMD_ADJUST_DAT:
            ShellExecuteW(m_hWnd, NULL, L"ms-settings:dateandtime", NULL, NULL, SW_NORMAL);
            break;

        case ID_SHELL_CMD_RESTORE_ALL:
            RestoreAll();
            break;

        default:
            TRACE("ITrayWindow::ExecContextMenuCmd(%u): Unhandled Command ID!\n", uiCmd);
            return FALSE;
        }

        return TRUE;
    }

    VOID HideStartMenu()
    {
        if (m_StartMenuPopup)
            m_StartMenuPopup->OnSelect(MPOS_CANCELLEVEL);
        else
            StartMenu2_Hide();
    }

    VOID SelectStartMenu()
    {
        BOOL classic = !m_Theme || ShellLayoutIsClassic();

        if (classic == (m_StartMenuPopup != NULL))
            return;
        HideStartMenu();
        if (m_StartMenuPopup)
            IUnknown_SetSite(m_StartMenuPopup, NULL);
        m_StartMenuBand.Release();
        m_StartMenuPopup.Release();
        if (classic)
        {
            m_StartMenuPopup.Attach(CreateStartMenu(this, &m_StartMenuBand,
                                                    LoadBitmapW(hExplorerInstance, MAKEINTRESOURCEW(IDB_STARTMENU)),
                                                    g_TaskbarSettings.sr.SmSmallIcons));
        }
    }

    VOID ShowFolder(INT csidl, BOOL bExplore)
    {
        SHELLEXECUTEINFOW sei = { sizeof(sei), SEE_MASK_INVOKEIDLIST };
        if (bExplore)
            sei.lpVerb = L"explore";
        sei.nShow = SW_SHOWNORMAL;
        sei.lpIDList = SHCloneSpecialIDList(NULL, csidl, FALSE);
        if (sei.lpIDList)
        {
            ShellExecuteExW(&sei);
            ILFree((LPITEMIDLIST)sei.lpIDList);
        }
    }

    LRESULT HandleHotKey(DWORD id)
    {
        switch (id)
        {
        case IDHK_RUN:
            HideStartMenu();
            DisplayRunFileDlg();
            break;
        case IDHK_HELP:
            ExecResourceCmd(IDS_HELP_COMMAND);
            break;
        case IDHK_EXPLORE:
            ShowFolder(CSIDL_DRIVES, TRUE);
            break;
        case IDHK_FIND:
            SHFindFiles(NULL, NULL);
            break;
        case IDHK_FIND_COMPUTER:
            SHFindComputer(NULL, NULL);
            break;
        case IDHK_SYS_PROPERTIES:
            ShellExecuteW(m_hWnd, NULL, L"ms-settings:about", NULL, NULL, SW_NORMAL);
            break;
        case IDHK_SETTINGS:
        {
            HWND hwndButton = m_TrayNotify ? FindWindowExW(m_TrayNotify, NULL, L"TrayQuickSettingsButton", NULL) : NULL;
            RECT rc;

            if (!IsThemeActive() && hwndButton && ::GetWindowRect(hwndButton, &rc))
                TrayQuickSettings_Toggle(hwndButton, &rc);
            else
                ShellExecuteW(m_hWnd, NULL, L"ms-settings:", NULL, NULL, SW_NORMAL);
            break;
        }
        case IDHK_ACCESSIBILITY:
            ShellExecuteW(m_hWnd, NULL, L"ms-settings:easeofaccess", NULL, NULL, SW_NORMAL);
            break;
        case IDHK_QUICK_SETTINGS:
        {
            HWND hwndButton = m_TrayNotify ? FindWindowExW(m_TrayNotify, NULL, L"TrayQuickSettingsButton", NULL) : NULL;
            RECT rc;

            if (hwndButton && ::GetWindowRect(hwndButton, &rc))
                TrayQuickSettings_Toggle(hwndButton, &rc);
            break;
        }
        case IDHK_NEXT_TASK:
            break;
        case IDHK_PREV_TASK:
            break;
        case IDHK_MINIMIZE_ALL:
            MinimizeAll();
            break;
        case IDHK_RESTORE_ALL:
            RestoreAll();
            break;
        case IDHK_DESKTOP:
            ToggleDesktop();
            break;
        case IDHK_PAGER:
            break;
        case IDHK_SCREENSHOT:
            TrayScreenshot_Capture();
            break;
        }

        return 0;
    }

    static DWORD CALLBACK EjectThreadProc(LPVOID arg)
    {
        CM_Request_Eject_PC();
        return 0;
    }

    LRESULT HandleCommand(UINT uCommand)
    {
        switch (uCommand)
        {
            case TRAYCMD_STARTMENU:
                SetForegroundWindow(m_hWnd);
#if 0 // FIXME: This won't work
                m_StartButton.SendMessage(BM_SETSTATE, TRUE, 0);
                m_StartButton.SendMessage(BM_SETSTATE, FALSE, 0);
#else
                m_StartButton.SendMessage(BM_CLICK, 0, 0);
#endif
                break;
            case TRAYCMD_RUN_DIALOG:
                HideStartMenu();
                DisplayRunFileDlg();
                break;
            case TRAYCMD_LOGOFF_DIALOG:
                SaveState();
                LogoffWindowsDialog(m_hWnd); // FIXME: Maybe handle it in a similar way as DoExitWindows?
                break;
            case TRAYCMD_CASCADE:
                CascadeWindows(NULL, MDITILE_SKIPDISABLED, NULL, 0, NULL);
                break;
            case TRAYCMD_TILE_H:
                TileWindows(NULL, MDITILE_HORIZONTAL, NULL, 0, NULL);
                break;
            case TRAYCMD_TILE_V:
                TileWindows(NULL, MDITILE_VERTICAL, NULL, 0, NULL);
                break;
            case TRAYCMD_TOGGLE_DESKTOP:
                ToggleDesktop();
                break;
            case TRAYCMD_DATE_AND_TIME:
                ShellExecuteW(m_hWnd, NULL, L"ms-settings:dateandtime", NULL, NULL, SW_NORMAL);
                break;
            case TRAYCMD_EJECT:
                SHCreateThread(EjectThreadProc, NULL, CTF_INSIST, NULL);
                break;
            case TRAYCMD_TASKBAR_PROPERTIES:
                ShellExecuteW(m_hWnd, NULL, L"ms-settings:taskbar", NULL, NULL, SW_NORMAL);
                break;
            case TRAYCMD_MINIMIZE_ALL:
                MinimizeAll();
                break;
            case TRAYCMD_RESTORE_ALL:
                RestoreAll();
                break;
            case TRAYCMD_SHOW_DESKTOP:
                ShowDesktop();
                break;
            case TRAYCMD_SHOW_TASK_MGR:
                OpenTaskManager(m_hWnd);
                break;
            case TRAYCMD_CUSTOMIZE_TASKBAR:
                break;
            case TRAYCMD_HELP_AND_SUPPORT:
                ExecResourceCmd(IDS_HELP_COMMAND);
                break;
            case TRAYCMD_CONTROL_PANEL:
                if (!SHRestricted(REST_NOSETFOLDERS))
                    ShellExecuteW(NULL, NULL, L"control.exe", NULL, NULL, SW_SHOWNORMAL);
                break;
            case IDM_SETTINGSAPP:
                if (!SHRestricted(REST_NOCONTROLPANEL))
                    ShellExecuteW(NULL, NULL, L"ms-settings:", NULL, NULL, SW_SHOWNORMAL);
                break;
            case TRAYCMD_SHUTDOWN_DIALOG:
                DoExitWindows();
                break;
            case TRAYCMD_PRINTERS_AND_FAXES:
                if (!SHRestricted(REST_NOSETFOLDERS))
                    ShowFolder(CSIDL_PRINTERS, FALSE);
                break;
            case TRAYCMD_LOCK_DESKTOP:
                // TODO:
                break;
            case TRAYCMD_SWITCH_USER_DIALOG:
                UpdateWindow();
                Sleep(100);
                //DisconnectWindowsDialog(m_DesktopWnd); // FIXME: shell32
                break;
            case TRAYCMD_RELOAD_STARTMENUCFG:
                C_ASSERT(TRAYCMD_RELOAD_STARTMENUCFG == FCIDM_SHBROWSER_REFRESH);
                C_ASSERT(TRAYCMD_RELOAD_STARTMENUCFG != FCIDM_CABINET_REFRESH);
                C_ASSERT(TRAYCMD_RELOAD_STARTMENUCFG != TRAYCMD_REFRESH_MENU);
                RefreshStartMenuSettings();
                break;
            case IDM_SEARCH:
            case TRAYCMD_SEARCH_FILES:
                C_ASSERT(TRAYCMD_SEARCH_FILES == FCIDM_SHBROWSER_FINDFILES);
                SHFindFiles(NULL, NULL);
                break;
            case TRAYCMD_SEARCH_COMPUTERS:
                C_ASSERT(TRAYCMD_SEARCH_COMPUTERS == FCIDM_SHBROWSER_FINDCOMPUTER);
                SHFindComputer(NULL, NULL);
                break;
            //case TRAYCMD_REFRESH_MENU: Does nothing on WinXP+
            //    break;
            default:
                break;
        }

        return FALSE;
    }


    UINT TrackMenu(
        IN HMENU hMenu,
        IN POINT *ppt OPTIONAL,
        IN HWND hwndExclude OPTIONAL,
        IN BOOL TrackUp,
        IN BOOL IsContextMenu)
    {
        TPMPARAMS tmp, *ptmp = NULL;
        POINT pt;
        UINT cmdId;
        UINT fuFlags;

        if (hwndExclude != NULL)
        {
            /* Get the client rectangle and map it to screen coordinates */
            if (::GetClientRect(hwndExclude,
                &tmp.rcExclude) &&
                ::MapWindowPoints(hwndExclude,
                NULL,
                (LPPOINT) &tmp.rcExclude,
                2) != 0)
            {
                ptmp = &tmp;
            }
        }

        if (ppt == NULL)
        {
            if (ptmp == NULL &&
                GetClientRect(&tmp.rcExclude) &&
                MapWindowPoints(
                NULL,
                (LPPOINT) &tmp.rcExclude,
                2) != 0)
            {
                ptmp = &tmp;
            }

            if (ptmp != NULL)
            {
                /* NOTE: TrackPopupMenuEx will eventually align the track position
                         for us, no need to take care of it here as long as the
                         coordinates are somewhere within the exclusion rectangle */
                pt.x = ptmp->rcExclude.left;
                pt.y = ptmp->rcExclude.top;
            }
            else
                pt.x = pt.y = 0;
        }
        else
            pt = *ppt;

        tmp.cbSize = sizeof(tmp);

        fuFlags = TPM_RETURNCMD | TPM_VERTICAL;
        fuFlags |= (TrackUp ? TPM_BOTTOMALIGN : TPM_TOPALIGN);
        if (IsContextMenu)
            fuFlags |= TPM_RIGHTBUTTON;
        else
            fuFlags |= (TrackUp ? TPM_VERNEGANIMATION : TPM_VERPOSANIMATION);

        cmdId = TrackPopupMenuEx(hMenu,
                                 fuFlags,
                                 pt.x,
                                 pt.y,
                                 m_hWnd,
                                 ptmp);

        return cmdId;
    }

    HRESULT TrackCtxMenu(
        IN IContextMenu * contextMenu,
        IN POINT *ppt OPTIONAL,
        IN HWND hwndExclude OPTIONAL,
        IN BOOL TrackUp,
        IN PVOID Context OPTIONAL)
    {
        POINT pt;
        TPMPARAMS params;
        RECT rc;
        HRESULT hr;
        UINT uCommand;
        HMENU popup = CreatePopupMenu();

        if (popup == NULL)
            return E_FAIL;

        if (ppt)
        {
            pt = *ppt;
        }
        else
        {
            ::GetWindowRect(m_hWnd, &rc);
            pt.x = rc.left;
            pt.y = rc.top;
        }

        TRACE("Before Query\n");
        hr = contextMenu->QueryContextMenu(popup, 0, 0, UINT_MAX, CMF_NORMAL);
        if (FAILED_UNEXPECTEDLY(hr))
        {
            TRACE("Query failed\n");
            DestroyMenu(popup);
            return hr;
        }

        TRACE("Before Tracking\n");
        ::SetForegroundWindow(m_hWnd);
        if (hwndExclude)
        {
            ::GetWindowRect(hwndExclude, &rc);
            ZeroMemory(&params, sizeof(params));
            params.cbSize = sizeof(params);
            params.rcExclude = rc;
            uCommand = LntTrackButtonMenu(popup, TPM_RETURNCMD, pt.x, pt.y, m_hWnd, &params, NULL);
        }
        else
        {
            uCommand = LntTrackButtonMenu(popup, TPM_RETURNCMD, pt.x, pt.y, m_hWnd, NULL, NULL);
        }
        ::PostMessage(m_hWnd, WM_NULL, 0, 0);

        if (uCommand != 0)
        {
            TRACE("Before InvokeCommand\n");
            CMINVOKECOMMANDINFO cmi = { 0 };
            cmi.cbSize = sizeof(cmi);
            cmi.lpVerb = MAKEINTRESOURCEA(uCommand);
            cmi.hwnd = m_hWnd;
            hr = contextMenu->InvokeCommand(&cmi);
        }
        else
        {
            TRACE("TrackPopupMenu failed. Code=%d, LastError=%d\n", uCommand, GetLastError());
            hr = S_FALSE;
        }

        DestroyMenu(popup);
        return hr;
    }





    /**********************************************************
     *    ##### moving and sizing handling #####
     */

    void UpdateFonts()
    {
        /* There is nothing to do if themes are enabled */
        if (m_Theme)
            return;

        if (m_StartButton.m_hWnd)
            m_StartButton.UpdateFont();

        NONCLIENTMETRICS ncm = {sizeof(ncm)};
        if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, FALSE))
        {
            ERR("SPI_GETNONCLIENTMETRICS failed\n");
            return;
        }

        if (m_Font != NULL)
            DeleteObject(m_Font);

        ncm.lfCaptionFont.lfWeight = FW_NORMAL;
        m_Font = CreateFontIndirect(&ncm.lfCaptionFont);
        if (!m_Font)
        {
            ERR("CreateFontIndirect failed\n");
            return;
        }

        if (m_Rebar)
            SendMessage(m_Rebar, WM_SETFONT, (WPARAM) m_Font, TRUE);
        if (m_TaskSwitch)
            SendMessage(m_TaskSwitch, WM_SETFONT, (WPARAM) m_Font, TRUE);
        if (m_TrayNotify)
            SendMessage(m_TrayNotify, WM_SETFONT, (WPARAM) m_Font, TRUE);
    }

    HMONITOR GetScreenRectFromRect(
        IN OUT RECT *pRect,
        IN DWORD dwFlags)
    {
        MONITORINFO mi;
        HMONITOR hMon;

        mi.cbSize = sizeof(mi);
        hMon = MonitorFromRect(pRect, dwFlags);
        if (hMon != NULL &&
            GetMonitorInfo(hMon, &mi))
        {
            *pRect = mi.rcMonitor;
        }
        else
        {
            pRect->left = 0;
            pRect->top = 0;
            pRect->right = GetSystemMetrics(SM_CXSCREEN);
            pRect->bottom = GetSystemMetrics(SM_CYSCREEN);

            hMon = NULL;
        }

        return hMon;
    }

    HMONITOR GetMonitorFromRect(
        IN const RECT *pRect)
    {
        HMONITOR hMon;

        /* In case the monitor sizes or saved sizes differ a bit (probably
           not a lot, only so the tray window overlaps into another monitor
           now), minimize the risk that we determine a wrong monitor by
           using the center point of the tray window if we can't determine
           it using the rectangle. */
        hMon = MonitorFromRect(pRect, MONITOR_DEFAULTTONULL);
        if (hMon == NULL)
        {
            POINT pt;

            pt.x = pRect->left + ((pRect->right - pRect->left) / 2);
            pt.y = pRect->top + ((pRect->bottom - pRect->top) / 2);

            /* be less error-prone, find the nearest monitor */
            hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        }

        return hMon;
    }

    HMONITOR GetScreenRect(
        IN HMONITOR hMonitor,
        IN OUT RECT *pRect)
    {
        HMONITOR hMon = NULL;

        if (hMonitor != NULL)
        {
            MONITORINFO mi;

            mi.cbSize = sizeof(mi);
            if (!GetMonitorInfo(hMonitor, &mi))
            {
                /* Hm, the monitor is gone? Try to find a monitor where it
                   could be located now */
                hMon = GetMonitorFromRect(pRect);
                if (hMon == NULL ||
                    !GetMonitorInfo(hMon, &mi))
                {
                    hMon = NULL;
                    goto GetPrimaryRect;
                }
            }

            *pRect = mi.rcMonitor;
        }
        else
        {
GetPrimaryRect:
            pRect->left = 0;
            pRect->top = 0;
            pRect->right = GetSystemMetrics(SM_CXSCREEN);
            pRect->bottom = GetSystemMetrics(SM_CYSCREEN);
        }

        return hMon;
    }

    VOID AdjustSizerRect(RECT *rc, DWORD pos)
    {
        int iSizerPart[4] = {TBP_SIZINGBARLEFT, TBP_SIZINGBARTOP, TBP_SIZINGBARRIGHT, TBP_SIZINGBARBOTTOM};
        SIZE size;

        if (pos > ABE_BOTTOM)
            pos = ABE_BOTTOM;

        HRESULT hr = GetThemePartSize(m_Theme, NULL, iSizerPart[pos], 0, NULL, TS_TRUE, &size);
        if (FAILED_UNEXPECTEDLY(hr))
            return;

        switch (pos)
        {
            case ABE_TOP:
                rc->bottom -= size.cy;
                break;
            case ABE_BOTTOM:
                rc->top += size.cy;
                break;
            case ABE_LEFT:
                rc->right -= size.cx;
                break;
            case ABE_RIGHT:
                rc->left += size.cx;
                break;
        }
    }

    VOID MakeTrayRectWithSize(IN DWORD Position,
                              IN const SIZE *pTraySize,
                              IN OUT RECT *pRect)
    {
        switch (Position)
        {
        case ABE_LEFT:
            pRect->right = pRect->left + pTraySize->cx;
            break;

        case ABE_TOP:
            pRect->bottom = pRect->top + pTraySize->cy;
            break;

        case ABE_RIGHT:
            pRect->left = pRect->right - pTraySize->cx;
            break;

        case ABE_BOTTOM:
        default:
            pRect->top = pRect->bottom - pTraySize->cy;
            break;
        }
    }

    VOID GetTrayRectFromScreenRect(IN DWORD Position,
                                   IN const RECT *pScreen,
                                   IN const SIZE *pTraySize OPTIONAL,
                                   OUT RECT *pRect)
    {
        if (pTraySize == NULL)
            pTraySize = &m_TraySize;

        *pRect = *pScreen;
        if (m_Dock && Position == ABE_BOTTOM)
        {
            INT Width = min(DockContentWidth(), (INT)(pScreen->right - pScreen->left));

            if (m_DockSolid && !m_DockBare)
            {
                pRect->top = pRect->bottom - DockBand();
                return;
            }
            pRect->left = pScreen->left + DockLeft(pScreen->right - pScreen->left, Width, DockGap());
            pRect->right = pRect->left + Width;
            pRect->bottom = pScreen->bottom - (DockBand() - DockScale(m_DockHeight)) / 2;
            pRect->top = pRect->bottom - DockScale(m_DockHeight);
            return;
        }

        if(!m_Theme)
        {
            /* Move the border outside of the screen */
            InflateRect(pRect,
                        GetSystemMetrics(SM_CXEDGE),
                        GetSystemMetrics(SM_CYEDGE));
        }

        MakeTrayRectWithSize(Position, pTraySize, pRect);
    }

    BOOL IsPosHorizontal()
    {
        return m_Position == ABE_TOP || m_Position == ABE_BOTTOM;
    }

    HMONITOR CalculateValidSize(
        IN DWORD Position,
        IN OUT RECT *pRect)
    {
        RECT rcScreen;
        //BOOL Horizontal;
        HMONITOR hMon;
        SIZE szMax, szWnd;

        //Horizontal = IsPosHorizontal();

        szWnd.cx = pRect->right - pRect->left;
        szWnd.cy = pRect->bottom - pRect->top;

        rcScreen = *pRect;
        hMon = GetScreenRectFromRect(
            &rcScreen,
            MONITOR_DEFAULTTONEAREST);

        /* Calculate the maximum size of the tray window and limit the window
           size to half of the screen's size. */
        szMax.cx = (rcScreen.right - rcScreen.left) / 2;
        szMax.cy = (rcScreen.bottom - rcScreen.top) / 2;
        if (szWnd.cx > szMax.cx)
            szWnd.cx = szMax.cx;
        if (szWnd.cy > szMax.cy)
            szWnd.cy = szMax.cy;

        /* FIXME - calculate */

        GetTrayRectFromScreenRect(Position,
                                  &rcScreen,
                                  &szWnd,
                                  pRect);

        return hMon;
    }

#if 0
    VOID
        GetMinimumWindowSize(
        OUT RECT *pRect)
    {
        RECT rcMin = {0};

        AdjustWindowRectEx(&rcMin,
                           GetWindowLong(m_hWnd,
                           GWL_STYLE),
                           FALSE,
                           GetWindowLong(m_hWnd,
                           GWL_EXSTYLE));

        *pRect = rcMin;
    }
#endif


    DWORD GetDraggingRectFromPt(
        IN POINT pt,
        OUT RECT *pRect,
        OUT HMONITOR *phMonitor)
    {
        HMONITOR hMon, hMonNew;
        DWORD PosH, PosV, Pos;
        SIZE DeltaPt, ScreenOffset;
        RECT rcScreen;

        rcScreen.left = 0;
        rcScreen.top = 0;

        /* Determine the screen rectangle */
        hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONULL);
        if (hMon != NULL)
        {
            MONITORINFO mi;

            mi.cbSize = sizeof(mi);
            if (!GetMonitorInfo(hMon, &mi))
            {
                hMon = NULL;
                goto GetPrimaryScreenRect;
            }

            /* make left top corner of the screen zero based to
               make calculations easier */
            pt.x -= mi.rcMonitor.left;
            pt.y -= mi.rcMonitor.top;

            ScreenOffset.cx = mi.rcMonitor.left;
            ScreenOffset.cy = mi.rcMonitor.top;
            rcScreen.right = mi.rcMonitor.right - mi.rcMonitor.left;
            rcScreen.bottom = mi.rcMonitor.bottom - mi.rcMonitor.top;
        }
        else
        {
GetPrimaryScreenRect:
            ScreenOffset.cx = 0;
            ScreenOffset.cy = 0;
            rcScreen.right = GetSystemMetrics(SM_CXSCREEN);
            rcScreen.bottom = GetSystemMetrics(SM_CYSCREEN);
        }

        /* Calculate the nearest screen border */
        if (pt.x < rcScreen.right / 2)
        {
            DeltaPt.cx = pt.x;
            PosH = ABE_LEFT;
        }
        else
        {
            DeltaPt.cx = rcScreen.right - pt.x;
            PosH = ABE_RIGHT;
        }

        if (pt.y < rcScreen.bottom / 2)
        {
            DeltaPt.cy = pt.y;
            PosV = ABE_TOP;
        }
        else
        {
            DeltaPt.cy = rcScreen.bottom - pt.y;
            PosV = ABE_BOTTOM;
        }

        Pos = (DeltaPt.cx * rcScreen.bottom < DeltaPt.cy * rcScreen.right) ? PosH : PosV;

        /* Fix the screen origin to be relative to the primary monitor again */
        OffsetRect(&rcScreen,
                   ScreenOffset.cx,
                   ScreenOffset.cy);

        RECT rcPos = m_TrayRects[Pos];

        hMonNew = GetMonitorFromRect(&rcPos);
        if (hMon != hMonNew)
        {
            SIZE szTray;

            /* Recalculate the rectangle, we're dragging to another monitor.
               We don't need to recalculate the rect on single monitor systems. */
            szTray.cx = rcPos.right - rcPos.left;
            szTray.cy = rcPos.bottom - rcPos.top;

            GetTrayRectFromScreenRect(Pos, &rcScreen, &szTray, pRect);
            hMon = hMonNew;
        }
        else
        {
            /* The user is dragging the tray window on the same monitor. We don't need
               to recalculate the rectangle */
            *pRect = rcPos;
        }

        *phMonitor = hMon;

        return Pos;
    }

    DWORD GetDraggingRectFromRect(
        IN OUT RECT *pRect,
        OUT HMONITOR *phMonitor)
    {
        POINT pt;

        /* Calculate the center of the rectangle. We call
           GetDraggingRectFromPt to calculate a valid
           dragging rectangle */
        pt.x = pRect->left + ((pRect->right - pRect->left) / 2);
        pt.y = pRect->top + ((pRect->bottom - pRect->top) / 2);

        return GetDraggingRectFromPt(
            pt,
            pRect,
            phMonitor);
    }

    VOID ChangingWinPos(IN OUT LPWINDOWPOS pwp)
    {
        RECT rcTray;

        if (IsDragging)
        {
            rcTray.left = pwp->x;
            rcTray.top = pwp->y;
            rcTray.right = rcTray.left + pwp->cx;
            rcTray.bottom = rcTray.top + pwp->cy;

            if (!EqualRect(&rcTray,
                &m_TrayRects[m_DraggingPosition]))
            {
                /* Recalculate the rectangle, the user dragged the tray
                   window to another monitor or the window was somehow else
                   moved or resized */
                m_DraggingPosition = GetDraggingRectFromRect(
                    &rcTray,
                    &m_DraggingMonitor);
                //m_TrayRects[DraggingPosition] = rcTray;
            }

            //Monitor = CalculateValidSize(DraggingPosition,
            //                             &rcTray);

            m_Monitor = m_DraggingMonitor;
            m_Position = m_DraggingPosition;
            g_TaskbarSettings.sr.Position = m_Position;
            g_TaskbarSettings.Save();
            IsDragging = FALSE;

            m_TrayRects[m_Position] = rcTray;
            goto ChangePos;
        }
        else if (GetWindowRect(&rcTray))
        {
            if (InSizeMove)
            {
                if (!(pwp->flags & SWP_NOMOVE))
                {
                    rcTray.left = pwp->x;
                    rcTray.top = pwp->y;
                }

                if (!(pwp->flags & SWP_NOSIZE))
                {
                    rcTray.right = rcTray.left + pwp->cx;
                    rcTray.bottom = rcTray.top + pwp->cy;
                }

                m_Position = GetDraggingRectFromRect(&rcTray, &m_Monitor);

                if (!(pwp->flags & (SWP_NOMOVE | SWP_NOSIZE)))
                {
                    SIZE szWnd;

                    szWnd.cx = pwp->cx;
                    szWnd.cy = pwp->cy;

                    MakeTrayRectWithSize(m_Position, &szWnd, &rcTray);
                }

                m_TrayRects[m_Position] = rcTray;
            }
            else if (m_Position != (DWORD)-1)
            {
                /* If the user isn't resizing the tray window we need to make sure the
                   new size or position is valid. this is to prevent changes to the window
                   without user interaction. */
                rcTray = m_TrayRects[m_Position];

                if (IsAutoHideState())
                {
                    rcTray.left += m_AutoHideOffset.cx;
                    rcTray.right += m_AutoHideOffset.cx;
                    rcTray.top += m_AutoHideOffset.cy;
                    rcTray.bottom += m_AutoHideOffset.cy;
                }
            }

ChangePos:
            m_TraySize.cx = rcTray.right - rcTray.left;
            m_TraySize.cy = rcTray.bottom - rcTray.top;

            pwp->flags &= ~(SWP_NOMOVE | SWP_NOSIZE);
            pwp->x = rcTray.left;
            pwp->y = rcTray.top;
            pwp->cx = m_TraySize.cx;
            pwp->cy = m_TraySize.cy;
        }
    }

    VOID ApplyClipping(IN BOOL Clip)
    {
        RECT rcClip, rcWindow;
        HRGN hClipRgn;

        if (GetWindowRect(&rcWindow))
        {
            /* Disable clipping on systems with only one monitor */
            if (GetSystemMetrics(SM_CMONITORS) <= 1)
                Clip = FALSE;
            if (m_Dock && (!m_DockSolid || m_DockBare) && m_Position == ABE_BOTTOM)
            {
                INT Width = rcWindow.right - rcWindow.left, Height = rcWindow.bottom - rcWindow.top;
                INT Radius = DockRadius(Height);

                ShellPlasmaShadowImageAlpha(m_hWnd, m_PlasmaStyle, L"widgets/panel-background", Width, Height,
                                            GetDpiForWindow(m_hWnd), LNT_FRAME_BORDER_ALL, DockCapsuleAlpha());
                if (ShellPlasmaComposited() && Radius <= (INT)DWM_CORNER_RADIUS_MAX)
                {
                    SetPropW(m_hWnd, DWM_PROP_CORNER_RADIUS, (HANDLE)(ULONG_PTR)Radius);
                    SetWindowRgn(NULL, TRUE);
                    return;
                }
                RemovePropW(m_hWnd, DWM_PROP_CORNER_RADIUS);
                SetWindowRgn(CreateRoundRectRgn(0, 0, Width + 1, Height + 1, 2 * Radius, 2 * Radius), TRUE);
                return;
            }
            RemovePropW(m_hWnd, DWM_PROP_CORNER_RADIUS);
            ShellPlasmaShadowImage(m_hWnd, NULL, L"widgets/panel-background", 0, 0, 0, 0);

            if (Clip)
            {
                rcClip = rcWindow;

                GetScreenRect(m_Monitor, &rcClip);

                if (!IntersectRect(&rcClip, &rcClip, &rcWindow))
                {
                    rcClip = rcWindow;
                }

                OffsetRect(&rcClip,
                           -rcWindow.left,
                           -rcWindow.top);

                hClipRgn = CreateRectRgnIndirect(&rcClip);
            }
            else
                hClipRgn = NULL;

            /* Set the clipping region or make sure the window isn't clipped
               by disabling it explicitly. */
            SetWindowRgn(hClipRgn, TRUE);
        }
    }

    VOID ResizeWorkArea()
    {
#if !WIN7_DEBUG_MODE
        RECT rcTray, rcWorkArea;

        if (m_DockSolidApplying)
            return;

        /* If monitor has changed then fix the previous monitors work area */
        if (m_PreviousMonitor != m_Monitor)
        {
            GetScreenRect(m_PreviousMonitor, &rcWorkArea);
            /* The monitor gets a taskbar of its own that takes over the room */
            if (MultiMonitorTaskbarsEnabled())
                PostMessage(TWM_UPDATESECONDARYTRAYS, 0, 0);
            else if (!HasSecondaryTrayOn(&rcWorkArea))
                SetMonitorWorkArea(m_PreviousMonitor, &rcWorkArea);
        }

        rcTray = m_TrayRects[m_Position];

        GetScreenRect(m_Monitor, &rcWorkArea);
        m_PreviousMonitor = m_Monitor;

        /* If AutoHide is false then change the workarea to exclude
           the area that the taskbar covers. */
        if (!IsAutoHideState())
        {
            switch (m_Position)
            {
            case ABE_TOP:
                rcWorkArea.top = rcTray.bottom;
                break;
            case ABE_LEFT:
                rcWorkArea.left = rcTray.right;
                break;
            case ABE_RIGHT:
                rcWorkArea.right = rcTray.left;
                break;
            case ABE_BOTTOM:
                rcWorkArea.bottom = m_Dock ? rcWorkArea.bottom - DockBandTarget() : rcTray.top;
                break;
            }
        }

        /*
         * Resize the current monitor work area. Win32k will also send
         * a WM_SIZE message to automatically resize the desktop.
         */
        SetMonitorWorkArea(m_Monitor, &rcWorkArea);
        if (m_SecondaryTrayCount != 0 && !m_SecondaryTrays[0]->Matches(m_Position, GetSecondaryTrayThickness()))
            PostMessage(TWM_UPDATESECONDARYTRAYS, 0, 0);
#endif
    }

    /* The window's own thread places it, after the moves of its display that it has not seen yet */
    static BOOL CALLBACK RefitZoomedProc(HWND hwnd, LPARAM lParam)
    {
        DWORD Style = (DWORD)::GetWindowLongPtrW(hwnd, GWL_STYLE);

        if (::IsWindowVisible(hwnd) && ::IsZoomed(hwnd) && !::IsIconic(hwnd) &&
            (Style & (WS_CAPTION | WS_MAXIMIZEBOX)) == (WS_CAPTION | WS_MAXIMIZEBOX))
            NtUserCallHwnd(hwnd, ROS_REFIT_MAXIMIZED);
        return TRUE;
    }

    VOID SetMonitorWorkArea(HMONITOR hMonitor, LPCRECT prcWorkArea)
    {
        MONITORINFO mi = { sizeof(mi) };
        BOOL bKnown = hMonitor && GetMonitorInfoW(hMonitor, &mi);

        if (bKnown && EqualRect(&mi.rcWork, prcWorkArea))
            return;

        if (bKnown && SystemParametersInfoW(SPI_SETWORKAREA, 1, (PVOID)prcWorkArea, 0))
            EnumWindows(RefitZoomedProc, 0);
        SystemParametersInfoW(SPI_SETWORKAREA,
                              1,
                              (PVOID)prcWorkArea,
                              SPIF_SENDCHANGE);
    }

    VOID CheckTrayWndPosition()
    {
        /* Force the rebar bands to resize */
        IUnknown_Exec(m_TrayBandSite,
                      IID_IDeskBand,
                      DBID_BANDINFOCHANGED,
                      0,
                      NULL,
                      NULL);

        /* Calculate the size of the taskbar based on the rebar */
        FitToRebar(&m_TrayRects[m_Position]);

        /* Move the tray window */
        /* The handler of WM_WINDOWPOSCHANGING will override whatever size
         * and position we use here with m_TrayRects */
        m_TrayPanelDeferred = TRUE;
        SetWindowPos(NULL, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE);
        m_TrayPanelDeferred = FALSE;
        ResizeWorkArea();
        ApplyClipping(TRUE);
        RedrawWindow(NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INTERNALPAINT | RDW_INVALIDATE | RDW_ALLCHILDREN);
        AlignTrayPanel();
        PlaceDockGlass();
        TintDockGlass();
        PresentScrim();
        RetargetDockLuma();
    }

    VOID ApplyDockLuma()
    {
        if (m_Dock && m_DockGlass && !m_DockBare && m_DockLumaValid)
            ShellAdaptiveGlass(m_hWnd, m_PlasmaStyle, L"widgets/panel-background", m_DockLuma);
    }

    VOID SetDockLuma(double Progress)
    {
        Progress = min(1.0, max(0.0, Progress));
        m_DockLuma = (ULONG)((LONG)m_DockLumaFrom +
                             (LONG)floor(((LONG)m_DockLumaTo - (LONG)m_DockLumaFrom) * Progress + 0.5));
        if (Progress >= 1.0)
        {
            m_DockLuma = m_DockLumaTo;
            KillTimer(TIMER_ID_DOCKLUMA);
        }
        ApplyDockLuma();
    }

    VOID RetargetDockLuma()
    {
        RECT rcDock;
        ULONG Luma;

        if (!m_Dock || !m_DockGlass || !GetWindowRect(&rcDock) ||
            !ShellAdaptiveLuma(m_PlasmaStyle, L"widgets/panel-background", &rcDock, &Luma))
            return;
        if (m_DockLumaValid && Luma == m_DockLumaTo)
        {
            ApplyDockLuma();
            return;
        }
        if (!m_DockLumaValid || !ShellPlasmaAnimations())
        {
            KillTimer(TIMER_ID_DOCKLUMA);
            m_DockLuma = m_DockLumaFrom = m_DockLumaTo = Luma;
            m_DockLumaValid = TRUE;
            ApplyDockLuma();
            return;
        }
        m_DockLumaFrom = m_DockLuma;
        m_DockLumaTo = Luma;
        m_DockLumaStart = GetTickCount64();
        SetTimer(TIMER_ID_DOCKLUMA, 15, NULL);
    }

    LRESULT OnSetDockLuma(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        double Progress = min((double)wParam, 1000.0) / 1000.0;

        if (!m_DockLumaValid || m_DockLuma == m_DockLumaTo)
            return FALSE;
        m_DockLumaStart = GetTickCount64() - (ULONGLONG)(Progress * DOCK_LUMA_MS);
        SetDockLuma(Progress);
        return TRUE;
    }

    INT GetDefaultTrayHeight()
    {
        SIZE StartSize = m_StartButton.GetSize();

        if (!m_Theme)
        {
            return StartSize.cy + 2 * (GetSystemMetrics(SM_CYEDGE) +
                                       GetSystemMetrics(SM_CYDLGFRAME));
        }

        INT Height = StartSize.cy - GetSystemMetrics(SM_CYEDGE);
        if (!g_TaskbarSettings.bLock)
            Height += GetSystemMetrics(SM_CYSIZEFRAME);
        return Height;
    }

    LRESULT OnGetDockCell(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return m_Dock ? MAKELRESULT(DockCellSize(), m_Flat ? MulDiv(DockCellSize(), 3, 5) : MulDiv(DockCellSize(), 3, 4)) : 0;
    }

    LRESULT OnDockContentChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcScreen, rcOld, rcNew;

        if (!m_Dock || m_Position != ABE_BOTTOM || m_DockRelayout)
            return 0;
        m_DockRelayout = TRUE;
        GetWindowRect(&rcOld);
        rcScreen = m_TrayRects[m_Position];
        GetScreenRect(m_Monitor, &rcScreen);
        GetTrayRectFromScreenRect(m_Position, &rcScreen, &m_TraySize, &m_TrayRects[m_Position]);
        CheckTrayWndPosition();
        GetWindowRect(&rcNew);
        if (rcNew.right - rcNew.left == rcOld.right - rcOld.left && rcNew.bottom - rcNew.top == rcOld.bottom - rcOld.top)
            AlignControls(NULL);
        m_DockRelayout = FALSE;
        return 0;
    }

    LRESULT OnThemeRelayout(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcScreen;

        if (!ThemeLayoutPending)
            return 0;
        ThemeLayoutPending = FALSE;

        if (!m_Rebar || !m_TaskSwitch || !IsPosHorizontal())
            return 0;

        /* Reset to the same one-row height used by the original startup
           path. The task band can grow it only when the active theme has
           explicitly requested the modern row height. */
        m_TraySize.cy = GetDefaultTrayHeight();

        rcScreen = m_TrayRects[m_Position];
        GetScreenRect(m_Monitor, &rcScreen);
        for (DWORD Position = ABE_LEFT; Position <= ABE_BOTTOM; ++Position)
        {
            GetTrayRectFromScreenRect(Position, &rcScreen, &m_TraySize,
                                      &m_TrayRects[Position]);
        }

        CheckTrayWndPosition();
        g_TaskbarSettings.sr.Size.cy = m_TraySize.cy;
        g_TaskbarSettings.Save();
        return 0;
    }

    VOID RegLoadSettings()
    {
        DWORD Pos;
        RECT rcScreen;
        SIZE WndSize, EdgeSize, DlgFrameSize;
        SIZE StartBtnSize = m_StartButton.GetSize();

        EdgeSize.cx = GetSystemMetrics(SM_CXEDGE);
        EdgeSize.cy = GetSystemMetrics(SM_CYEDGE);
        DlgFrameSize.cx = GetSystemMetrics(SM_CXDLGFRAME);
        DlgFrameSize.cy = GetSystemMetrics(SM_CYDLGFRAME);

        m_Position = g_TaskbarSettings.sr.Position;
        rcScreen = g_TaskbarSettings.sr.Rect;
        GetScreenRectFromRect(&rcScreen, MONITOR_DEFAULTTONEAREST);

        if (!g_TaskbarSettings.sr.Size.cx || !g_TaskbarSettings.sr.Size.cy)
        {
            /* Use the minimum size of the taskbar, we'll use the start
               button as a minimum for now. Make sure we calculate the
               entire window size, not just the client size. However, we
               use a thinner border than a standard thick border, so that
               the start button and bands are not stuck to the screen border. */
            if(!m_Theme)
            {
                g_TaskbarSettings.sr.Size.cx = StartBtnSize.cx + (2 * (EdgeSize.cx + DlgFrameSize.cx));
                g_TaskbarSettings.sr.Size.cy = GetDefaultTrayHeight();
            }
            else
            {
                g_TaskbarSettings.sr.Size.cx = StartBtnSize.cx - EdgeSize.cx;
                g_TaskbarSettings.sr.Size.cy = GetDefaultTrayHeight();
            }
        }
        /* Determine a minimum tray window rectangle. The "client" height is
           zero here since we cannot determine an optimal minimum width when
           loaded as a vertical tray window. We just need to make sure the values
           loaded from the registry are at least. The windows explorer behaves
           the same way, it allows the user to save a zero width vertical tray
           window, but not a zero height horizontal tray window. */
        if(!m_Theme)
        {
            WndSize.cx = 2 * (EdgeSize.cx + DlgFrameSize.cx);
            WndSize.cy = StartBtnSize.cy + (2 * (EdgeSize.cy + DlgFrameSize.cy));
        }
        else
        {
            WndSize.cx = StartBtnSize.cx;
            WndSize.cy = StartBtnSize.cy - EdgeSize.cy;
        }

        if (WndSize.cx < g_TaskbarSettings.sr.Size.cx)
            WndSize.cx = g_TaskbarSettings.sr.Size.cx;
        if (WndSize.cy < g_TaskbarSettings.sr.Size.cy)
            WndSize.cy = g_TaskbarSettings.sr.Size.cy;

        /* Save the calculated size */
        m_TraySize = WndSize;

        /* Calculate all docking rectangles. We need to do this here so they're
           initialized and dragging the tray window to another position gives
           usable results */
        for (Pos = ABE_LEFT; Pos <= ABE_BOTTOM; Pos++)
        {
            GetTrayRectFromScreenRect(Pos,
                                      &rcScreen,
                                      &m_TraySize,
                                      &m_TrayRects[Pos]);
            // TRACE("m_TrayRects[%d(%d)]: %d,%d,%d,%d\n", Pos, Position, m_TrayRects[Pos].left, m_TrayRects[Pos].top, m_TrayRects[Pos].right, m_TrayRects[Pos].bottom);
        }

        /* Determine which monitor we are on. It shouldn't matter which docked
           position rectangle we use */
        m_Monitor = GetMonitorFromRect(&m_TrayRects[ABE_LEFT]);
    }

    VOID AlignControls(IN PRECT prcClient OPTIONAL)
    {
        RECT rcClient;
        SIZE TraySize, StartSize;
        POINT ptTrayNotify = { 0, 0 };
        BOOL Horizontal;
        HDWP dwp;

        m_StartButton.UpdateSize();
        if (prcClient != NULL)
        {
            rcClient = *prcClient;
        }
        else
        {
            if (!GetClientRect(&rcClient))
            {
                ERR("Could not get client rect lastErr=%d\n", GetLastError());
                return;
            }
        }

        Horizontal = IsPosHorizontal();

        /* We're about to resize/move the start button, the rebar control and
           the tray notification control */
        dwp = BeginDeferWindowPos(4);
        if (dwp == NULL)
        {
            ERR("BeginDeferWindowPos failed. lastErr=%d\n", GetLastError());
            return;
        }

        /* Limit the Start button width to the client width, if necessary */
        StartSize = m_StartButton.GetSize();
        if (StartSize.cx > rcClient.right)
            StartSize.cx = rcClient.right;

        HWND hwndTaskToolbar = ::GetWindow(m_TaskSwitch, GW_CHILD);
        if (hwndTaskToolbar)
        {
            DWORD size = SendMessageW(hwndTaskToolbar, TB_GETBUTTONSIZE, 0, 0);

            /* Themed button covers Edge area as well */
            StartSize.cy = HIWORD(size) + (m_Theme ? GetSystemMetrics(SM_CYEDGE) : 0);
        }

        if (m_StartButton.IsModernTaskbar() && Horizontal)
        {
            StartSize.cy = rcClient.bottom;
            StartSize.cx = MulDiv(StartSize.cy, 6, 5);
        }
        BOOL Dock = m_Dock && Horizontal;
        INT DockPad = DockInset(), DockCell = DockCellSize(), DockSpacing = DockScale(m_Flat ? SHELL_FLAT_BAR_GAP : 2);
        INT BarLeft = 0, BarRight = rcClient.right;
        POINT ptStart = { 0, 0 };

        if (Dock && m_DockSolid && !m_Flat)
        {
            BarLeft = DockLeft(rcClient.right, DockContentWidth(), 0);
            BarRight = min((INT)rcClient.right, BarLeft + DockContentWidth());
        }
        if (Dock)
        {
            StartSize.cx = StartSize.cy = DockCell;
            ptStart.x = m_Flat ? DockScale(SHELL_FLAT_BAR_MARGIN) : BarLeft + DockPad;
            ptStart.y = (rcClient.bottom - DockCell) / 2;
        }

        if (m_StartButton.m_hWnd != NULL)
        {
            /* Resize and reposition the button */
            dwp = m_StartButton.DeferWindowPos(dwp,
                                               NULL,
                                               ptStart.x,
                                               ptStart.y,
                                               StartSize.cx,
                                               StartSize.cy,
                                               SWP_NOZORDER | SWP_NOACTIVATE);
            if (dwp == NULL)
            {
                ERR("DeferWindowPos for start button failed. lastErr=%d\n", GetLastError());
                return;
            }
        }

        /* Determine the size that the tray notification window needs */
        if (Horizontal)
        {
            TraySize.cx = 0;
            TraySize.cy = rcClient.bottom;
        }
        else
        {
            TraySize.cx = rcClient.right;
            TraySize.cy = 0;
        }

        if (m_TraySplit)
        {
            ptTrayNotify.x = BarRight - DockPad;
            ptTrayNotify.y = rcClient.bottom;
        }
        else if (m_TrayNotify != NULL &&
                 SendMessage(m_TrayNotify,
                             TNWM_GETMINIMUMSIZE,
                             (WPARAM)Horizontal,
                             (LPARAM)&TraySize))
        {
            /* Move the tray notification window to the desired location */
            if (Horizontal)
                ptTrayNotify.x = BarRight - TraySize.cx - (Dock && !m_Flat ? DockPad : 0);
            else
                ptTrayNotify.y = rcClient.bottom - TraySize.cy;

            dwp = ::DeferWindowPos(dwp,
                                   m_TrayNotify,
                                   NULL,
                                   ptTrayNotify.x,
                                   ptTrayNotify.y,
                                   TraySize.cx,
                                   TraySize.cy,
                                   SWP_NOZORDER | SWP_NOACTIVATE);
            if (dwp == NULL)
            {
                ERR("DeferWindowPos for notification area failed. lastErr=%d\n", GetLastError());
                return;
            }
        }

        /* Resize/Move the rebar control */
        if (m_Rebar != NULL)
        {
            POINT ptRebar = { 0, 0 };
            SIZE szRebar;

            SetWindowStyle(m_Rebar, CCS_VERT, Horizontal ? 0 : CCS_VERT);

            if (Dock)
            {
                ptRebar.x = ptStart.x + StartSize.cx + DockSpacing;
                ptRebar.y = (rcClient.bottom - DockCell) / 2;
                szRebar.cx = m_TraySplit ? (m_TaskSwitch ? (INT)::SendMessageW(m_TaskSwitch, TSWM_GETIDEALWIDTH, 0, 0) : 0) +
                                           DockBandChrome()
                                         : ptTrayNotify.x - ptRebar.x;
                szRebar.cy = DockCell;
            }
            else if (Horizontal)
            {
                ptRebar.x = StartSize.cx + GetSystemMetrics(SM_CXSIZEFRAME);
                szRebar.cx = ptTrayNotify.x - ptRebar.x;
                szRebar.cy = rcClient.bottom;
            }
            else
            {
                ptRebar.y = StartSize.cy + GetSystemMetrics(SM_CYSIZEFRAME);
                szRebar.cx = rcClient.right;
                szRebar.cy = ptTrayNotify.y - ptRebar.y;
            }

            dwp = ::DeferWindowPos(dwp,
                                   m_Rebar,
                                   NULL,
                                   ptRebar.x,
                                   ptRebar.y,
                                   szRebar.cx,
                                   szRebar.cy,
                                   SWP_NOZORDER | SWP_NOACTIVATE);
        }

        if (dwp != NULL)
            EndDeferWindowPos(dwp);

        if (m_TraySplit && !m_TrayPanelDeferred)
            AlignTrayPanel();

        if (m_TaskSwitch != NULL)
        {
            /* Update the task switch window configuration */
            SendMessage(m_TaskSwitch, TSWM_UPDATETASKBARPOS, 0, 0);
        }
    }

    INT TrayPanelTop(INT Band)
    {
        INT Box = DockScale(48);

        /* The fixed distance from the bottom is for a bar of the default height; in a lower one the box is centred */
        return !m_DockAnimating && !m_DockCustom && m_DockHeight >= LNT_PANEL_HEIGHT_DEFAULT && Band == DockBandTarget() ?
               Band - DockScale(m_DockSolid ? 6 : 14) - Box : (Band - Box) / 2;
    }

    /* The panel keeps the floating band's height while the band moves, so that a step only has to move it */
    INT TrayPanelHeight()
    {
        return m_DockAnimating ? DockScale(m_DockHeight) + 2 * DockGap() : DockBand();
    }

    VOID MoveTrayPanel()
    {
        RECT rcScreen = m_TrayRects[m_Position], rcPanel;
        INT Band = DockBand();

        if (!m_TraySplit || !m_TrayPanel.m_hWnd || !m_TrayPanel.GetWindowRect(&rcPanel))
            return;
        ATLASSERT(m_DockAnimating);
        if (rcPanel.bottom - rcPanel.top != TrayPanelHeight())
        {
            AlignTrayPanel();
            return;
        }
        GetScreenRect(m_Monitor, &rcScreen);
        m_TrayPanel.SetWindowPos(NULL, m_TrayLeft ? rcScreen.left : rcScreen.right - (rcPanel.right - rcPanel.left),
                                 rcScreen.bottom - Band + TrayPanelTop(Band) - TrayPanelTop(TrayPanelHeight()), 0, 0,
                                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    VOID AlignTrayPanel()
    {
        HWND hwndDesk = m_pShowDesktopButton ? m_pShowDesktopButton->m_hWnd : NULL;
        INT Band = TrayPanelHeight(), Box = DockScale(48), PadX = DockScale(8);
        INT PadY = DockScale(6), Right = DockScale(12), Peek = g_TaskbarSettings.bShowDesktopButton ? DockScale(12) : 0;
        INT Top, Width, Edge = m_TrayLeft ? Right : 0;
        SIZE Content = { 0, Box - 2 * PadY };
        RECT rcScreen = m_TrayRects[m_Position], rcBox, rcPeek;
        HRGN hRgn, hPeek;

        if (!m_TraySplit || !m_TrayPanel.m_hWnd || !m_TrayNotify)
            return;
        ATLASSERT(::GetParent(m_TrayNotify) == m_TrayPanel.m_hWnd);
        GetScreenRect(m_Monitor, &rcScreen);
        if (!::SendMessageW(m_TrayNotify, TNWM_GETMINIMUMSIZE, TRUE, (LPARAM)&Content))
            return;
        Width = PadX + Content.cx + PadX + Right;
        Top = TrayPanelTop(Band);
        ATLASSERT(Top >= 0 && Peek <= Right);
        ::SetWindowPos(m_TrayNotify, NULL, Edge + PadX, Top + PadY, Content.cx, Content.cy, SWP_NOZORDER | SWP_NOACTIVATE);
        if (hwndDesk && ::GetParent(hwndDesk) == m_TrayPanel.m_hWnd)
            ::SetWindowPos(hwndDesk, NULL, m_TrayLeft ? 0 : Width - Peek, 0, Peek, Band, SWP_NOZORDER | SWP_NOACTIVATE);
        SetRect(&rcBox, Edge, Top, Edge + Width - Right, Top + Box);
        SetRect(&rcPeek, m_TrayLeft ? 0 : Width - Peek, 0, m_TrayLeft ? Peek : Width, Band);
        m_TrayPanel.SetInteractive(&rcBox, &rcPeek);
        hRgn = CreateRectRgnIndirect(&rcBox);
        hPeek = CreateRectRgnIndirect(&rcPeek);
        if (hRgn && hPeek && CombineRgn(hRgn, hRgn, hPeek, RGN_OR) != ERROR)
        {
            HWND hwndClock = FindWindowExW(m_TrayNotify, NULL, L"TrayClockWClass", NULL);
            RECT rcSpread;
            HRGN hSpread;

            if (!m_DockSolid && hwndClock && ::GetClientRect(hwndClock, &rcSpread))
            {
                ::MapWindowPoints(hwndClock, m_TrayPanel.m_hWnd, (LPPOINT)&rcSpread, 2);
                InflateRect(&rcSpread, DockScale(SHELL_TEXT_SHADOW_SPREAD), DockScale(SHELL_TEXT_SHADOW_SPREAD));
                hSpread = CreateRectRgn(max(0L, rcSpread.left), max(0L, rcSpread.top), min((LONG)Width, rcSpread.right),
                                        min((LONG)Band, rcSpread.bottom));
                if (hSpread)
                {
                    CombineRgn(hRgn, hRgn, hSpread, RGN_OR);
                    DeleteObject(hSpread);
                }
            }
            m_TrayPanel.SetWindowRgn(hRgn, FALSE);
            hRgn = NULL;
        }
        if (hRgn)
            DeleteObject(hRgn);
        if (hPeek)
            DeleteObject(hPeek);
        m_TrayPanel.SetWindowPos(NULL, m_TrayLeft ? rcScreen.left : rcScreen.right - Width,
                                 rcScreen.bottom - DockBand() + TrayPanelTop(DockBand()) - Top, Width, Band,
                                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        m_TrayPanel.RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
    }

    VOID UpdateTrayPanel()
    {
        HWND hwndDesk = m_pShowDesktopButton ? m_pShowDesktopButton->m_hWnd : NULL;
        HWND hwndHost;

        if (!m_TrayNotify)
            return;
        if (m_TraySplit && !m_TrayPanel.m_hWnd && !m_TrayPanel.Open(m_hWnd))
            m_TraySplit = FALSE;
        hwndHost = m_TraySplit ? m_TrayPanel.m_hWnd : m_hWnd;
        if (::GetParent(m_TrayNotify) != hwndHost)
            ::SetParent(m_TrayNotify, hwndHost);
        if (hwndDesk && ::GetParent(hwndDesk) != (m_TraySplit ? hwndHost : m_TrayNotify))
            ::SetParent(hwndDesk, m_TraySplit ? hwndHost : m_TrayNotify);
        if (!m_TraySplit && m_TrayPanel.m_hWnd)
            m_TrayPanel.DestroyWindow();
        ATLASSERT(::GetParent(m_TrayNotify) == hwndHost);
        ATLASSERT(m_TraySplit == (m_TrayPanel.m_hWnd != NULL));
    }

    void FitToRebar(PRECT pRect)
    {
        /* Get the rect of the rebar */
        RECT rebarRect, taskbarRect, clientRect;
        ::GetWindowRect(m_Rebar, &rebarRect);
        ::GetWindowRect(m_hWnd, &taskbarRect);
        ::GetClientRect(m_hWnd, &clientRect);
        OffsetRect(&rebarRect, -taskbarRect.left, -taskbarRect.top);

        /* Calculate the difference of size of the taskbar and the rebar */
        SIZE margins;
        margins.cx = taskbarRect.right - taskbarRect.left - clientRect.right + clientRect.left;
        margins.cy = taskbarRect.bottom - taskbarRect.top - clientRect.bottom + clientRect.top;

        /* Calculate the new size of the rebar and make it resize, then change the new taskbar size */
        switch (m_Position)
        {
        case ABE_TOP:
            rebarRect.bottom = rebarRect.top + pRect->bottom - pRect->top - margins.cy;
            ::SendMessageW(m_Rebar, RB_SIZETORECT, RBSTR_CHANGERECT,  (LPARAM)&rebarRect);
            pRect->bottom = pRect->top + rebarRect.bottom - rebarRect.top + margins.cy;
            break;
        case ABE_BOTTOM:
            rebarRect.top = rebarRect.bottom - (pRect->bottom - pRect->top - margins.cy);
            ::SendMessageW(m_Rebar, RB_SIZETORECT, RBSTR_CHANGERECT,  (LPARAM)&rebarRect);
            pRect->top = pRect->bottom - (rebarRect.bottom - rebarRect.top + margins.cy);
            break;
        case ABE_LEFT:
            rebarRect.right = rebarRect.left + (pRect->right - pRect->left - margins.cx);
            ::SendMessageW(m_Rebar, RB_SIZETORECT, RBSTR_CHANGERECT,  (LPARAM)&rebarRect);
            pRect->right = pRect->left + (rebarRect.right - rebarRect.left + margins.cx);
            break;
        case ABE_RIGHT:
            rebarRect.left = rebarRect.right - (pRect->right - pRect->left - margins.cx);
            ::SendMessageW(m_Rebar, RB_SIZETORECT, RBSTR_CHANGERECT,  (LPARAM)&rebarRect);
            pRect->left = pRect->right - (rebarRect.right - rebarRect.left + margins.cx);
            break;
        }

        CalculateValidSize(m_Position, pRect);
    }

    HWND StartAnchorFor(WPARAM wParam)
    {
        HWND hwndButton = (HWND)wParam, hwndTray;
        WCHAR szClass[32];

        if (hwndButton == NULL || !::IsWindow(hwndButton) ||
            ::GetWindowThreadProcessId(hwndButton, NULL) != GetCurrentThreadId())
        {
            return m_StartButton.m_hWnd;
        }
        hwndTray = ::GetParent(hwndButton);
        if (hwndTray == NULL || !::GetClassNameW(hwndTray, szClass, _countof(szClass)) ||
            wcscmp(szClass, L"Shell_SecondaryTrayWnd") != 0)
        {
            return m_StartButton.m_hWnd;
        }
        return hwndButton;
    }

    void PopupStartMenu(HWND hwndAnchor = NULL, BOOL bFromClick = TRUE)
    {
        CWindow Anchor(hwndAnchor ? hwndAnchor : m_StartButton.m_hWnd);

        if (m_StartMenuPopup == NULL)
        {
            RECT rcBtn;
            if (Anchor.GetWindowRect(&rcBtn) &&
                StartMenu2_Popup(Anchor.GetParent(), &rcBtn, m_Position, bFromClick) == S_OK)
            {
                m_StartAnchor = Anchor.m_hWnd;
                Anchor.SendMessageW(BM_SETSTATE, TRUE, 0);
            }
            return;
        }

        if (m_StartMenuPopup != NULL)
        {
            POINTL pt;
            RECTL rcExclude;
            DWORD dwFlags = 0;

            if (Anchor.GetWindowRect((RECT*) &rcExclude))
            {
                switch (m_Position)
                {
                case ABE_BOTTOM:
                    pt.x = rcExclude.left;
                    pt.y = rcExclude.top;
                    dwFlags |= MPPF_TOP;
                    break;
                case ABE_TOP:
                    pt.x = rcExclude.left;
                    pt.y = rcExclude.bottom;
                    dwFlags |= MPPF_BOTTOM;
                    break;
                case ABE_LEFT:
                    pt.x = rcExclude.right;
                    pt.y = rcExclude.top;
                    dwFlags |= MPPF_RIGHT;
                    break;
                case ABE_RIGHT:
                    pt.x = rcExclude.left;
                    pt.y = rcExclude.top;
                    dwFlags |= MPPF_LEFT;
                    break;
                }

                m_StartMenuPopup->Popup(&pt, &rcExclude, dwFlags);

                m_StartAnchor = Anchor.m_hWnd;
                Anchor.SendMessageW(BM_SETSTATE, TRUE, 0);
            }
        }
    }

    void ProcessMouseTracking()
    {
        POINT pt;
        GetCursorPos(&pt);

        RECT rcCurrent;
        GetWindowRect(&rcCurrent);

        BOOL over = PtInRect(&rcCurrent, pt);
        if (m_StartButton.SendMessage(BM_GETSTATE, 0, 0) != BST_UNCHECKED)
            over = TRUE;

        UINT state = m_AutoHideState;
        if (over)
        {
            if (state == AUTOHIDE_HIDING)
            {
                TRACE("AutoHide cancelling hide.\n");
                m_AutoHideState = AUTOHIDE_SHOWING;
                SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_INTERVAL_ANIMATING, NULL);
            }
            else if (state == AUTOHIDE_HIDDEN)
            {
                TRACE("AutoHide starting show.\n");
                m_AutoHideState = AUTOHIDE_SHOWING;
                SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_DELAY_SHOW, NULL);
            }
        }
        else
        {
            if (state == AUTOHIDE_SHOWING)
            {
                TRACE("AutoHide cancelling show.\n");
                m_AutoHideState = AUTOHIDE_HIDING;
                SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_INTERVAL_ANIMATING, NULL);
            }
            else if (state == AUTOHIDE_SHOWN)
            {
                TRACE("AutoHide starting hide.\n");
                m_AutoHideState = AUTOHIDE_HIDING;
                SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_DELAY_HIDE, NULL);
            }

            KillTimer(TIMER_ID_MOUSETRACK);
        }
    }

    void ProcessAutoHide()
    {
        INT w = m_TraySize.cx - GetSystemMetrics(SM_CXSIZEFRAME);
        INT h = m_TraySize.cy - GetSystemMetrics(SM_CYSIZEFRAME);

        switch (m_AutoHideState)
        {
        case AUTOHIDE_HIDING:
            switch (m_Position)
            {
            case ABE_LEFT:
                m_AutoHideOffset.cy = 0;
                m_AutoHideOffset.cx -= AUTOHIDE_SPEED_HIDE;
                if (m_AutoHideOffset.cx < -w)
                    m_AutoHideOffset.cx = w;
                break;
            case ABE_TOP:
                m_AutoHideOffset.cx = 0;
                m_AutoHideOffset.cy -= AUTOHIDE_SPEED_HIDE;
                if (m_AutoHideOffset.cy < -h)
                    m_AutoHideOffset.cy = h;
                break;
            case ABE_RIGHT:
                m_AutoHideOffset.cy = 0;
                m_AutoHideOffset.cx += AUTOHIDE_SPEED_HIDE;
                if (m_AutoHideOffset.cx > w)
                    m_AutoHideOffset.cx = w;
                break;
            case ABE_BOTTOM:
                m_AutoHideOffset.cx = 0;
                m_AutoHideOffset.cy += AUTOHIDE_SPEED_HIDE;
                if (m_AutoHideOffset.cy > h)
                    m_AutoHideOffset.cy = h;
                break;
            }

            if (m_AutoHideOffset.cx != w && m_AutoHideOffset.cy != h)
            {
                SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_INTERVAL_ANIMATING, NULL);
                break;
            }

            /* fallthrough */
        case AUTOHIDE_HIDDEN:
            switch (m_Position)
            {
            case ABE_LEFT:
                m_AutoHideOffset.cx = -w;
                m_AutoHideOffset.cy = 0;
                break;
            case ABE_TOP:
                m_AutoHideOffset.cx = 0;
                m_AutoHideOffset.cy = -h;
                break;
            case ABE_RIGHT:
                m_AutoHideOffset.cx = w;
                m_AutoHideOffset.cy = 0;
                break;
            case ABE_BOTTOM:
                m_AutoHideOffset.cx = 0;
                m_AutoHideOffset.cy = h;
                break;
            }

            KillTimer(TIMER_ID_AUTOHIDE);
            m_AutoHideState = AUTOHIDE_HIDDEN;
            break;

        case AUTOHIDE_SHOWING:
            if (m_AutoHideOffset.cx >= AUTOHIDE_SPEED_SHOW)
            {
                m_AutoHideOffset.cx -= AUTOHIDE_SPEED_SHOW;
            }
            else if (m_AutoHideOffset.cx <= -AUTOHIDE_SPEED_SHOW)
            {
                m_AutoHideOffset.cx += AUTOHIDE_SPEED_SHOW;
            }
            else
            {
                m_AutoHideOffset.cx = 0;
            }

            if (m_AutoHideOffset.cy >= AUTOHIDE_SPEED_SHOW)
            {
                m_AutoHideOffset.cy -= AUTOHIDE_SPEED_SHOW;
            }
            else if (m_AutoHideOffset.cy <= -AUTOHIDE_SPEED_SHOW)
            {
                m_AutoHideOffset.cy += AUTOHIDE_SPEED_SHOW;
            }
            else
            {
                m_AutoHideOffset.cy = 0;
            }

            if (m_AutoHideOffset.cx != 0 || m_AutoHideOffset.cy != 0)
            {
                SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_INTERVAL_ANIMATING, NULL);
                break;
            }

            /* fallthrough */
        case AUTOHIDE_SHOWN:
            KillTimer(TIMER_ID_AUTOHIDE);
            m_AutoHideState = AUTOHIDE_SHOWN;
            break;
        }

        SetWindowPos(NULL, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER);
    }

    /**********************************************************
     *    ##### taskbar drawing #####
     */

    VOID ReloadPlasmaStyle()
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        BOOL bGlass = FALSE;

        m_DockGlass = FALSE;
        if (!Engine)
        {
            RemovePropW(m_hWnd, DWM_PROP_BACKDROP_GLASS);
            return;
        }
        if (m_PlasmaStyle)
            Engine->CloseStyle(m_PlasmaStyle);
        m_PlasmaStyle = NULL;
        if (ShellOpenTaskbarStyle(0, &m_PlasmaStyle) != S_OK)
            m_PlasmaStyle = NULL;
        UpdateDockLayout();
        if (m_Dock && ShellPlasmaComposited() && Engine->StyleBlurBehind(m_PlasmaStyle) == S_OK)
        {
            HLNTSTYLE Translucent = NULL;

            if (ShellOpenTaskbarStyle(LNT_STYLE_TRANSLUCENT, &Translucent) == S_OK && Translucent)
            {
                Engine->CloseStyle(m_PlasmaStyle);
                m_PlasmaStyle = Translucent;
            }
            bGlass = ShellPlasmaGlass(m_hWnd, m_PlasmaStyle, L"widgets/panel-background", L"south",
                                      3 * DockScale(m_DockHeight), DockScale(m_DockHeight), GetDpiForWindow(m_hWnd),
                                      &m_DockTint);
        }
        m_DockGlass = bGlass;
        if (!bGlass)
        {
            RemovePropW(m_hWnd, DWM_PROP_BACKDROP_GLASS);
            if (m_PlasmaStyle)
                ShellClearBackdrop(m_hWnd);
            return;
        }
        m_DockLumaValid = FALSE;
        RetargetDockLuma();
    }

    VOID UpdateDockLayout()
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        LNT_PANEL_LAYOUT Layout;
        UINT Panel;

        m_Dock = FALSE;
        m_DockHeight = 0;
        m_DockAlign = LntPanelAlignCenter;
        m_DockFill = m_DockCustom = m_TrayLeft = FALSE;
        if (m_PlasmaStyle && ShellActiveDock(&Layout))
        {
            m_Dock = TRUE;
            m_DockHeight = Layout.Height;
            m_DockAlign = Layout.Alignment;
            m_DockFill = Layout.LengthMode != LntPanelLengthFit;
            m_DockCustom = (Layout.Flags & LNT_PANEL_CUSTOMIZED) != 0;
        }
        m_TraySplit = m_Dock && ShellTrayPanelSplit();
        if (m_TraySplit && Engine->ActiveWidgetPanel(L"org.kde.plasma.systemtray", &Layout, &Panel) == S_OK)
            m_TrayLeft = Layout.Alignment == LntPanelAlignLeft;
        ATLASSERT(!m_TraySplit || m_DockAlign == LntPanelAlignCenter ||
                  m_TrayLeft == (m_DockAlign == LntPanelAlignRight));
        MarkFlat();
        UpdateTrayPanel();
        HookDockSolid(m_Dock);
        m_DockSolid = DockTouched();
        StopDockBand();
        m_DockBand = m_Dock ? DockBandTarget() : 0;
        if (m_Dock && !m_Scrim.m_hWnd)
            m_Scrim.Open();
        else if (!m_Dock && m_Scrim.m_hWnd)
        {
            m_Scrim.DestroyWindow();
            ATLASSERT(m_Scrim.m_hWnd == NULL);
        }
        if (m_TrayPanel.m_hWnd)
            m_TrayPanel.SetSolid(m_DockSolid);
    }

    struct DOCK_TOUCH
    {
        HWND hwndTray;
        HWND hwndPanel;
        HWND hwndShell;
        RECT rcMonitor;
        LONG Threshold;
        BOOL Touched;
    };

    static BOOL CALLBACK DockTouchProc(HWND hwnd, LPARAM lParam)
    {
        DOCK_TOUCH *Touch = (DOCK_TOUCH *)lParam;
        LONG ExStyle = ::GetWindowLongW(hwnd, GWL_EXSTYLE);
        HWND hwndOwner = ::GetWindow(hwnd, GW_OWNER);
        RECT rc;

        if (hwnd == Touch->hwndTray || hwnd == Touch->hwndPanel || hwnd == Touch->hwndShell || !::IsWindowVisible(hwnd) ||
            ::IsIconic(hwnd) || (ExStyle & WS_EX_TOOLWINDOW) || (hwndOwner && !(ExStyle & WS_EX_APPWINDOW)) ||
            !::GetWindowRect(hwnd, &rc))
            return TRUE;
        if (rc.right <= Touch->rcMonitor.left || rc.left >= Touch->rcMonitor.right || rc.top >= Touch->rcMonitor.bottom ||
            rc.bottom <= Touch->rcMonitor.top)
            return TRUE;
        if (::IsZoomed(hwnd) || rc.bottom >= Touch->Threshold)
        {
            Touch->Touched = TRUE;
            return FALSE;
        }
        return TRUE;
    }

    BOOL DockTouched()
    {
        DOCK_TOUCH Touch = { m_hWnd, m_TrayPanel.m_hWnd, GetShellWindow() };

        if (!m_Dock || m_Position != ABE_BOTTOM)
            return FALSE;
        if (m_DockFill)
            return TRUE;
        Touch.rcMonitor = m_TrayRects[m_Position];
        GetScreenRect(m_Monitor, &Touch.rcMonitor);
        Touch.Threshold = Touch.rcMonitor.bottom - DockScale(m_DockHeight) - 2 * DockGap();
        EnumWindows(DockTouchProc, (LPARAM)&Touch);
        return Touch.Touched;
    }

    static HWND s_hwndDockSolid;
    static LONG s_DockSolidPosted;

    static VOID CALLBACK DockSolidEvent(HWINEVENTHOOK hHook, DWORD Event, HWND hwnd, LONG idObject, LONG idChild,
                                        DWORD dwThread, DWORD dwTime)
    {
        if (hwnd && idObject == OBJID_WINDOW && idChild == CHILDID_SELF && s_hwndDockSolid &&
            ::GetAncestor(hwnd, GA_ROOT) == hwnd && !InterlockedExchange(&s_DockSolidPosted, 1))
            ::PostMessageW(s_hwndDockSolid, TWM_UPDATEDOCKSOLID, 0, 0);
    }

    VOID HookDockSolid(BOOL bHook)
    {
        static const DWORD Ranges[_countof(m_SolidHooks)][2] = {
            { EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE },
            { EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE },
            { EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND },
        };

        for (UINT i = 0; i < _countof(m_SolidHooks); i++)
        {
            if (bHook && !m_SolidHooks[i])
                m_SolidHooks[i] = SetWinEventHook(Ranges[i][0], Ranges[i][1], NULL, DockSolidEvent, 0, 0,
                                                  WINEVENT_OUTOFCONTEXT);
            else if (!bHook && m_SolidHooks[i])
            {
                UnhookWinEvent(m_SolidHooks[i]);
                m_SolidHooks[i] = NULL;
            }
        }
        s_hwndDockSolid = bHook ? m_hWnd : NULL;
    }

    LRESULT OnUpdateDockSolid(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        BOOL bSolid, bHeld, bRelayout = m_DockRelayout;
        RECT rcScreen;

        InterlockedExchange(&s_DockSolidPosted, 0);
        bSolid = DockTouched();
        if (bSolid == m_DockSolid)
            return 0;
        ATLASSERT(m_Dock);
        bHeld = HoldComposition();
        m_DockSolid = bSolid;
        m_DockSolidApplying = TRUE;
        StartDockBand();
        rcScreen = m_TrayRects[m_Position];
        GetScreenRect(m_Monitor, &rcScreen);
        GetTrayRectFromScreenRect(m_Position, &rcScreen, &m_TraySize, &m_TrayRects[m_Position]);
        m_DockRelayout = TRUE;
        CheckTrayWndPosition();
        m_DockRelayout = bRelayout;
        RedrawWindow(NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
        if (m_TrayPanel.m_hWnd)
            m_TrayPanel.SetSolid(m_DockSolid);
        m_DockSolidApplying = FALSE;
        ReleaseComposition(bHeld);
        ResizeWorkArea();
        return 0;
    }

    INT DockScale(INT Value)
    {
        return MulDiv(Value, m_hWnd ? GetDpiForWindow(m_hWnd) : 96, 96);
    }

    INT DockBandTarget()
    {
        return DockScale(m_DockHeight) + (m_DockSolid ? 0 : 2 * DockGap());
    }

    INT DockBand()
    {
        return m_DockBand > 0 ? m_DockBand : DockBandTarget();
    }

    static double DockBandEase(double x)
    {
        double Low = 0.0, High = 1.0, t = x;

        for (INT i = 0; i < 32; i++)
        {
            double Mid = (Low + High) / 2.0, Value = 3.0 * (1.0 - Mid) * (1.0 - Mid) * Mid * 0.1 +
                                                     3.0 * (1.0 - Mid) * Mid * Mid * 0.2 + Mid * Mid * Mid;

            if (Value < x)
                Low = Mid;
            else
                High = Mid;
            t = (Low + High) / 2.0;
        }
        return 3.0 * (1.0 - t) * (1.0 - t) * t * 0.9 + 3.0 * (1.0 - t) * t * t * 1.0 + t * t * t;
    }

    INT DockRadius(INT Height)
    {
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        INT Radius = Height / 2;
        SIZE Corner;

        if (Engine && m_PlasmaStyle &&
            Engine->ElementSize(m_PlasmaStyle, L"widgets/panel-background", L"topleft", GetDpiForWindow(m_hWnd),
                                &Corner) == S_OK)
            Radius = min(Radius, (INT)Corner.cx);
        return Radius;
    }

    double DockLevel()
    {
        double Target = m_DockSolid ? 1.0 : 0.0;

        ATLASSERT(m_DockProgress >= 0.0 && m_DockProgress <= 1.0);
        return m_DockAnimating ? m_DockLevelFrom + (Target - m_DockLevelFrom) * m_DockProgress : Target;
    }

    BYTE DockCapsuleAlpha()
    {
        return (BYTE)floor(255.0 * (1.0 - DockLevel()) + 0.5);
    }

    VOID SetDockBare(BOOL bBare)
    {
        ATLASSERT(m_DockGlass);
        m_DockBare = bBare;
        if (bBare)
        {
            SetPropW(m_hWnd, DWM_PROP_BACKDROP_OPACITY, (HANDLE)(ULONG_PTR)1);
            SetPropW(m_hWnd, DWM_PROP_BACKDROP_GLASS, (HANDLE)(ULONG_PTR)DWM_BACKDROP_GLASS(0, 100));
        }
        else
        {
            m_DockGlass = ShellPlasmaGlass(m_hWnd, m_PlasmaStyle, L"widgets/panel-background", L"south",
                                           3 * DockScale(m_DockHeight), DockScale(m_DockHeight),
                                           GetDpiForWindow(m_hWnd), &m_DockTint);
            ApplyDockLuma();
        }
        RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE);
    }

    VOID PlaceDockGlass()
    {
        RECT rcScreen = m_TrayRects[m_Position], rcPlate, rcCapsule;
        BYTE Capsule = DockCapsuleAlpha();

        if (!m_DockAnimating || !m_DockBare)
            return;
        ATLASSERT(m_PlateGlass.m_hWnd && m_CapsuleGlass.m_hWnd);
        GetScreenRect(m_Monitor, &rcScreen);
        rcPlate = rcScreen;
        rcPlate.top = rcPlate.bottom - DockBand();
        GetTrayRectFromScreenRect(m_Position, &rcScreen, &m_TraySize, &rcCapsule);
        m_CapsuleGlass.Place(m_hWnd, &rcCapsule, Capsule);
        m_PlateGlass.Place(m_CapsuleGlass.m_hWnd, &rcPlate, 255 - Capsule);
        ShellPlasmaShadowAlpha(m_hWnd, Capsule);
    }

    VOID TintDockGlass()
    {
        RECT rcScreen = m_TrayRects[m_Position], rcPlate, rcCapsule;
        INT Height = DockScale(m_DockHeight);
        ULONG Luma;

        if (!m_DockAnimating || !m_DockBare)
            return;
        GetScreenRect(m_Monitor, &rcScreen);
        GetTrayRectFromScreenRect(m_Position, &rcScreen, &m_TraySize, &rcCapsule);
        rcCapsule.bottom = rcScreen.bottom - DockGap();
        rcCapsule.top = rcCapsule.bottom - Height;
        rcPlate = rcScreen;
        rcPlate.top = rcPlate.bottom - Height;
        if (ShellAdaptiveLuma(m_PlasmaStyle, L"widgets/panel-background", &rcCapsule, &Luma))
            ShellAdaptiveGlass(m_CapsuleGlass.m_hWnd, m_PlasmaStyle, L"widgets/panel-background", Luma);
        if (ShellAdaptiveLuma(m_PlasmaStyle, L"widgets/panel-background", &rcPlate, &Luma))
            ShellAdaptiveGlass(m_PlateGlass.m_hWnd, m_PlasmaStyle, L"widgets/panel-background", Luma);
    }

    VOID HideDockGlass()
    {
        if (m_PlateGlass.m_hWnd)
            m_PlateGlass.ShowWindow(SW_HIDE);
        if (m_CapsuleGlass.m_hWnd)
            m_CapsuleGlass.ShowWindow(SW_HIDE);
    }

    static BOOL HoldComposition()
    {
        HWND hwndDesktop = GetDesktopWindow();

        if (GetPropW(hwndDesktop, DWM_PROP_SHELL_HOLD))
            return FALSE;
        return SetPropW(hwndDesktop, DWM_PROP_SHELL_HOLD, (HANDLE)(ULONG_PTR)(GetTickCount() | 1));
    }

    static VOID ReleaseComposition(BOOL bHeld)
    {
        if (bHeld)
            RemovePropW(GetDesktopWindow(), DWM_PROP_SHELL_HOLD);
    }

    VOID ApplyDockBand()
    {
        RECT rcScreen = m_TrayRects[m_Position];
        BOOL bHeld;

        ATLASSERT(m_DockAnimating);
        bHeld = HoldComposition();
        GetScreenRect(m_Monitor, &rcScreen);
        GetTrayRectFromScreenRect(m_Position, &rcScreen, &m_TraySize, &m_TrayRects[m_Position]);
        PlaceDockGlass();
        SetWindowPos(NULL, 0, 0, 0, 0, SWP_NOZORDER | SWP_NOACTIVATE);
        if (m_DockSolid && !m_DockBare)
            ApplyClipping(TRUE);
        MoveTrayPanel();
        PresentScrim();
        RedrawWindow(NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
        ReleaseComposition(bHeld);
    }

    VOID StopDockBand()
    {
        KillTimer(TIMER_ID_DOCKBAND);
        if (!m_DockAnimating)
            return;
        m_DockAnimating = FALSE;
        m_DockProgress = 1.0;
        if (m_DockBare && m_DockGlass)
            SetDockBare(FALSE);
        m_DockBare = FALSE;
        HideDockGlass();
    }

    VOID SettleDockBand()
    {
        BOOL bHeld, bRelayout = m_DockRelayout;

        ATLASSERT(m_DockAnimating);
        bHeld = HoldComposition();
        KillTimer(TIMER_ID_DOCKBAND);
        m_DockAnimating = FALSE;
        m_DockProgress = 1.0;
        m_DockBand = DockBandTarget();
        m_DockRelayout = TRUE;
        if (m_DockBare)
        {
            m_DockBare = FALSE;
            CheckTrayWndPosition();
            m_DockBare = TRUE;
            SetDockBare(FALSE);
        }
        else
        {
            CheckTrayWndPosition();
        }
        m_DockRelayout = bRelayout;
        RedrawWindow(NULL, NULL, RDW_ERASE | RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        HideDockGlass();
        ReleaseComposition(bHeld);
    }

    VOID SetDockProgress(double Progress)
    {
        ATLASSERT(m_DockAnimating);
        m_DockProgress = min(1.0, max(0.0, Progress));
        if (m_DockProgress >= 1.0)
        {
            SettleDockBand();
            return;
        }
        m_DockBand = m_DockBandFrom + (INT)floor((DockBandTarget() - m_DockBandFrom) * DockBandEase(m_DockProgress) + 0.5);
        ApplyDockBand();
    }

    VOID StartDockBand()
    {
        INT Height = DockScale(m_DockHeight);
        double Level = m_DockSolid ? 0.0 : 1.0;

        if (m_DockAnimating)
        {
            m_DockSolid = !m_DockSolid;
            Level = DockLevel();
            m_DockSolid = !m_DockSolid;
        }
        if (m_DockBand <= 0 || (!ShellPlasmaAnimations() && !m_DockHold))
        {
            StopDockBand();
            m_DockBand = DockBandTarget();
            return;
        }
        if (!m_DockAnimating && m_DockGlass &&
            (m_PlateGlass.m_hWnd || m_PlateGlass.Open()) && (m_CapsuleGlass.m_hWnd || m_CapsuleGlass.Open()))
        {
            m_PlateGlass.Begin(m_PlasmaStyle, LNT_FRAME_BORDER_TOP, 0, 3 * Height, Height);
            m_CapsuleGlass.Begin(m_PlasmaStyle, LNT_FRAME_BORDER_ALL, DockRadius(Height), 3 * Height, Height);
            m_DockBare = TRUE;
        }
        m_DockAnimating = TRUE;
        m_DockProgress = 0.0;
        m_DockLevelFrom = Level;
        m_DockBandFrom = m_DockBand;
        m_DockBandStart = 0;
        PlaceDockGlass();
        if (m_DockBare)
            SetDockBare(TRUE);
        if (m_DockHold)
            KillTimer(TIMER_ID_DOCKBAND);
        else
            SetTimer(TIMER_ID_DOCKBAND, 15, NULL);
    }

    VOID PresentScrim()
    {
        RECT rcScrim = m_TrayRects[m_Position];

        if (!m_Scrim.m_hWnd)
            return;
        GetScreenRect(m_Monitor, &rcScrim);
        rcScrim.top = rcScrim.bottom - DockBand();
        m_Scrim.Present(m_DockAnimating && m_DockBare ? m_PlateGlass.m_hWnd : m_hWnd, &rcScrim, DockCapsuleAlpha());
    }

    VOID StepDockBand()
    {
        if (!m_DockAnimating || m_DockHold)
        {
            KillTimer(TIMER_ID_DOCKBAND);
            return;
        }
        if (m_DockBandStart == 0)
        {
            m_DockBandStart = GetTickCount64();
            return;
        }
        SetDockProgress((double)(GetTickCount64() - m_DockBandStart) / DOCK_BAND_MS);
    }

    LRESULT OnSetDockProgress(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        double Progress = min((double)wParam, 1000.0) / 1000.0;

        if (!m_DockAnimating)
            return FALSE;
        m_DockBandStart = GetTickCount64() - (ULONGLONG)(Progress * DOCK_BAND_MS);
        SetDockProgress(Progress);
        return TRUE;
    }

    LRESULT OnHoldDockBand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        BOOL bWasHeld = m_DockHold;

        m_DockHold = wParam != 0;
        if (m_DockAnimating)
        {
            if (m_DockHold)
            {
                KillTimer(TIMER_ID_DOCKBAND);
            }
            else
            {
                m_DockBandStart = GetTickCount64() - (ULONGLONG)(m_DockProgress * DOCK_BAND_MS);
                SetTimer(TIMER_ID_DOCKBAND, 15, NULL);
            }
        }
        return bWasHeld;
    }

    INT DockGap()
    {
        /* FIXME: the floating gap is the LiberNT Design Spec one; KDE keeps it in the panel configuration */
        return DockScale(8);
    }

    INT DockBandChrome()
    {
        UINT Count = m_Rebar ? (UINT)::SendMessageW(m_Rebar, RB_GETBANDCOUNT, 0, 0) : 0;

        for (UINT Index = 0; Index < Count; Index++)
        {
            REBARBANDINFOW Info = { sizeof(Info), RBBIM_CHILD };
            RECT Band, Child;

            if (::SendMessageW(m_Rebar, RB_GETBANDINFOW, Index, (LPARAM)&Info) && Info.hwndChild == m_TaskSwitch &&
                ::SendMessageW(m_Rebar, RB_GETRECT, Index, (LPARAM)&Band) && ::GetWindowRect(m_TaskSwitch, &Child))
                return max(0, (INT)((Band.right - Band.left) - (Child.right - Child.left)));
        }
        return 0;
    }

    VOID MarkFlat()
    {
        BOOL bWasFlat = m_Flat;

        m_Flat = m_Dock && m_DockFill && !m_TraySplit && ShellThemeIsFlat();
        ShellMarkFlatBar(m_hWnd, m_StartButton.m_hWnd, bWasFlat, m_Flat);
    }

    INT DockCellSize()
    {
        if (m_Flat)
            return DockScale(max(16, (INT)m_DockHeight - SHELL_FLAT_BAR_MARGIN));
        return DockScale(m_DockCustom ? MulDiv(m_DockHeight, 48, LNT_PANEL_HEIGHT_DEFAULT) : 48);
    }

    INT DockLeft(INT Available, INT Width, INT Gap)
    {
        if (m_DockAlign == LntPanelAlignLeft)
            return max(0, min(Gap, Available - Width));
        if (m_DockAlign == LntPanelAlignRight)
            return max(0, Available - Width - Gap);
        return max(0, (Available - Width) / 2);
    }

    INT DockInset()
    {
        return max(0, (DockScale(m_DockHeight) - DockCellSize()) / 2);
    }

    INT DockContentWidth()
    {
        SIZE TraySize = { 0, DockScale(m_DockHeight) };
        INT Width = 2 * DockInset() + (m_StartButton.m_hWnd ? DockCellSize() + DockScale(2) : 0);

        if (m_TraySplit)
        {
            INT Ideal = m_TaskSwitch ? (INT)::SendMessageW(m_TaskSwitch, TSWM_GETIDEALWIDTH, 0, 0) : 0;

            Width = 2 * DockInset() + (m_StartButton.m_hWnd ? DockCellSize() : 0);
            if (Ideal > 0)
                Width += DockScale(2) + Ideal - MulDiv(4, DockCellSize(), 48);
            return Width;
        }

        if (m_TaskSwitch)
            Width += (INT)::SendMessageW(m_TaskSwitch, TSWM_GETIDEALWIDTH, 0, 0) + DockBandChrome();
        if (!m_TraySplit && m_TrayNotify && ::SendMessageW(m_TrayNotify, TNWM_GETMINIMUMSIZE, TRUE, (LPARAM)&TraySize))
            Width += TraySize.cx;
        return Width;
    }

    BOOL DrawPlasmaBackground(HDC hdc)
    {
        static const PCWSTR Prefixes[4] = { L"west", L"north", L"east", L"south" };
        static const DWORD Borders[4] = { LNT_FRAME_BORDER_RIGHT, LNT_FRAME_BORDER_BOTTOM, LNT_FRAME_BORDER_LEFT,
                                          LNT_FRAME_BORDER_TOP };
        const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
        COLORREF Base;
        RECT rect;

        if (!Engine || !m_PlasmaStyle || m_Position > ABE_BOTTOM)
            return FALSE;
        GetClientRect(&rect);
        if (m_DockBare)
        {
            HBRUSH hbr = CreateSolidBrush(m_DockTint);

            FillRect(hdc, &rect, hbr);
            DeleteObject(hbr);
            return TRUE;
        }
        if (m_Dock && m_DockGlass)
            Base = m_DockTint;
        if ((m_Dock && m_DockGlass) ||
            SUCCEEDED(Engine->SchemeColor(Engine->StyleColors(m_PlasmaStyle), LntColorSetWindow, LntColorStateActive,
                                          LntBackgroundNormal, &Base)))
        {
            HBRUSH hbr = CreateSolidBrush(Base);

            FillRect(hdc, &rect, hbr);
            DeleteObject(hbr);
        }
        Engine->DrawFrame(m_PlasmaStyle, hdc, &rect, L"widgets/panel-background", Prefixes[m_Position],
                          (m_Dock && !m_DockSolid) ? LNT_FRAME_BORDER_ALL : Borders[m_Position], GetDeviceCaps(hdc, LOGPIXELSY),
                          LntColorSetWindow, LntSvgStatusNormal);
        return TRUE;
    }

    LRESULT EraseBackgroundWithTheme(HDC hdc)
    {
        RECT rect;
        int iSBkgndPart[4] = {TBP_BACKGROUNDLEFT, TBP_BACKGROUNDTOP, TBP_BACKGROUNDRIGHT, TBP_BACKGROUNDBOTTOM};

        ASSERT(m_Position <= ABE_BOTTOM);

        if (m_Theme)
        {
            COLORREF crMaterial;

            GetClientRect(&rect);
            if (ShellGetTaskbarMaterial(&crMaterial) && ShellColorIsLight(crMaterial))
            {
                HBRUSH hbr = CreateSolidBrush(crMaterial);

                FillRect(hdc, &rect, hbr);
                DeleteObject(hbr);
                if (m_Position == ABE_BOTTOM || m_Position == ABE_TOP)
                {
                    RECT rcEdge = { rect.left, rect.top, rect.right, rect.top + 1 };

                    hbr = CreateSolidBrush(RGB(190, 190, 190));
                    FillRect(hdc, &rcEdge, hbr);
                    DeleteObject(hbr);
                }
            }
            else
            {
                DrawThemeBackground(m_Theme, hdc, iSBkgndPart[m_Position], 0, &rect, 0);
            }
        }

        return 0;
    }

    int DrawSizerWithTheme(IN HRGN hRgn)
    {
        HDC hdc;
        RECT rect;
        int iSizerPart[4] = {TBP_SIZINGBARLEFT, TBP_SIZINGBARTOP, TBP_SIZINGBARRIGHT, TBP_SIZINGBARBOTTOM};
        SIZE size;

        ASSERT(m_Position <= ABE_BOTTOM);

        HRESULT hr = GetThemePartSize(m_Theme, NULL, iSizerPart[m_Position], 0, NULL, TS_TRUE, &size);
        if (FAILED_UNEXPECTEDLY(hr))
            return 0;

        GetWindowRect(&rect);
        OffsetRect(&rect, -rect.left, -rect.top);

        hdc = GetWindowDC();

        switch (m_Position)
        {
        case ABE_LEFT:
            rect.left = rect.right - size.cx;
            break;
        case ABE_TOP:
            rect.top = rect.bottom - size.cy;
            break;
        case ABE_RIGHT:
            rect.right = rect.left + size.cx;
            break;
        case ABE_BOTTOM:
        default:
            rect.bottom = rect.top + size.cy;
            break;
        }

        DrawThemeBackground(m_Theme, hdc, iSizerPart[m_Position], 0, &rect, 0);

        ReleaseDC(hdc);
        return 0;
    }

    /*
     * ITrayWindow
     */
    HRESULT STDMETHODCALLTYPE Open() override
    {
        RECT rcWnd;

        /* Check if there's already a window created and try to show it.
           If it was somehow destroyed just create a new tray window. */
        if (m_hWnd != NULL && IsWindow())
        {
            return S_OK;
        }

        DWORD dwExStyle = WS_EX_TOOLWINDOW;
        if (g_TaskbarSettings.sr.AlwaysOnTop)
            dwExStyle |= WS_EX_TOPMOST;

        DWORD dwStyle = WS_POPUP | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN;
        if (!IsThemeActive())
        {
            dwExStyle |= WS_EX_WINDOWEDGE;
            dwStyle |= WS_THICKFRAME | WS_BORDER;
        }

        ZeroMemory(&rcWnd, sizeof(rcWnd));
        if (m_Position != (DWORD) -1)
            rcWnd = m_TrayRects[m_Position];

        if (!Create(NULL, rcWnd, NULL, dwStyle, dwExStyle))
            return E_FAIL;

        /* Align all controls on the tray window */
        AlignControls(NULL);

        /* Move the tray window to the right position and resize it if necessary */
        CheckTrayWndPosition();

        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Close() override
    {
        if (m_hWnd != NULL)
        {
            SendMessage(m_hWnd,
                        WM_APP_TRAYDESTROY,
                        0,
                        0);
        }

        return S_OK;
    }

    HWND STDMETHODCALLTYPE GetHWND() override
    {
        return m_hWnd;
    }

    BOOL STDMETHODCALLTYPE IsSpecialHWND(IN HWND hWnd) override
    {
        return (m_hWnd == hWnd ||
                (m_DesktopWnd != NULL && m_hWnd == m_DesktopWnd));
    }

    BOOL STDMETHODCALLTYPE IsHorizontal() override
    {
        return IsPosHorizontal();
    }

    BOOL STDMETHODCALLTYPE Lock(IN BOOL bLock) override
    {
        BOOL bPrevLock = g_TaskbarSettings.bLock;

        if (bLock && !bPrevLock)
        {
            g_TaskbarSettings.bLock = bLock;

            if (m_TrayBandSite != NULL)
            {
                if (!SUCCEEDED(m_TrayBandSite->Lock(bLock)))
                {
                    /* Reset?? */
                    g_TaskbarSettings.bLock = bPrevLock;
                    return bPrevLock;
                }
            }

            if (m_Theme)
            {
                /* Update cached tray sizes */
                for(DWORD Pos = ABE_LEFT; Pos <= ABE_BOTTOM; Pos++)
                {
                    RECT rcGripper = {0};
                    AdjustSizerRect(&rcGripper, Pos);

                    m_TrayRects[Pos].top += rcGripper.top;
                    m_TrayRects[Pos].left += rcGripper.left;
                    m_TrayRects[Pos].bottom += rcGripper.bottom;
                    m_TrayRects[Pos].right += rcGripper.right;
                }
            }
            SetWindowPos(NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOOWNERZORDER);
            ResizeWorkArea();
            ApplyClipping(TRUE);
        }

        return bPrevLock;
    }

    /* The task window is visible and non-WS_EX_TOOLWINDOW and
       { has WS_EX_APPWINDOW style or has no owner } and is none of explorer's
       special windows (such as the desktop or the tray window) */
    BOOL STDMETHODCALLTYPE IsTaskWnd(HWND hWnd) override
    {
        if (::IsWindow(hWnd) && ::IsWindowVisible(hWnd) && !IsSpecialHWND(hWnd))
        {
            DWORD exStyle = (DWORD)::GetWindowLongPtr(hWnd, GWL_EXSTYLE);
            if (((exStyle & WS_EX_APPWINDOW) || ::GetWindow(hWnd, GW_OWNER) == NULL) &&
                !(exStyle & WS_EX_TOOLWINDOW))
            {
                return TRUE;
            }
        }
        return FALSE;
    }

    /*
     *  IContextMenu
     */
    HRESULT STDMETHODCALLTYPE QueryContextMenu(HMENU hPopup,
                                               UINT indexMenu,
                                               UINT idCmdFirst,
                                               UINT idCmdLast,
                                               UINT uFlags) override
    {
        if (!m_ContextMenu)
        {
            HRESULT hr = TrayWindowCtxMenuCreator(this, &m_ContextMenu);
            if (FAILED_UNEXPECTEDLY(hr))
                return hr;
        }

        return m_ContextMenu->QueryContextMenu(hPopup, indexMenu, idCmdFirst, idCmdLast, uFlags);
    }

    HRESULT STDMETHODCALLTYPE InvokeCommand(LPCMINVOKECOMMANDINFO lpici) override
    {
        if (!m_ContextMenu)
            return E_INVALIDARG;

        return m_ContextMenu->InvokeCommand(lpici);
    }

    HRESULT STDMETHODCALLTYPE GetCommandString(UINT_PTR idCmd,
                                               UINT uType,
                                               UINT *pwReserved,
                                               LPSTR pszName,
                                               UINT cchMax) override
    {
        if (!m_ContextMenu)
            return E_INVALIDARG;

        return m_ContextMenu->GetCommandString(idCmd, uType, pwReserved, pszName, cchMax);
    }

    /**********************************************************
     *    ##### message handling #####
     */

    LRESULT OnCreate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HRESULT hRet;

        ((ITrayWindow*)this)->AddRef();

        SetWindowTheme(m_hWnd, L"TaskBar", NULL);
        ReloadPlasmaStyle();
        ShellPublishDesktopEffects();

        /* Create the Start button */
        m_StartButton.Create(m_hWnd);

        /* Load the saved tray window settings */
        RegLoadSettings();

#if 0
        /* Create and initialize the start menu */
        HBITMAP hbmBanner = LoadBitmapW(hExplorerInstance, MAKEINTRESOURCEW(IDB_STARTMENU));
        m_StartMenuPopup = CreateStartMenu(this, &m_StartMenuBand, hbmBanner,
                                           g_TaskbarSettings.sr.SmSmallIcons);
#else
        StartMenu2_Create(this, m_hWnd);
        SelectStartMenu();
#endif
        TrayVolume_StartWatch();
        TrayBrightness_StartWatch();
        TrayNetwork_StartPortalWatch();

        /* Create the task band */
        hRet = CTaskBand_CreateInstance(this, m_StartButton.m_hWnd, IID_PPV_ARG(IDeskBand, &m_TaskBand));
        if (FAILED_UNEXPECTEDLY(hRet))
            return FALSE;

        /* Create the rebar band site. This actually creates the rebar and the tasks toolbar. */
        hRet = CTrayBandSite_CreateInstance(this, m_TaskBand, &m_TrayBandSite);
        if (FAILED_UNEXPECTEDLY(hRet))
            return FALSE;

        /* Create the tray notification window */
        hRet = CTrayNotifyWnd_CreateInstance(m_hWnd, IID_PPV_ARG(IUnknown, &m_TrayNotifyInstance));
        if (FAILED_UNEXPECTEDLY(hRet))
            return FALSE;

        /* Get the hwnd of the rebar */
        hRet = IUnknown_GetWindow(m_TrayBandSite, &m_Rebar);
        if (FAILED_UNEXPECTEDLY(hRet))
            return FALSE;

        /* Get the hwnd of the tasks toolbar */
        hRet = IUnknown_GetWindow(m_TaskBand, &m_TaskSwitch);
        if (FAILED_UNEXPECTEDLY(hRet))
            return FALSE;

        /* Get the hwnd of the tray notification window */
        hRet = IUnknown_GetWindow(m_TrayNotifyInstance, &m_TrayNotify);
        if (FAILED_UNEXPECTEDLY(hRet))
            return FALSE;

        ::SendMessage(m_TrayNotify, TNWM_GETSHOWDESKTOPBUTTON, (WPARAM)&m_pShowDesktopButton, 0);
        if (!m_pShowDesktopButton)
            return FALSE;
        UpdateTrayPanel();

        SetWindowTheme(m_Rebar, L"TaskBar", NULL);

        UpdateFonts();

        InitShellServices(&m_ShellServices);

        if (IsAutoHideState())
        {
            m_AutoHideState = AUTOHIDE_HIDING;
            SetTimer(TIMER_ID_AUTOHIDE, AUTOHIDE_DELAY_HIDE, NULL);
        }

        /* Set the initial lock state in the band site */
        m_TrayBandSite->Lock(g_TaskbarSettings.bLock);

        static const UINT winkeys[] =
        {
            MAKELONG(IDHK_RUN,            MAKEWORD('R', MOD_WIN)),
            MAKELONG(IDHK_MINIMIZE_ALL,   MAKEWORD('M', MOD_WIN)),
            MAKELONG(IDHK_RESTORE_ALL,    MAKEWORD('M', MOD_WIN|MOD_SHIFT)),
            MAKELONG(IDHK_HELP,           MAKEWORD(VK_F1, MOD_WIN)),
            MAKELONG(IDHK_EXPLORE,        MAKEWORD('E', MOD_WIN)),
            MAKELONG(IDHK_FIND,           MAKEWORD('F', MOD_WIN)),
            MAKELONG(IDHK_FIND_COMPUTER,  MAKEWORD('F', MOD_WIN|MOD_CONTROL)),
            MAKELONG(IDHK_NEXT_TASK,      MAKEWORD(VK_TAB, MOD_WIN)),
            MAKELONG(IDHK_PREV_TASK,      MAKEWORD(VK_TAB, MOD_WIN|MOD_SHIFT)),
            MAKELONG(IDHK_SYS_PROPERTIES, MAKEWORD(VK_PAUSE, MOD_WIN)),
            MAKELONG(IDHK_DESKTOP,        MAKEWORD('D', MOD_WIN)),
            MAKELONG(IDHK_PAGER,          MAKEWORD('B', MOD_WIN)),
            MAKELONG(IDHK_QUICK_SETTINGS, MAKEWORD('A', MOD_WIN)),
            MAKELONG(IDHK_SETTINGS,       MAKEWORD('I', MOD_WIN)),
            MAKELONG(IDHK_ACCESSIBILITY,  MAKEWORD('U', MOD_WIN)),
            MAKELONG(IDHK_SCREENSHOT,     MAKEWORD(VK_SNAPSHOT, MOD_WIN)),
        };
        static const UINT taskmods[] =
        {
            MOD_WIN, MOD_WIN | MOD_SHIFT, MOD_WIN | MOD_CONTROL, MOD_WIN | MOD_ALT,
            MOD_WIN | MOD_CONTROL | MOD_SHIFT,
        };
        if (!SHRestricted(REST_NOWINKEYS))
        {
            for (UINT i = 0; i < _countof(winkeys); ++i)
            {
                UINT mod = HIBYTE(HIWORD(winkeys[i])), key = LOBYTE(HIWORD(winkeys[i]));
                RegisterHotKey(m_hWnd, LOWORD(winkeys[i]), mod, key);
            }
            for (UINT i = 0; i < _countof(taskmods); ++i)
            {
                for (UINT key = '0'; key <= '9'; ++key)
                    RegisterHotKey(m_hWnd, IDHK_ACTIVATE_TASK, taskmods[i], key);
            }
        }

        PostMessage(TWM_UPDATESECONDARYTRAYS, 0, 0);
        return TRUE;
    }

    /* "Show my taskbar on all displays" */
    static BOOL MultiMonitorTaskbarsEnabled()
    {
        DWORD Value = 1, Size = sizeof(Value);

        if (SHGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                        L"MMTaskbarEnabled", NULL, &Value, &Size) != ERROR_SUCCESS)
        {
            return TRUE;
        }
        return Value != 0;
    }

    VOID DestroySecondaryTrays()
    {
        for (UINT i = 0; i < m_SecondaryTrayCount; ++i)
        {
            ATLASSERT(m_SecondaryTrays[i] != NULL);
            m_SecondaryTrays[i]->Close(TRUE);
            m_SecondaryTrays[i]->Release();
            m_SecondaryTrays[i] = NULL;
        }
        m_SecondaryTrayCount = 0;
    }

    LONG GetSecondaryTrayThickness()
    {
        LONG Thickness = IsPosHorizontal() ? m_TraySize.cy : m_TraySize.cx;

        return Thickness > 0 ? Thickness : GetDefaultTrayHeight();
    }

    BOOL HasSecondaryTrayOn(const RECT *prcMonitor)
    {
        for (UINT i = 0; i < m_SecondaryTrayCount; ++i)
        {
            ATLASSERT(m_SecondaryTrays[i] != NULL);
            if (m_SecondaryTrays[i]->IsOn(prcMonitor))
                return TRUE;
        }
        return FALSE;
    }

    /* A taskbar stays while its display does, so the display's work area never drops it */
    VOID CloseMovedSecondaryTrays(BOOL bShown)
    {
        CComObject<CSecondaryTrayWindow> *Moved[TRAY_MAX_SECONDARY];
        MONITORINFO miMain = { sizeof(miMain) };
        LONG Thickness = GetSecondaryTrayThickness();
        UINT i, Kept = 0, MovedCount = 0;

        ATLASSERT(m_SecondaryTrayCount <= TRAY_MAX_SECONDARY);
        for (i = 0; i < m_SecondaryTrayCount; ++i)
        {
            ATLASSERT(m_SecondaryTrays[i] != NULL);
            if (bShown && GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &miMain) &&
                m_SecondaryTrays[i]->StaysOnItsDisplay(&miMain.rcMonitor, m_Position, Thickness))
                m_SecondaryTrays[Kept++] = m_SecondaryTrays[i];
            else
                Moved[MovedCount++] = m_SecondaryTrays[i];
        }
        ATLASSERT(Kept + MovedCount == m_SecondaryTrayCount);
        for (i = Kept; i < m_SecondaryTrayCount; ++i)
            m_SecondaryTrays[i] = NULL;
        m_SecondaryTrayCount = Kept;
        for (i = 0; i < MovedCount; ++i)
        {
            Moved[i]->Close(!bShown);
            Moved[i]->Release();
        }
        for (i = 0; i < m_SecondaryTrayCount; ++i)
            m_SecondaryTrays[i]->Follow(&g_TaskbarSettings);
    }

    BOOL AddSecondaryTray(HMONITOR hMonitor)
    {
        MONITORINFO mi = { sizeof(mi) }, miMain = { sizeof(miMain) };
        HMONITOR hMainMonitor = MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST);
        CComObject<CSecondaryTrayWindow> *Tray = NULL;

        if (m_SecondaryTrayCount == TRAY_MAX_SECONDARY)
            return FALSE;
        if (hMonitor == hMainMonitor || !GetMonitorInfoW(hMonitor, &mi) || !GetMonitorInfoW(hMainMonitor, &miMain) ||
            EqualRect(&mi.rcMonitor, &miMain.rcMonitor) || HasSecondaryTrayOn(&mi.rcMonitor))
        {
            return TRUE;
        }
        if (FAILED_UNEXPECTEDLY(CComObject<CSecondaryTrayWindow>::CreateInstance(&Tray)))
            return TRUE;
        Tray->AddRef();
        if (FAILED_UNEXPECTEDLY(Tray->Initialize(this, &mi.rcMonitor, m_Position, GetSecondaryTrayThickness())))
        {
            Tray->Close(FALSE);
            Tray->Release();
            return TRUE;
        }
        m_SecondaryTrays[m_SecondaryTrayCount++] = Tray;
        Tray->Follow(&g_TaskbarSettings);
        return TRUE;
    }

    static BOOL CALLBACK AddSecondaryTrayProc(HMONITOR hMonitor, HDC hdc, LPRECT prcMonitor, LPARAM lParam)
    {
        return reinterpret_cast<CTrayWindow *>(lParam)->AddSecondaryTray(hMonitor);
    }

    VOID UpdateSecondaryTrays()
    {
        /* Creating a tray broadcasts the new work area, which lets the next display change in:
         * that change only marks the trays stale, and the running update builds them again */
        if (m_SecondaryTraysUpdating)
        {
            m_SecondaryTraysStale = TRUE;
            return;
        }
        m_SecondaryTraysUpdating = TRUE;
        do
        {
            BOOL bShown = MultiMonitorTaskbarsEnabled();

            m_SecondaryTraysStale = FALSE;
            CloseMovedSecondaryTrays(bShown);
            if (bShown)
                EnumDisplayMonitors(NULL, NULL, AddSecondaryTrayProc, reinterpret_cast<LPARAM>(this));
            ::SendMessageW(m_TaskSwitch, TSWM_REFRESHPLACES, 0, 0);
            for (UINT i = 0; i < m_SecondaryTrayCount; ++i)
                m_SecondaryTrays[i]->RefreshTaskPlaces();
        } while (m_SecondaryTraysStale);
        m_SecondaryTraysUpdating = FALSE;
    }

    LRESULT OnUpdateSecondaryTrays(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        UpdateSecondaryTrays();
        return 0;
    }

    LRESULT OnDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HookDockSolid(FALSE);
        DestroySecondaryTrays();
        TrayFlyouts_Destroy();
        StartMenu2_Destroy();
        if (m_PlasmaStyle && ShellThemeEngine())
            ShellThemeEngine()->CloseStyle(m_PlasmaStyle);
        m_PlasmaStyle = NULL;
        return 0;
    }

    LRESULT OnEndSession(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (wParam)
            SaveState();
        return 0;
    }

    LRESULT OnThemeChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_Theme)
            CloseThemeData(m_Theme);

        m_Theme = OpenThemeData(m_hWnd, L"TaskBar");
        ReloadPlasmaStyle();
        if (m_StartButton.m_hWnd)
        {
            m_StartButton.SendMessage(WM_THEMECHANGED, 0, 0);
            SelectStartMenu();
        }
        /*
         * Theme changes are broadcast from another process.  A posted tray
         * relayout can therefore run before that broadcaster reaches our
         * child windows.  Refresh every child that participates in layout
         * synchronously so that the rebar sees the new borders, row metrics,
         * and notification-area margins when it is asked to resize.
         */
        if (m_Rebar)
            ::SendMessageW(m_Rebar, WM_THEMECHANGED, wParam, lParam);
        if (m_TaskSwitch)
            ::SendMessageW(m_TaskSwitch, WM_THEMECHANGED, wParam, lParam);
        if (m_TrayNotify)
            ::SendMessageW(m_TrayNotify, WM_THEMECHANGED, wParam, lParam);
        if (!m_Theme)
            UpdateFonts();

        if (m_Theme)
        {
            SetWindowExStyle(m_hWnd, WS_EX_WINDOWEDGE, 0);
            SetWindowStyle(m_hWnd, WS_THICKFRAME | WS_BORDER, 0);
        }
        else
        {
            SetWindowExStyle(m_hWnd, WS_EX_WINDOWEDGE, WS_EX_WINDOWEDGE);
            SetWindowStyle(m_hWnd, WS_THICKFRAME | WS_BORDER, WS_THICKFRAME | WS_BORDER);
        }
        SetWindowPos(NULL, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
        RedrawWindow(NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE);

        /* Reflow after the frame and the task-band metrics have been updated. */
        ThemeLayoutPending = (m_Rebar && m_TaskSwitch && IsPosHorizontal());
        if (ThemeLayoutPending && GetPropW(GetDesktopWindow(), DWM_PROP_COMPOSITION_HOLD))
            OnThemeRelayout(WM_APP_THEME_RELAYOUT, 0, 0, bHandled);
        else if (ThemeLayoutPending)
            PostMessage(WM_APP_THEME_RELAYOUT, 0, 0);
        else
            PostMessage(WM_SIZE, SIZE_RESTORED, 0);

        return TRUE;
    }

    LRESULT OnSettingChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (lParam && lstrcmpiW((LPCWSTR)lParam, L"ImmersiveColorSet") == 0)
            OnThemeChanged(WM_THEMECHANGED, 0, 0, bHandled);

        if (wParam == SPI_SETDESKWALLPAPER)
        {
            RetargetDockLuma();
            ShellPublishDesktopEffects();
        }

        if (wParam == SPI_SETNONCLIENTMETRICS)
        {
            SendMessage(m_TrayNotify, uMsg, wParam, lParam);
            SendMessage(m_TaskSwitch, uMsg, wParam, lParam);
            UpdateFonts();
            AlignControls(NULL);
            CheckTrayWndPosition();
        }

        if (lParam && lstrcmpiW((LPCWSTR)lParam, L"TraySettings") == 0)
        {
            TaskbarSettings newSettings = g_TaskbarSettings;
            if (newSettings.Load())
            {
                SendMessageW(TWM_SETTINGSCHANGED, 0, (LPARAM)&newSettings);
                g_TaskbarSettings = newSettings;
                g_TaskbarSettings.Save();
            }
            UpdateSecondaryTrays();
        }

        if (m_StartMenuPopup && lstrcmpiW((LPCWSTR)lParam, L"TraySettings") == 0)
        {
            HideStartMenu();

            HBITMAP hbmBanner = LoadBitmapW(hExplorerInstance, MAKEINTRESOURCEW(IDB_STARTMENU));
#if 1 // FIXME: Please re-use the start menu
            /* Re-create the start menu */
            m_StartMenuBand.Release();
            m_StartMenuPopup = CreateStartMenu(this, &m_StartMenuBand, hbmBanner,
                                               g_TaskbarSettings.sr.SmSmallIcons);
            FIXME("Use UpdateStartMenu\n");
#else
            // Update the start menu
            UpdateStartMenu(m_StartMenuPopup, hbmBanner, g_TaskbarSettings.sr.SmSmallIcons, TRUE);
            HandleCommand(TRAYCMD_RELOAD_STARTMENUCFG);
#endif
        }

        return 0;
    }

    LRESULT OnEraseBackground(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HDC hdc = (HDC) wParam;

        if (DrawPlasmaBackground(hdc))
            return 1;
        if (!m_Theme)
        {
            bHandled = FALSE;
            return 0;
        }

        return EraseBackgroundWithTheme(hdc);
    }

    LRESULT OnDisplayChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        /* Setting a work area waits on every window and takes the next display change in: that one is handled after */
        if (m_DisplayChanging)
        {
            m_DisplayChangePending = TRUE;
            return TRUE;
        }
        m_DisplayChanging = TRUE;
        do
        {
            m_DisplayChangePending = FALSE;

            /* Refresh workareas */
            RecomputeAllWorkareas();

            /* Load the saved tray window settings */
            RegLoadSettings();

            /* Move the tray window to the right position and resize it if necessary */
            CheckTrayWndPosition();

            UpdateSecondaryTrays();

            /* The windows were placed while the work areas were changing */
            EnumWindows(RefitZoomedProc, 0);
        } while (m_DisplayChangePending);
        m_DisplayChanging = FALSE;
        return TRUE;
    }

    LRESULT OnCopyData(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        PCOPYDATASTRUCT pCopyData = (PCOPYDATASTRUCT)lParam;
        if (!pCopyData)
            return FALSE;

        switch (pCopyData->dwData)
        {
            case TABDMC_APPBAR:
                return OnAppBarMessage(pCopyData);
            case TABDMC_NOTIFY:
            case TABDMC_LOADINPROC:
            case TABDMC_NOTIFY_GETRECT:
                return ::SendMessageW(m_TrayNotify, uMsg, wParam, lParam);
            case SHELL_TOAST_SHOW:
            case SHELL_TOAST_CLOSE:
                return PlasmaToast_CopyData(m_hWnd, (HWND)wParam, pCopyData);
        }
        return FALSE;
    }

    // We have to draw non-client area because the 'Show Desktop' button is beyond client area.
    void DrawShowDesktopButton()
    {
        if (!m_pShowDesktopButton || !m_pShowDesktopButton->IsWindow())
            return;
        ::RedrawWindow(m_TrayNotify, NULL, NULL, RDW_INVALIDATE | RDW_ERASENOW | RDW_UPDATENOW);
    }

    LRESULT OnNcPaint(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        DefWindowProc(uMsg, wParam, lParam);
        bHandled = TRUE;

        if (!m_Theme || g_TaskbarSettings.bLock)
        {
            DrawShowDesktopButton(); // We have to draw non-client area
            return 0;
        }

        DrawSizerWithTheme((HRGN) wParam);
        DrawShowDesktopButton(); // We have to draw non-client area
        return 0;
    }

    LRESULT OnCtlColorBtn(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        SetBkMode((HDC) wParam, TRANSPARENT);
        return (LRESULT) GetStockObject(HOLLOW_BRUSH);
    }

    LRESULT OnSysColorChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return SendMessageW(m_Rebar, uMsg, wParam, lParam);
    }

    LRESULT OnTimeChange(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_TrayNotify)
            ::SendMessageW(m_TrayNotify, uMsg, wParam, lParam);
        return 0;
    }

    LRESULT OnNcHitTest(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcClient;
        POINT pt;

        if (g_TaskbarSettings.bLock)
        {
            /* The user may not be able to resize the tray window.
            Pretend like the window is not sizeable when the user
            clicks on the border. */
            return HTBORDER;
        }

        SetLastError(ERROR_SUCCESS);
        if (GetClientRect(&rcClient) &&
            (MapWindowPoints(NULL, (LPPOINT) &rcClient, 2) != 0 || GetLastError() == ERROR_SUCCESS))
        {
            pt.x = GET_X_LPARAM(lParam);
            pt.y = GET_Y_LPARAM(lParam);

            if (m_pShowDesktopButton && ::IsWindow(m_pShowDesktopButton->m_hWnd) && m_pShowDesktopButton->PtInButton(&pt))
                return HTBORDER;

            if (PtInRect(&rcClient, pt))
            {
                /* The user is trying to drag the tray window */
                return HTCAPTION;
            }

            /* Depending on the position of the tray window, allow only
            changing the border next to the monitor working area */
            switch (m_Position)
            {
            case ABE_TOP:
                if (pt.y > rcClient.bottom)
                    return HTBOTTOM;
                break;
            case ABE_LEFT:
                if (pt.x > rcClient.right)
                    return HTRIGHT;
                break;
            case ABE_RIGHT:
                if (pt.x < rcClient.left)
                    return HTLEFT;
                break;
            case ABE_BOTTOM:
            default:
                if (pt.y < rcClient.top)
                    return HTTOP;
                break;
            }
        }
        return HTBORDER;
    }

    LRESULT OnMoving(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT ptCursor;
        PRECT pRect = (PRECT) lParam;

        /* We need to ensure that an application can not accidently
        move the tray window (using SetWindowPos). However, we still
        need to be able to move the window in case the user wants to
        drag the tray window to another position or in case the user
        wants to resize the tray window. */
        if (!g_TaskbarSettings.bLock && GetCursorPos(&ptCursor))
        {
            IsDragging = TRUE;
            m_DraggingPosition = GetDraggingRectFromPt(ptCursor, pRect, &m_DraggingMonitor);
        }
        else
        {
            *pRect = m_TrayRects[m_Position];
        }
        return TRUE;
    }

    LRESULT OnSizing(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        PRECT pRect = (PRECT) lParam;

        if (!g_TaskbarSettings.bLock)
        {
            FitToRebar(pRect);
        }
        else
        {
            *pRect = m_TrayRects[m_Position];
        }
        return TRUE;
    }

    LRESULT OnWindowPosChanging(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        ChangingWinPos((LPWINDOWPOS) lParam);
        return TRUE;
    }

    LRESULT OnSize(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcClient;
        if (wParam == SIZE_RESTORED && lParam == 0)
        {
            ResizeWorkArea();
            /* Clip the tray window on multi monitor systems so the edges can't
            overlap into another monitor */
            ApplyClipping(TRUE);

            if (!GetClientRect(&rcClient))
            {
                return FALSE;
            }
        }
        else
        {
            rcClient.left = rcClient.top = 0;
            rcClient.right = LOWORD(lParam);
            rcClient.bottom = HIWORD(lParam);
        }

        AlignControls(&rcClient);
        return TRUE;
    }

    LRESULT OnEnterSizeMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        InSizeMove = TRUE;
        IsDragging = FALSE;
        if (!g_TaskbarSettings.bLock)
        {
            /* Remove the clipping on multi monitor systems while dragging around */
            ApplyClipping(FALSE);
        }
        m_PreviousMonitor = m_Monitor;
        return TRUE;
    }

    LRESULT OnExitSizeMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        InSizeMove = FALSE;
        if (!g_TaskbarSettings.bLock)
        {
            FitToRebar(&m_TrayRects[m_Position]);

            /* Apply clipping */
            PostMessage(WM_SIZE, SIZE_RESTORED, 0);
        }
        return TRUE;
    }

    LRESULT OnSysChar(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        switch (wParam)
        {
        case TEXT(' '):
        {
            /* The user pressed Alt+Space, this usually brings up the system menu of a window.
            The tray window needs to handle this specially, since it normally doesn't have
            a system menu. */

            static const UINT uidDisableItem [] = {
                SC_RESTORE,
                SC_MOVE,
                SC_SIZE,
                SC_MAXIMIZE,
                SC_MINIMIZE,
            };
            HMENU hSysMenu;
            UINT i, uId;

            /* temporarily enable the system menu */
            SetWindowStyle(m_hWnd, WS_SYSMENU, WS_SYSMENU);

            hSysMenu = GetSystemMenu(FALSE);
            if (hSysMenu != NULL)
            {
                /* Disable all items that are not relevant */
                for (i = 0; i < _countof(uidDisableItem); i++)
                {
                    EnableMenuItem(hSysMenu,
                                   uidDisableItem[i],
                                   MF_BYCOMMAND | MF_GRAYED);
                }

                EnableMenuItem(hSysMenu,
                               SC_CLOSE,
                               MF_BYCOMMAND |
                               (SHRestricted(REST_NOCLOSE) ? MF_GRAYED : MF_ENABLED));

                /* Display the system menu */
                uId = TrackMenu(
                    hSysMenu,
                    NULL,
                    m_StartButton.m_hWnd,
                    m_Position != ABE_TOP,
                    FALSE);
                if (uId != 0)
                {
                    SendMessage(m_hWnd, WM_SYSCOMMAND, (WPARAM) uId, 0);
                }
            }

            /* revert the system menu window style */
            SetWindowStyle(m_hWnd, WS_SYSMENU, 0);
            break;
        }

        default:
            bHandled = FALSE;
        }
        return TRUE;
    }

    BOOL IsPointWithinStartButton(LPPOINT ppt, LPRECT prcStartBtn, PWINDOWINFO pwi)
    {
        if (!ppt || !prcStartBtn || !pwi)
            return FALSE;

        switch (m_Position)
        {
            case ABE_TOP:
            case ABE_LEFT:
            {
                if (ppt->x > prcStartBtn->right || ppt->y > prcStartBtn->bottom)
                    return FALSE;
                break;
            }
            case ABE_RIGHT:
            {
                if (ppt->x < prcStartBtn->left || ppt->y > prcStartBtn->bottom)
                    return FALSE;

                if (prcStartBtn->right + (int)pwi->cxWindowBorders * 2 + 1 < pwi->rcWindow.right &&
                    ppt->x > prcStartBtn->right)
                {
                    return FALSE;
                }
                break;
            }
            case ABE_BOTTOM:
            {
                if (ppt->x > prcStartBtn->right || ppt->y < prcStartBtn->top)
                    return FALSE;

                if (prcStartBtn->bottom + (int)pwi->cyWindowBorders * 2 + 1 < pwi->rcWindow.bottom &&
                    ppt->y > prcStartBtn->bottom)
                {
                    return FALSE;
                }

                break;
            }
        }
        return TRUE;
    }

    BOOL IsPointWithinShowDesktopButton(LPPOINT ppt, LPRECT prcShowDesktopBtn, PWINDOWINFO pwi)
    {
        if (!ppt || !prcShowDesktopBtn)
            return FALSE;
        UNREFERENCED_PARAMETER(pwi);

        switch (m_Position)
        {
            case ABE_LEFT:
                return !(ppt->x > prcShowDesktopBtn->right || ppt->y < prcShowDesktopBtn->top);
            case ABE_TOP:
                return !(ppt->x < prcShowDesktopBtn->left || ppt->y > prcShowDesktopBtn->bottom);
            case ABE_RIGHT:
                return !(ppt->x < prcShowDesktopBtn->left || ppt->y < prcShowDesktopBtn->top);
            case ABE_BOTTOM:
                return !(ppt->x < prcShowDesktopBtn->left || ppt->y < prcShowDesktopBtn->top);
        }
        return FALSE;
    }

    /**
     * This handler implements the trick that makes the start button to
     * get pressed when the user clicked left or below the button.
     */
    LRESULT OnNcLButtonDown(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        POINT pt = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        WINDOWINFO wi = {sizeof(WINDOWINFO)};

        bHandled = FALSE;

        RECT rcStartBtn;
        m_StartButton.GetWindowRect(&rcStartBtn);
        GetWindowInfo(m_hWnd, &wi);

        if (IsPointWithinStartButton(&pt, &rcStartBtn, &wi))
        {
            bHandled = TRUE;
            PopupStartMenu();
            return 0;
        }

        if (m_pShowDesktopButton && m_pShowDesktopButton->PtInButton(&pt))
            m_pShowDesktopButton->OnLButtonDown(WM_LBUTTONDOWN, 0, 0, bHandled);

        return 0;
    }

    LRESULT OnNcRButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        /* We want the user to be able to get a context menu even on the nonclient
        area (including the sizing border)! */
        uMsg = WM_CONTEXTMENU;
        wParam = (WPARAM) m_hWnd;

        return OnContextMenu(uMsg, wParam, lParam, bHandled);
    }

    LRESULT OnContextMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        LRESULT Ret = FALSE;
        POINT pt, *ppt = NULL;
        HWND hWndExclude = NULL;

        /* Check if the administrator has forbidden access to context menus */
        if (SHRestricted(REST_NOTRAYCONTEXTMENU))
            return FALSE;

        pt.x = (SHORT) LOWORD(lParam);
        pt.y = (SHORT) HIWORD(lParam);

        if (pt.x != -1 || pt.y != -1)
            ppt = &pt;
        else
            hWndExclude = m_StartButton.m_hWnd;

        if ((HWND) wParam == m_StartButton.m_hWnd)
        {
            /* Make sure we can't track the context menu if the start
            menu is currently being shown */
            if (!(m_StartButton.SendMessage(BM_GETSTATE, 0, 0) & BST_PUSHED))
            {
                CComPtr<IContextMenu> ctxMenu;
                CStartMenuBtnCtxMenu_CreateInstance(this, m_hWnd, &ctxMenu);
                TrackCtxMenu(ctxMenu, ppt, hWndExclude, m_Position == ABE_BOTTOM, this);
            }
        }
        else
        {
            /* See if the context menu should be handled by the task band site */
            if (ppt != NULL && m_TrayBandSite != NULL)
            {
                HWND hWndAtPt;
                POINT ptClient = *ppt;

                /* Convert the coordinates to client-coordinates */
                ::MapWindowPoints(NULL, m_hWnd, &ptClient, 1);

                hWndAtPt = ChildWindowFromPoint(ptClient);
                if (hWndAtPt != NULL &&
                    (hWndAtPt == m_Rebar || ::IsChild(m_Rebar, hWndAtPt)))
                {
                    /* Check if the user clicked on the task switch window */
                    ptClient = *ppt;
                    ::MapWindowPoints(NULL, m_Rebar, &ptClient, 1);

                    hWndAtPt = ::ChildWindowFromPointEx(m_Rebar, ptClient, CWP_SKIPINVISIBLE | CWP_SKIPDISABLED);
                    if (hWndAtPt == m_TaskSwitch)
                        goto HandleTrayContextMenu;

                    /* Forward the message to the task band site */
                    m_TrayBandSite->ProcessMessage(m_hWnd, uMsg, wParam, lParam, &Ret);
                }
                else
                    goto HandleTrayContextMenu;
            }
            else
            {
HandleTrayContextMenu:
                /* Tray the default tray window context menu */
                TrackCtxMenu(this, ppt, NULL, FALSE, this);
            }
        }
        return Ret;
    }

    LRESULT OnNotify(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        LRESULT Ret = FALSE;
        /* FIXME: We can't check with IsChild whether the hwnd is somewhere inside
        the rebar control! But we shouldn't forward messages that the band
        site doesn't handle, such as other controls (start button, tray window) */

        HRESULT hr = E_FAIL;

        if (m_TrayBandSite)
        {
            hr = m_TrayBandSite->ProcessMessage(m_hWnd, uMsg, wParam, lParam, &Ret);
            if (SUCCEEDED(hr))
                return Ret;
        }

        if (m_TrayBandSite == NULL || FAILED(hr))
        {
            const NMHDR *nmh = (const NMHDR *) lParam;

            if (nmh->hwndFrom == m_TrayNotify)
            {
                switch (nmh->code)
                {
                case NTNWM_REALIGN:
                    /* Cause all controls to be aligned, at once unless a layout is under way */
                    if (m_Realigning)
                    {
                        PostMessage(WM_SIZE, SIZE_RESTORED, 0);
                        break;
                    }
                    m_Realigning = TRUE;
                    SendMessage(WM_SIZE, SIZE_RESTORED, 0);
                    m_Realigning = FALSE;
                    break;
                }
            }
        }
        return Ret;
    }

    LRESULT OnNcLButtonDblClick(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        /* Let the clock handle the double-click */
        ::SendMessageW(m_TrayNotify, uMsg, wParam, lParam);

        /* We "handle" this message so users can't cause a weird maximize/restore
        window animation when double-clicking the tray window! */
        return TRUE;
    }

    LRESULT OnNcLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_pShowDesktopButton && m_pShowDesktopButton->m_bPressed) // Did you click the button?
        {
            m_pShowDesktopButton->Click();
            m_pShowDesktopButton->OnLButtonUp(WM_LBUTTONUP, 0, 0, bHandled);
            bHandled = TRUE;
        }

        return FALSE;
    }

    LRESULT OnLButtonUp(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_pShowDesktopButton)
            m_pShowDesktopButton->OnLButtonUp(uMsg, wParam, lParam, bHandled);
        return FALSE;
    }

    LRESULT OnAppTrayDestroy(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        DestroyWindow();
        return TRUE;
    }

    LRESULT OnOpenStartMenu(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (m_StartMenuPopup == NULL)
        {
            if (StartMenu2_IsVisible())
                HideStartMenu();
            else
                PopupStartMenu(StartAnchorFor(wParam), wParam != 0);
            return TRUE;
        }

        HWND hwndStartMenu;
        HRESULT hr = IUnknown_GetWindow(m_StartMenuPopup, &hwndStartMenu);
        if (FAILED_UNEXPECTEDLY(hr))
            return FALSE;

        /* The click that dismissed the menu must not open it again */
        if (wParam && m_StartMenuDismissed && (LONG)lParam == m_StartMenuDismissTime)
            return TRUE;

        if (::IsWindowVisible(hwndStartMenu))
            HideStartMenu();
        else
            PopupStartMenu(StartAnchorFor(wParam));

        return TRUE;
    }

    LRESULT OnShowVolumeFlyout(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcAnchor;
        if (!m_TrayNotify)
            return FALSE;
        ::GetWindowRect(m_TrayNotify, &rcAnchor);
        if (wParam == 1)
            TrayMixer_Open(&rcAnchor);
        else
        {
            WORD state = HIWORD(lParam);
            if (state & 0x8000)
                TrayVolume_SetCachedState((int)LOWORD(lParam), (state & 1) != 0);
            TrayVolume_Toggle(m_hWnd, &rcAnchor);
        }
        return TRUE;
    }

    LRESULT OnShowNetworkFlyout(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcAnchor;
        if (!m_TrayNotify)
            return FALSE;
        ::GetWindowRect(m_TrayNotify, &rcAnchor);
        TrayNetwork_Toggle(m_hWnd, &rcAnchor);
        return TRUE;
    }

    LRESULT OnShowBluetoothFlyout(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcAnchor;
        if (!m_TrayNotify)
            return FALSE;
        ::GetWindowRect(m_TrayNotify, &rcAnchor);
        TrayBluetooth_Toggle(m_hWnd, &rcAnchor);
        return TRUE;
    }

    LRESULT OnShowPowerFlyout(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcAnchor;
        if (!m_TrayNotify)
            return FALSE;
        ::GetWindowRect(m_TrayNotify, &rcAnchor);
        TrayPower_Toggle(m_hWnd, &rcAnchor);
        return TRUE;
    }

    LRESULT OnShowCalendarFlyout(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT rcAnchor;
        HWND hwndClock;
        if (!m_TrayNotify)
            return FALSE;
        hwndClock = FindWindowExW(m_TrayNotify, NULL, L"TrayClockWClass", NULL);
        if (!hwndClock)
            return FALSE;
        ::GetWindowRect(hwndClock, &rcAnchor);
        TrayCalendar_Toggle(hwndClock, &rcAnchor);
        return TRUE;
    }

    LRESULT OnDoExitWindows(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        /*
         * TWM_DOEXITWINDOWS is send by the CDesktopBrowser to us
         * to show the shutdown dialog. Also a WM_CLOSE message sent
         * by apps should show the dialog.
         */
        return DoExitWindows();
    }

    LRESULT OnSysCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (wParam == SC_CLOSE)
        {
            return DoExitWindows();
        }

        bHandled = FALSE;
        return TRUE;
    }

    LRESULT OnGetTaskSwitch(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        bHandled = TRUE;
        return (LRESULT)m_TaskSwitch;
    }

    // TWM_SETZORDER
    LRESULT OnSetZOrder(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        const UINT Flags = SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE;
        BOOL bMoved = ::SetWindowPos(m_hWnd, (HWND)wParam, 0, 0, 0, 0, Flags);
        HWND hwndAfter = (HWND)wParam;

        /* The panel goes right above the taskbar, never below it */
        if (hwndAfter == HWND_BOTTOM)
            hwndAfter = ::GetWindow(m_hWnd, GW_HWNDPREV);
        if (m_TrayPanel.m_hWnd && hwndAfter != m_TrayPanel.m_hWnd)
            m_TrayPanel.SetWindowPos(hwndAfter, 0, 0, 0, 0, Flags);
        if (m_Scrim.m_hWnd && m_Scrim.IsWindowVisible())
            m_Scrim.SetWindowPos(m_hWnd, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        return bMoved;
    }

    STDMETHODIMP NotifyFullScreenToAppBars(HMONITOR hMonitor, BOOL bFullOpening) override
    {
        OnAppBarNotifyAll(hMonitor, NULL, ABN_FULLSCREENAPP, bFullOpening);
        return S_OK;
    }

    LRESULT OnHotkey(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        if (wParam == IDHK_ACTIVATE_TASK)
        {
            UINT key = HIWORD(lParam);
            UINT index = (key == '0') ? 9 : key - '1';
            if (key < '0' || key > '9' || !m_TaskSwitch)
                return 0;
            HideStartMenu();
            ::SendMessageW(m_TaskSwitch, TSWM_ACTIVATETASKINDEX,
                           MAKEWPARAM(index, LOWORD(lParam) & ~MOD_WIN), 0);
            return 0;
        }
        return HandleHotKey(wParam);
    }

    struct MINIMIZE_INFO
    {
        HWND hwndDesktop;
        HWND hTrayWnd;
        HWND hwndProgman;
        CSimpleArray<MINWNDPOS> *pMinimizedAll;
        BOOL bShowDesktop;
    };

    static BOOL IsDialog(HWND hwnd)
    {
        WCHAR szClass[32];
        GetClassNameW(hwnd, szClass, _countof(szClass));
        return wcscmp(szClass, L"#32770") == 0;
    }

    static BOOL CALLBACK MinimizeWindowsProc(HWND hwnd, LPARAM lParam)
    {
        MINIMIZE_INFO *info = (MINIMIZE_INFO *)lParam;
        if (hwnd == info->hwndDesktop || hwnd == info->hTrayWnd || hwnd == info->hwndProgman)
            return TRUE; // Ignore special windows

        if (!info->bShowDesktop)
        {
            if (!::IsWindowEnabled(hwnd) || IsDialog(hwnd))
                return TRUE;
            HWND hwndOwner = ::GetWindow(hwnd, GW_OWNER);
            if (hwndOwner && !::IsWindowEnabled(hwndOwner))
                return TRUE;
        }

        if (ShouldMinimize(hwnd))
        {
            MINWNDPOS mwp = { hwnd, { sizeof(mwp.wndpl) } };
            if (::GetWindowPlacement(hwnd, &mwp.wndpl) && // Save the position and status
                ::ShowWindowAsync(hwnd, SW_SHOWMINNOACTIVE)) // Minimize
            {
                info->pMinimizedAll->Add(mwp);
            }
        }

        return TRUE;
    }

    VOID MinimizeAll(BOOL bShowDesktop = FALSE)
    {
        MINIMIZE_INFO info;
        info.hwndDesktop = GetDesktopWindow();;
        info.hTrayWnd = FindWindowW(L"Shell_TrayWnd", NULL);
        info.hwndProgman = FindWindowW(L"Progman", NULL);
        info.pMinimizedAll = &g_MinimizedAll;
        info.bShowDesktop = bShowDesktop;
        EnumWindows(MinimizeWindowsProc, (LPARAM)&info);

        ::SetForegroundWindow(m_DesktopWnd);
        ::SetFocus(m_DesktopWnd);
    }

    VOID RaiseDesktop(BOOL bRaise, BOOL bRestore)
    {
        if (!m_DesktopWnd || m_DesktopRaising || bRaise == m_DesktopRaised)
            return;

        m_DesktopRaising = TRUE;
        m_ActivatedWhileRaising = NULL;
        if (bRaise)
        {
            m_RaiseForeground = ::GetForegroundWindow();
            g_MinimizedAll.RemoveAll();
            MinimizeAll(TRUE);
        }
        else
        {
            if (bRestore)
            {
                RestoreMinimized();
                ::SetForegroundWindow(m_RaiseForeground);
            }
            g_MinimizedAll.RemoveAll();
            m_RaiseForeground = NULL;
        }

        if (!::PostMessageW(m_DesktopWnd, WM_PROGMAN_RAISEDESKTOP, (WPARAM)m_hWnd, !bRaise))
            m_DesktopRaising = FALSE;
    }

    VOID ShowDesktop()
    {
        RaiseDesktop(TRUE, FALSE);
    }

    LRESULT OnDesktopState(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        BOOL bAgain = m_ToggleDesktopAgain;

        m_DesktopRaised = !(lParam & 1);
        m_DesktopRaising = FALSE;
        m_ToggleDesktopAgain = FALSE;
        if (m_DesktopRaised && IsAlwaysOnTop())
            SetWindowPos(HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (bAgain)
            ToggleDesktop();
        else if (m_DesktopRaised && m_ActivatedWhileRaising && m_ActivatedWhileRaising == ::GetForegroundWindow())
            RaiseDesktop(FALSE, FALSE);
        return 0;
    }

    LRESULT OnIsDesktopRaised(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        return m_DesktopRaised;
    }

    LRESULT OnWindowActivated(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HWND hwnd = (HWND)lParam;
        HWND hwndForeground = ::GetForegroundWindow();

        if (!hwnd || hwnd == m_hWnd || hwnd == m_DesktopWnd || ShellTrayOnPanel(hwnd) || IsRaisedDesktop(hwnd))
            return 0;
        if (hwndForeground == m_DesktopWnd || (hwndForeground && IsRaisedDesktop(hwndForeground)))
            return 0;
        if (m_DesktopRaising)
        {
            m_ActivatedWhileRaising = hwnd;
            return 0;
        }
        RaiseDesktop(FALSE, FALSE);
        return 0;
    }

    VOID RestoreAll()
    {
        if (m_DesktopRaised)
            RaiseDesktop(FALSE, TRUE);
        else
            RestoreMinimized();
    }

    VOID RestoreMinimized()
    {
        for (INT i = g_MinimizedAll.GetSize() - 1; i >= 0; --i)
        {
            HWND hwnd = g_MinimizedAll[i].hwnd;
            if (::IsWindowVisible(hwnd) && ::IsIconic(hwnd))
                ::SetWindowPlacement(hwnd, &g_MinimizedAll[i].wndpl);
        }

        g_MinimizedAll.RemoveAll();
    }

    LRESULT OnCommand(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        LRESULT Ret = FALSE;

        if ((HWND) lParam == m_StartButton.m_hWnd)
        {
            return FALSE;
        }

        if (m_TrayBandSite == NULL || FAILED_UNEXPECTEDLY(m_TrayBandSite->ProcessMessage(m_hWnd, uMsg, wParam, lParam, &Ret)))
        {
            return HandleCommand(LOWORD(wParam));
        }
        return Ret;
    }

    LRESULT OnMouseMove(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        SendMessage(m_TrayNotify, uMsg, wParam, lParam);

        if (IsAutoHideState())
        {
            SetTimer(TIMER_ID_MOUSETRACK, MOUSETRACK_INTERVAL, NULL);
        }

        return TRUE;
    }

    LRESULT OnTimer(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        switch (wParam)
        {
            case TIMER_ID_MOUSETRACK:
                ProcessMouseTracking();
                break;
            case TIMER_ID_AUTOHIDE:
                ProcessAutoHide();
                break;
            case TIMER_ID_DOCKBAND:
                StepDockBand();
                break;
            case TIMER_ID_DOCKLUMA:
                SetDockLuma((double)(GetTickCount64() - m_DockLumaStart) / DOCK_LUMA_MS);
                break;
            default:
                WARN("Invalid timer ID: %u\n", (UINT)wParam);
                bHandled = FALSE;
                break;
        }
        return 0;
    }

    LRESULT OnNcActivate(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        LRESULT ret = DefWindowProc(uMsg, wParam, lParam);
        DrawShowDesktopButton(); // We have to draw non-client area
        bHandled = TRUE;
        return ret;
    }

    LRESULT OnNcCalcSize(INT code, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        RECT *rc = NULL;
        /* Ignore WM_NCCALCSIZE if we are not themed or locked */
        if(!m_Theme || g_TaskbarSettings.bLock)
        {
            bHandled = FALSE;
            return 0;
        }
        if(!wParam)
        {
            rc = (RECT*)lParam;
        }
        else
        {
            NCCALCSIZE_PARAMS *prms = (NCCALCSIZE_PARAMS*)lParam;
            if(prms->lppos->flags & SWP_NOSENDCHANGING)
            {
                bHandled = FALSE;
                return 0;
            }
            rc = &prms->rgrc[0];
        }

        AdjustSizerRect(rc, m_Position);

        return 0;
    }

    LRESULT OnInitMenuPopup(INT code, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        HMENU hMenu = (HMENU)wParam;
        if (::IsThereAnyEffectiveWindow(FALSE))
        {
            ::EnableMenuItem(hMenu, ID_SHELL_CMD_CASCADE_WND, MF_BYCOMMAND | MF_ENABLED);
            ::EnableMenuItem(hMenu, ID_SHELL_CMD_TILE_WND_H, MF_BYCOMMAND | MF_ENABLED);
            ::EnableMenuItem(hMenu, ID_SHELL_CMD_TILE_WND_V, MF_BYCOMMAND | MF_ENABLED);
            if (g_Arrangement != NONE)
            {
                CStringW strCaption((g_Arrangement == TILED) ? MAKEINTRESOURCEW(IDS_TRAYWND_UNDO_TILE)
                                                             : MAKEINTRESOURCEW(IDS_TRAYWND_UNDO_CASCADE));
                MENUITEMINFOW mii = { sizeof(mii) };
                ::GetMenuItemInfoW(hMenu, ID_SHELL_CMD_UNDO_ACTION, FALSE, &mii);
                mii.fMask = MIIM_TYPE;
                mii.fType = MFT_STRING;
                mii.dwTypeData = const_cast<LPWSTR>(&strCaption[0]);
                ::SetMenuItemInfoW(hMenu, ID_SHELL_CMD_UNDO_ACTION, FALSE, &mii);
            }
            else
            {
                ::DeleteMenu(hMenu, ID_SHELL_CMD_UNDO_ACTION, MF_BYCOMMAND);
            }
        }
        else
        {
            ::EnableMenuItem(hMenu, ID_SHELL_CMD_CASCADE_WND, MF_BYCOMMAND | MF_GRAYED);
            ::EnableMenuItem(hMenu, ID_SHELL_CMD_TILE_WND_H, MF_BYCOMMAND | MF_GRAYED);
            ::EnableMenuItem(hMenu, ID_SHELL_CMD_TILE_WND_V, MF_BYCOMMAND | MF_GRAYED);
            ::DeleteMenu(hMenu, ID_SHELL_CMD_UNDO_ACTION, MF_BYCOMMAND);
            g_Arrangement = NONE;
            g_WindowPosBackup.RemoveAll();
        }
        return 0;
    }

    // WM_ACTIVATE
    LRESULT OnActivate(INT code, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        OnAppBarActivationChange2(m_hWnd, m_Position);
        if (!wParam) // !(Activate || Minimized)
        {
            SendMessage(WM_CHANGEUISTATE, MAKELONG(UIS_SET, UISF_HIDEACCEL | UISF_HIDEFOCUS), 0);
            IUnknown_UIActivateIO(m_TrayBandSite, FALSE, NULL);
        }
        return 0;
    }

    // WM_SETFOCUS
    LRESULT OnSetFocus(INT code, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        IUnknown_UIActivateIO(m_TrayBandSite, TRUE, NULL);
        return 0;
    }

    // WM_GETMINMAXINFO
    LRESULT OnGetMinMaxInfo(INT code, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        PMINMAXINFO pInfo = (PMINMAXINFO)lParam;
        SIZE StartSize = m_StartButton.GetSize();
        pInfo->ptMinTrackSize.x = StartSize.cx + 2 * GetSystemMetrics(SM_CXFRAME);
        pInfo->ptMinTrackSize.y = StartSize.cy + 2 * GetSystemMetrics(SM_CYFRAME);
        return 0;
    }

    LRESULT OnRebarAutoSize(INT code, LPNMHDR nmhdr, BOOL& bHandled)
    {
#if 0
        LPNMRBAUTOSIZE as = (LPNMRBAUTOSIZE) nmhdr;

        if (!as->fChanged)
            return 0;

        RECT rc;
        ::GetWindowRect(m_hWnd, &rc);

        SIZE szWindow = {
            rc.right - rc.left,
            rc.bottom - rc.top };
        SIZE szTarget = {
            as->rcTarget.right - as->rcTarget.left,
            as->rcTarget.bottom - as->rcTarget.top };
        SIZE szActual = {
            as->rcActual.right - as->rcActual.left,
            as->rcActual.bottom - as->rcActual.top };

        SIZE borders = {
            szWindow.cx - szTarget.cx,
            szWindow.cy - szTarget.cx,
        };

        switch (m_Position)
        {
        case ABE_LEFT:
            szWindow.cx = szActual.cx + borders.cx;
            break;
        case ABE_TOP:
            szWindow.cy = szActual.cy + borders.cy;
            break;
        case ABE_RIGHT:
            szWindow.cx = szActual.cx + borders.cx;
            rc.left = rc.right - szWindow.cy;
            break;
        case ABE_BOTTOM:
            szWindow.cy = szActual.cy + borders.cy;
            rc.top = rc.bottom - szWindow.cy;
            break;
        }

        SetWindowPos(NULL, rc.left, rc.top, szWindow.cx, szWindow.cy, SWP_NOACTIVATE | SWP_NOZORDER);
#else
        bHandled = FALSE;
#endif
        return 0;
    }

    LRESULT OnTaskbarSettingsChanged(UINT uMsg, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
    {
        TaskbarSettings* newSettings = (TaskbarSettings*)lParam;

        /* Propagate the new settings to the children */
        ::SendMessageW(m_TaskSwitch, uMsg, wParam, lParam);
        ::SendMessageW(m_TrayNotify, uMsg, wParam, lParam);

        /* Toggle autohide */
        SetAutoHideState(newSettings->sr.AutoHide);

        /* Toggle lock state */
        Lock(newSettings->bLock);

        /* Toggle OnTop state */
        UpdateAlwaysOnTop(newSettings->sr.AlwaysOnTop);

        /* Adjust taskbar size */
        CheckTrayWndPosition();

        g_TaskbarSettings.Save();
        UpdateSecondaryTrays();
        return 0;
    }

    DECLARE_WND_CLASS_EX(L"Shell_TrayWnd", CS_DBLCLKS, COLOR_3DFACE)

    BEGIN_MSG_MAP(CTrayWindow)
        if (m_StartMenuBand != NULL)
        {
            MSG Msg;
            LRESULT lRet;

            Msg.hwnd = m_hWnd;
            Msg.message = uMsg;
            Msg.wParam = wParam;
            Msg.lParam = lParam;

            if (m_StartMenuBand->TranslateMenuMessage(&Msg, &lRet) == S_OK)
            {
                lResult = lRet;
                return TRUE;
            }

            wParam = Msg.wParam;
            lParam = Msg.lParam;
        }
        MESSAGE_HANDLER(WM_THEMECHANGED, OnThemeChanged)
        MESSAGE_HANDLER(WM_SETTINGCHANGE, OnSettingChanged)
        NOTIFY_CODE_HANDLER(RBN_AUTOSIZE, OnRebarAutoSize) // Doesn't quite work ;P
        MESSAGE_HANDLER(WM_ERASEBKGND, OnEraseBackground)
        MESSAGE_HANDLER(WM_SIZE, OnSize)
        MESSAGE_HANDLER(WM_CREATE, OnCreate)
        MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
        MESSAGE_HANDLER(WM_ENDSESSION, OnEndSession)
        MESSAGE_HANDLER(WM_NCHITTEST, OnNcHitTest)
        MESSAGE_HANDLER(WM_COMMAND, OnCommand)
        MESSAGE_HANDLER(WM_SYSCOMMAND, OnSysCommand)
        MESSAGE_HANDLER(WM_NOTIFY, OnNotify)
        MESSAGE_HANDLER(WM_CONTEXTMENU, OnContextMenu)
        MESSAGE_HANDLER(WM_TIMER, OnTimer)
        MESSAGE_HANDLER(WM_DISPLAYCHANGE, OnDisplayChange)
        MESSAGE_HANDLER(WM_COPYDATA, OnCopyData)
        MESSAGE_HANDLER(WM_NCPAINT, OnNcPaint)
        MESSAGE_HANDLER(WM_NCACTIVATE, OnNcActivate)
        MESSAGE_HANDLER(WM_CTLCOLORBTN, OnCtlColorBtn)
        MESSAGE_HANDLER(WM_SYSCOLORCHANGE, OnSysColorChange)
        MESSAGE_HANDLER(WM_TIMECHANGE, OnTimeChange)
        MESSAGE_HANDLER(WM_MOVING, OnMoving)
        MESSAGE_HANDLER(WM_SIZING, OnSizing)
        MESSAGE_HANDLER(WM_WINDOWPOSCHANGING, OnWindowPosChanging)
        MESSAGE_HANDLER(WM_ENTERSIZEMOVE, OnEnterSizeMove)
        MESSAGE_HANDLER(WM_EXITSIZEMOVE, OnExitSizeMove)
        MESSAGE_HANDLER(WM_NCLBUTTONDOWN, OnNcLButtonDown)
        MESSAGE_HANDLER(WM_SYSCHAR, OnSysChar)
        MESSAGE_HANDLER(WM_NCRBUTTONUP, OnNcRButtonUp)
        MESSAGE_HANDLER(WM_NCLBUTTONDBLCLK, OnNcLButtonDblClick)
        MESSAGE_HANDLER(WM_LBUTTONUP, OnLButtonUp)
        MESSAGE_HANDLER(WM_NCLBUTTONUP, OnNcLButtonUp)
        MESSAGE_HANDLER(WM_MOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_NCMOUSEMOVE, OnMouseMove)
        MESSAGE_HANDLER(WM_APP_TRAYDESTROY, OnAppTrayDestroy)
        MESSAGE_HANDLER(WM_APP_THEME_RELAYOUT, OnThemeRelayout)
        MESSAGE_HANDLER(TWM_DOCKCONTENTCHANGED, OnDockContentChanged)
        MESSAGE_HANDLER(TWM_GETDOCKCELL, OnGetDockCell)
        MESSAGE_HANDLER(TWM_UPDATEDOCKSOLID, OnUpdateDockSolid)
        MESSAGE_HANDLER(TWM_SETDOCKPROGRESS, OnSetDockProgress)
        MESSAGE_HANDLER(TWM_HOLDDOCKBAND, OnHoldDockBand)
        MESSAGE_HANDLER(TWM_SETDOCKLUMA, OnSetDockLuma)
        MESSAGE_HANDLER(WM_CLOSE, OnDoExitWindows)
        MESSAGE_HANDLER(WM_HOTKEY, OnHotkey)
        MESSAGE_HANDLER(WM_NCCALCSIZE, OnNcCalcSize)
        MESSAGE_HANDLER(WM_INITMENUPOPUP, OnInitMenuPopup)
        MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
        MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
        MESSAGE_HANDLER(WM_GETMINMAXINFO, OnGetMinMaxInfo)
        MESSAGE_HANDLER(TWM_SETTINGSCHANGED, OnTaskbarSettingsChanged)
        MESSAGE_HANDLER(TWM_OPENSTARTMENU, OnOpenStartMenu)
        MESSAGE_HANDLER(TWM_SHOWVOLUMEFLYOUT, OnShowVolumeFlyout)
        MESSAGE_HANDLER(TWM_SHOWNETWORKFLYOUT, OnShowNetworkFlyout)
        MESSAGE_HANDLER(TWM_SHOWBLUETOOTHFLYOUT, OnShowBluetoothFlyout)
        MESSAGE_HANDLER(TWM_SHOWCALENDARFLYOUT, OnShowCalendarFlyout)
        MESSAGE_HANDLER(TWM_SHOWPOWERFLYOUT, OnShowPowerFlyout)
        MESSAGE_HANDLER(TWM_DOEXITWINDOWS, OnDoExitWindows)
        MESSAGE_HANDLER(TWM_DESKTOPSTATE, OnDesktopState)
        MESSAGE_HANDLER(TWM_ISDESKTOPRAISED, OnIsDesktopRaised)
        MESSAGE_HANDLER(TWM_WINDOWACTIVATED, OnWindowActivated)
        MESSAGE_HANDLER(TWM_GETTASKSWITCH, OnGetTaskSwitch)
        MESSAGE_HANDLER(TWM_SETZORDER, OnSetZOrder)
        MESSAGE_HANDLER(TWM_UPDATESECONDARYTRAYS, OnUpdateSecondaryTrays)
    ALT_MSG_MAP(1)
    END_MSG_MAP()

    /*****************************************************************************/

    VOID TrayProcessMessages()
    {
        MSG Msg;

        /* FIXME: We should keep a reference here... */

        while (PeekMessage(&Msg, NULL, 0, 0, PM_REMOVE))
        {
            if (Msg.message == WM_QUIT)
                break;
            ShellNotePress(&Msg);

            if (m_StartMenuBand == NULL ||
                m_StartMenuBand->IsMenuMessage(&Msg) != S_OK)
            {
                TranslateMessage(&Msg);
                DispatchMessage(&Msg);
            }
        }
    }

    VOID TrayMessageLoop()
    {
        MSG Msg;
        BOOL Ret;

        /* FIXME: We should keep a reference here... */

        while (true)
        {
            Ret = GetMessage(&Msg, NULL, 0, 0);

            if (!Ret || Ret == -1)
                break;
            ShellNotePress(&Msg);

            if (m_StartMenuBand == NULL ||
                m_StartMenuBand->IsMenuMessage(&Msg) != S_OK)
            {
                TranslateMessage(&Msg);
                DispatchMessage(&Msg);
            }
        }
    }

    /*
     * IShellDesktopTray
     *
     * NOTE: this is a very windows-specific COM interface used by SHCreateDesktop()!
     *       These are the calls I observed, it may be wrong/incomplete/buggy!!!
     *       The reason we implement it is because we have to use SHCreateDesktop() so
     *       that the shell provides the desktop window and all the features that come
     *       with it (especially positioning of desktop icons)
     */

    STDMETHODIMP_(ULONG)
    GetState() override
    {
        /* FIXME: Return ABS_ flags? */
        TRACE("IShellDesktopTray::GetState() unimplemented!\n");
        return 0;
    }

    STDMETHODIMP
    GetTrayWindow(OUT HWND *phWndTray) override
    {
        TRACE("IShellDesktopTray::GetTrayWindow(0x%p)\n", phWndTray);
        *phWndTray = m_hWnd;
        return S_OK;
    }

    STDMETHODIMP
    RegisterDesktopWindow(IN HWND hWndDesktop) override
    {
        TRACE("IShellDesktopTray::RegisterDesktopWindow(0x%p)\n", hWndDesktop);

        m_DesktopWnd = hWndDesktop;
        return S_OK;
    }

    STDMETHODIMP
    Unknown(IN DWORD dwUnknown1, IN DWORD dwUnknown2) override
    {
        TRACE("IShellDesktopTray::Unknown(%u,%u) unimplemented!\n", dwUnknown1, dwUnknown2);
        return S_OK;
    }

    BOOL IsDesktopRaised() const
    {
        return m_DesktopRaised;
    }

    virtual HRESULT RaiseStartButton()
    {
        m_StartMenuDismissed = TRUE;
        m_StartMenuDismissTime = GetMessageTime();
        m_StartButton.SendMessageW(BM_SETSTATE, FALSE, 0);
        if (m_StartAnchor != NULL && m_StartAnchor != m_StartButton.m_hWnd && ::IsWindow(m_StartAnchor))
            ::SendMessageW(m_StartAnchor, BM_SETSTATE, FALSE, 0);
        m_StartAnchor = NULL;
        return S_OK;
    }

    // *** IOleWindow methods ***

    STDMETHODIMP
    GetWindow(HWND* phwnd) override
    {
        if (!phwnd)
            return E_INVALIDARG;
        *phwnd = m_hWnd;
        return S_OK;
    }

    STDMETHODIMP
    ContextSensitiveHelp(BOOL fEnterMode) override
    {
        return E_NOTIMPL;
    }

    void _Init()
    {
        m_Position = (DWORD) -1;
    }

    DECLARE_NOT_AGGREGATABLE(CTrayWindow)

    DECLARE_PROTECT_FINAL_CONSTRUCT()
    BEGIN_COM_MAP(CTrayWindow)
        /*COM_INTERFACE_ENTRY_IID(IID_ITrayWindow, ITrayWindow)*/
        COM_INTERFACE_ENTRY_IID(IID_IShellDesktopTray, IShellDesktopTray)
        COM_INTERFACE_ENTRY_IID(IID_IOleWindow, IOleWindow)
        COM_INTERFACE_ENTRY_IID(IID_IContextMenu, IContextMenu)
    END_COM_MAP()

protected:
    //////////////////////////////////////////////////////////////////////////////////////////////
    // AppBar section
    //
    // See also: appbar.cpp
    // TODO: freedesktop _NET_WM_STRUT integration
    // TODO: find when a fullscreen app is in the foreground and send FULLSCREENAPP notifications
    // TODO: multiple monitor support

    BOOL IsAutoHideState() const override { return g_TaskbarSettings.sr.AutoHide; }
    BOOL IsHidingState() const override { return m_AutoHideState == AUTOHIDE_HIDING; }
    BOOL IsAlwaysOnTop() const override { return g_TaskbarSettings.sr.AlwaysOnTop; }
    HMONITOR& GetMonitor() override { return m_Monitor; }
    HMONITOR& GetPreviousMonitor() override { return m_PreviousMonitor; }
    INT GetPosition() const override { return m_Position; }
    const RECT* GetTrayRect() override { return &m_TrayRects[m_Position]; }
    HWND GetTrayWnd() const override { return m_hWnd; }
    HWND GetDesktopWnd() const override { return m_DesktopWnd; }

    void SetAutoHideState(_In_ BOOL bAutoHide) override
    {
        g_TaskbarSettings.sr.AutoHide = bAutoHide;
        ZeroMemory(&m_AutoHideOffset, sizeof(m_AutoHideOffset));

        m_AutoHideState = AUTOHIDE_SHOWN;
        if (bAutoHide)
            SetTimer(TIMER_ID_MOUSETRACK, MOUSETRACK_INTERVAL, NULL);
        else
            SetWindowPos(NULL, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOZORDER);
        UpdateSecondaryTrays();
    }

    void UpdateAlwaysOnTop(_In_ BOOL bAlwaysOnTop) override
    {
        g_TaskbarSettings.sr.AlwaysOnTop = bAlwaysOnTop;
        HWND hwndInsertAfter = (bAlwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST);
        SetWindowPos(hwndInsertAfter, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        if (m_TrayPanel.m_hWnd)
            m_TrayPanel.SetWindowPos(hwndInsertAfter, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        if (m_Scrim.m_hWnd)
        {
            m_Scrim.SetWindowPos(hwndInsertAfter, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
            if (m_Scrim.IsWindowVisible())
                m_Scrim.SetWindowPos(m_hWnd, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
        }
        UpdateSecondaryTrays();
    }
};

HWND CTrayWindow::s_hwndDockSolid = NULL;
LONG CTrayWindow::s_DockSolidPosted = 0;

class CTrayWindowCtxMenu :
    public CComCoClass<CTrayWindowCtxMenu>,
    public CComObjectRootEx<CComMultiThreadModelNoCS>,
    public IContextMenu
{
    CComPtr<CTrayWindow> TrayWnd;

public:
    HRESULT Initialize(ITrayWindow * pTrayWnd)
    {
        TrayWnd = (CTrayWindow *) pTrayWnd;
        return S_OK;
    }

    STDMETHODIMP
    QueryContextMenu(HMENU hPopup,
                     UINT indexMenu,
                     UINT idCmdFirst,
                     UINT idCmdLast,
                     UINT uFlags) override
    {
        HMENU hMenuBase;

        hMenuBase = LoadPopupMenu(hExplorerInstance, MAKEINTRESOURCEW(IDM_TRAYWND));
        if (!hMenuBase)
            return HResultFromWin32(GetLastError());

        if (TrayWnd->IsDesktopRaised())
        {
            CStringW strRestoreAll(MAKEINTRESOURCEW(IDS_RESTORE_ALL));
            MENUITEMINFOW mii = { sizeof(mii) };
            mii.fMask = MIIM_ID | MIIM_TYPE;
            mii.wID = ID_SHELL_CMD_RESTORE_ALL;
            mii.fType = MFT_STRING;
            mii.dwTypeData = const_cast<LPWSTR>(&strRestoreAll[0]);
            SetMenuItemInfoW(hMenuBase, ID_SHELL_CMD_SHOW_DESKTOP, FALSE, &mii);
        }

        DeleteMenu(hMenuBase, ID_LOCKTASKBAR, MF_BYCOMMAND);

        Shell_MergeMenus(hPopup, hMenuBase, indexMenu, idCmdFirst, idCmdLast, MM_SUBMENUSHAVEIDS | MM_ADDSEPARATOR);
        ::DestroyMenu(hMenuBase);
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_ADJUST_DAT, FALSE, L"calendar_clock_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_CASCADE_WND, FALSE, L"window_multiple_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_TILE_WND_H, FALSE, L"layout_row_two_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_TILE_WND_V, FALSE, L"layout_column_two_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_SHOW_DESKTOP, FALSE, L"desktop_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_RESTORE_ALL, FALSE, L"desktop_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_UNDO_ACTION, FALSE, L"arrow_undo_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_OPEN_TASKMGR, FALSE, L"desktop_pulse_16_regular");
        ShellFrame::SetMenuGlyph(hPopup, idCmdFirst + ID_SHELL_CMD_PROPERTIES, FALSE, L"settings_16_regular");

        return S_OK;
    }

    STDMETHODIMP
    InvokeCommand(LPCMINVOKECOMMANDINFO lpici) override
    {
        UINT uiCmdId = PtrToUlong(lpici->lpVerb);
        if (uiCmdId != 0)
            TrayWnd->ExecContextMenuCmd(uiCmdId);

        return S_OK;
    }

    STDMETHODIMP
    GetCommandString(
        UINT_PTR idCmd,
        UINT uType,
        UINT *pwReserved,
        LPSTR pszName,
        UINT cchMax) override
    {
        return E_NOTIMPL;
    }

    CTrayWindowCtxMenu()
    {
    }

    virtual ~CTrayWindowCtxMenu()
    {
    }

    BEGIN_COM_MAP(CTrayWindowCtxMenu)
        COM_INTERFACE_ENTRY_IID(IID_IContextMenu, IContextMenu)
    END_COM_MAP()
};

HRESULT TrayWindowCtxMenuCreator(ITrayWindow * TrayWnd, IContextMenu ** ppCtxMenu)
{
    CTrayWindowCtxMenu * mnu = new CComObject<CTrayWindowCtxMenu>();
    mnu->Initialize(TrayWnd);
    *ppCtxMenu = mnu;
    return S_OK;
}

HRESULT CreateTrayWindow(ITrayWindow ** ppTray)
{
    CComPtr<CTrayWindow> Tray = new CComObject<CTrayWindow>();
    if (Tray == NULL)
        return E_OUTOFMEMORY;

    Tray->_Init();
    Tray->Open();

    *ppTray = (ITrayWindow *) Tray;

    return S_OK;
}

HRESULT
Tray_OnStartMenuDismissed(ITrayWindow* Tray)
{
    CTrayWindow * TrayWindow = static_cast<CTrayWindow *>(Tray);
    return TrayWindow->RaiseStartButton();
}

VOID TrayProcessMessages(ITrayWindow *Tray)
{
    CTrayWindow * TrayWindow = static_cast<CTrayWindow *>(Tray);
    TrayWindow->TrayProcessMessages();
}

VOID TrayMessageLoop(ITrayWindow *Tray)
{
    CTrayWindow * TrayWindow = static_cast<CTrayWindow *>(Tray);
    TrayWindow->TrayMessageLoop();
}
