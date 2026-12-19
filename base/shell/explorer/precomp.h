#ifndef _EXPLORER_PRECOMP__H_
#define _EXPLORER_PRECOMP__H_

#define WIN7_COMPAT_MODE 0
#define WIN7_DEBUG_MODE 0

#if WIN7_DEBUG_MODE && !WIN7_COMPAT_MODE
#undef WIN7_COMPAT_MODE
#define WIN7_COMPAT_MODE 1
#endif

#include <stdio.h>
#include <tchar.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H

#define COBJMACROS
#define OEMRESOURCE

#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <wingdi.h>
#include <winnls.h>
#include <wincon.h>
#include <atlbase.h>
#include <atlcom.h>
#include <atlwin.h>
#include <atlstr.h>
#include <atlcoll.h>
#include <atlsimpcoll.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include <process.h>
#include <strsafe.h>

#include <undocuser.h>
#include <shlwapi_undoc.h>
#include <shlobj_undoc.h>
#include <shlguid_undoc.h>
#include <shdocvw_undoc.h>
#include <undocshell.h>

#include <ui/rosctrls.h>
#include <ui/rosdlgs.h>
#include <shellutils.h>
#include <libernt/trayicons.h>

typedef HRESULT(WINAPI *PFN_LNT_OPEN_ACTIVE_STYLE)(DWORD, HLNTSTYLE *);
typedef VOID(WINAPI *PFN_LNT_CLOSE_STYLE)(HLNTSTYLE);
typedef HRESULT(WINAPI *PFN_LNT_HAS_FRAME)(HLNTSTYLE, PCWSTR, PCWSTR);
typedef HRESULT(WINAPI *PFN_LNT_DRAW_FRAME)(HLNTSTYLE, HDC, const RECT *, PCWSTR, PCWSTR, DWORD, UINT, LNT_COLOR_SET,
                                            LNT_SVG_STATUS);
typedef HRESULT(WINAPI *PFN_LNT_FRAME_MARGINS)(HLNTSTYLE, PCWSTR, PCWSTR, DWORD, UINT, PLNT_FRAME_MARGINS);
typedef HRESULT(WINAPI *PFN_LNT_FRAME_INSETS)(HLNTSTYLE, PCWSTR, PCWSTR, UINT, PLNT_FRAME_MARGINS);
typedef HRESULT(WINAPI *PFN_LNT_RENDER_FRAME)(HLNTSTYLE, PCWSTR, PCWSTR, DWORD, INT, INT, UINT, LNT_COLOR_SET,
                                              LNT_SVG_STATUS, HBITMAP *);
typedef HRESULT(WINAPI *PFN_LNT_ELEMENT_SIZE)(HLNTSTYLE, PCWSTR, PCWSTR, UINT, SIZE *);
typedef HRESULT(WINAPI *PFN_LNT_DRAW_ELEMENT)(HLNTSTYLE, HDC, const RECT *, PCWSTR, PCWSTR, LNT_COLOR_SET,
                                              LNT_SVG_STATUS);
typedef HLNTCOLORS(WINAPI *PFN_LNT_STYLE_COLORS)(HLNTSTYLE);
typedef HRESULT(WINAPI *PFN_LNT_STYLE_BLUR_BEHIND)(HLNTSTYLE);
typedef HRESULT(WINAPI *PFN_LNT_STYLE_GLASS)(HLNTSTYLE, PCWSTR, PULONG, PULONG);
typedef HRESULT(WINAPI *PFN_LNT_STYLE_RUNNING_DOTS)(HLNTSTYLE, PULONG);
typedef HRESULT(WINAPI *PFN_LNT_BACKDROP_LUMA)(HLNTSTYLE, const RECT *, HWND, PULONG);
typedef HRESULT(WINAPI *PFN_LNT_ADAPTIVE_GLASS)(HLNTSTYLE, PCWSTR, ULONG, COLORREF *, PULONG);
typedef HRESULT(WINAPI *PFN_LNT_SCHEME_COLOR)(HLNTCOLORS, LNT_COLOR_SET, LNT_COLOR_STATE, LNT_COLOR_ROLE, COLORREF *);
typedef HRESULT(WINAPI *PFN_LNT_ACTIVE_LAUNCHER)(LNT_LAUNCHER *);
typedef HRESULT(WINAPI *PFN_LNT_ACTIVE_PANEL_LAYOUT)(PLNT_PANEL_LAYOUT);
typedef HRESULT(WINAPI *PFN_LNT_GET_OPTION)(LNT_THEME_OPTION, PULONG);
typedef HRESULT(WINAPI *PFN_LNT_ACTIVE_WIDGET_PANEL)(PCWSTR, PLNT_PANEL_LAYOUT, PUINT);
typedef HRESULT(WINAPI *PFN_LNT_ACTIVE_LAYOUT)(LNT_LAYOUT *);
typedef HRESULT(WINAPI *PFN_LNT_OPEN_LAYOUT_STYLE)(DWORD, HLNTSTYLE *);
#define TWM_DOCKCONTENTCHANGED (WM_APP + 0x102)
#define TWM_GETDOCKCELL (WM_APP + 0x103)

typedef struct _SHELL_THEME_ENGINE
{
    PFN_LNT_OPEN_ACTIVE_STYLE OpenActiveStyle;
    PFN_LNT_CLOSE_STYLE CloseStyle;
    PFN_LNT_HAS_FRAME HasFrame;
    PFN_LNT_DRAW_FRAME DrawFrame;
    PFN_LNT_FRAME_MARGINS FrameMargins;
    PFN_LNT_FRAME_INSETS FrameInsets;
    PFN_LNT_RENDER_FRAME RenderFrame;
    PFN_LNT_ELEMENT_SIZE ElementSize;
    PFN_LNT_DRAW_ELEMENT DrawElement;
    PFN_LNT_STYLE_COLORS StyleColors;
    PFN_LNT_SCHEME_COLOR SchemeColor;
    PFN_LNT_STYLE_BLUR_BEHIND StyleBlurBehind;
    PFN_LNT_STYLE_GLASS StyleGlass;
    PFN_LNT_STYLE_RUNNING_DOTS StyleRunningDots;
    PFN_LNT_ACTIVE_LAUNCHER ActiveLauncher;
    PFN_LNT_ACTIVE_PANEL_LAYOUT ActivePanelLayout;
    PFN_LNT_ACTIVE_WIDGET_PANEL ActiveWidgetPanel;
    PFN_LNT_GET_OPTION GetOption;
    PFN_LNT_ACTIVE_LAYOUT ActiveLayout;
    PFN_LNT_OPEN_LAYOUT_STYLE OpenLayoutStyle;
    PFN_LNT_BACKDROP_LUMA BackdropLuma;
    PFN_LNT_ADAPTIVE_GLASS AdaptiveGlass;
} SHELL_THEME_ENGINE;

typedef VOID (*PFN_SHELL_PLASMA_CONTENT)(PVOID Context, HDC hdc);

const SHELL_THEME_ENGINE *ShellThemeEngine(VOID);
HRESULT ShellOpenTaskbarStyle(DWORD Flags, HLNTSTYLE *Style);

static inline BOOL
ShellActiveDock(PLNT_PANEL_LAYOUT Layout)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();

    return Engine && Engine->ActivePanelLayout(Layout) == S_OK && LntPanelIsDock(Layout);
}

static inline INT
ShellThemeOption(LNT_THEME_OPTION Option, INT Default)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    ULONG Value;

    return Engine && Engine->GetOption(Option, &Value) == S_OK ? (INT)Value : Default;
}

static inline LONG
ShellPopupLeft(const RECT *prcScreen, const RECT *prcAnchor, LONG Width, LONG Gap)
{
    LONG Center = (prcAnchor->left + prcAnchor->right) / 2;

    if (Center < prcScreen->left + (prcScreen->right - prcScreen->left) / 3)
        return prcScreen->left + Gap;
    return prcScreen->right - Gap - Width;
}

static inline BOOL
ShellLayoutIsClassic(VOID)
{
    const SHELL_THEME_ENGINE *Engine = ShellThemeEngine();
    LNT_LAYOUT Layout;

    return Engine && Engine->ActiveLayout(&Layout) == S_OK && Layout == LntLayoutClassic;
}
PCWSTR ShellPlasmaEdgePrefix(HWND hwnd);
HLNTSTYLE ShellOpenPlasmaDialogStyle(DWORD Flags);
BOOL ShellPlasmaDialogColors(HLNTSTYLE Style, COLORREF *Background, COLORREF *Text);
DWORD ShellPlasmaDialogBorders(HWND hwnd, const RECT *prcWindow);
VOID ShellDrawPlasmaDialog(HLNTSTYLE Style, HWND hwnd, HDC hdc, const RECT *prc);
VOID ShellClosePlasmaStyle(HLNTSTYLE *Style);
VOID ShellClearBackdrop(HWND hwnd);
#define SHELL_GLASS_LUMA_PROP L"LiberNT.Shell.GlassLuma"
VOID ShellPublishDesktopEffects(VOID);
BOOL ShellAdaptiveLuma(HLNTSTYLE Style, PCWSTR Image, const RECT *Screen, ULONG *Luma);
BOOL ShellAdaptiveGlass(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, ULONG Luma);
BOOL ShellPlasmaGlass(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, PCWSTR Prefix, INT Width, INT Height, UINT Dpi,
                      COLORREF *Tint);
BOOL ShellPlasmaComposited(VOID);
VOID ShellPlasmaBlurBehind(HWND hwnd, HLNTSTYLE Style, INT Width, INT Height, UINT Dpi, DWORD Borders);
HBITMAP ShellComposePlasmaDialog(HLNTSTYLE Style, INT Width, INT Height, UINT Dpi, DWORD Borders,
                                 PFN_SHELL_PLASMA_CONTENT pfnContent, PVOID Context);
typedef struct _SHELL_PLASMA_LAYER
{
    HBITMAP hbmBlack;
    HBITMAP hbmWhite;
} SHELL_PLASMA_LAYER;

BOOL ShellRenderPlasmaLayer(INT Width, INT Height, PFN_SHELL_PLASMA_CONTENT pfnContent, PVOID Context,
                            SHELL_PLASMA_LAYER *Layer);
VOID ShellFreePlasmaLayer(SHELL_PLASMA_LAYER *Layer);
VOID ShellBlendPlasmaLayer(HBITMAP hbmDst, const SHELL_PLASMA_LAYER *Layer, LONG dx, BYTE Alpha);
BOOL ShellPresentLayered(HWND hwnd, HBITMAP hbm, INT Width, INT Height);
#define SHELL_PLASMA_SLIDE_MS 200
#define SHELL_PLASMA_PAGE_MS 200
#define SHELL_PLASMA_HEADING_MS 50

typedef struct _SHELL_PLASMA_PAGE_FRAME
{
    LONG OldX;
    LONG NewX;
    BYTE OldAlpha;
    BYTE NewAlpha;
    LONG Heading;
} SHELL_PLASMA_PAGE_FRAME;

VOID ShellPlasmaPageFrame(ULONGLONG Elapsed, BOOL bPush, LONG Width, LONG HeadingFrom, LONG HeadingTo,
                          SHELL_PLASMA_PAGE_FRAME *Frame);
UINT ShellPlasmaPanelEdge(HWND hwndPanel);
BOOL ShellPlasmaAnimations(VOID);
double ShellPlasmaSlideValue(ULONGLONG Elapsed, BOOL bOut);
VOID ShellPlasmaShadow(HWND hwnd, HLNTSTYLE Style, INT Width, INT Height, UINT Dpi, DWORD Borders);
VOID ShellPlasmaShadowImage(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, INT Width, INT Height, UINT Dpi, DWORD Borders);
VOID ShellPlasmaShadowImageAlpha(HWND hwnd, HLNTSTYLE Style, PCWSTR Image, INT Width, INT Height, UINT Dpi,
                                 DWORD Borders, BYTE Alpha);
VOID ShellPlasmaShadowAlpha(HWND hwnd, BYTE Alpha);
BOOL ShellPlasmaAttachChild(HWND hwndChild, HWND hwndHost);
VOID ShellPlasmaPrintChildren(HWND hwndHost, HDC hdc, COLORREF Caret);
VOID ShellPlasmaSlideLayered(HWND hwnd, HBITMAP hbm, HWND hwndPanel, UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen,
                             double Value);
VOID ShellPlasmaSlideOutLayered(HBITMAP hbmComposed, HLNTSTYLE Style, UINT Dpi, DWORD Borders, HWND hwndPanel,
                                UINT uEdge, POINT ptFinal, SIZE Size, INT SlideLen);
#include <libernt/colorscheme.h>
#include <libernt/buttonmenu.h>

#include "tmschema.h"
#include "resource.h"
#include "taskbarpin.h"

#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(explorernew);

HIMAGELIST CreateStartOrbImageList(INT Size, BOOL White);
HBITMAP CreateStartOrbBitmap(INT Size, UINT ResourceId, BOOL White);
HICON CreateTaskIcon(HICON Icon, INT Size);
HICON LoadTaskIcon(PCWSTR Path, INT Size);
HICON LoadThemeTaskIcon(PCWSTR Path, HWND hWnd, INT Size);
INT GetStartOrbExtent(HBITMAP Bitmap);
BOOL DrawStartOrbBitmap(HDC hdc, HBITMAP Source, INT x, INT y, INT Size, double Scale);

static inline INT
ShellScaleForDpi(INT Value)
{
    HDC hdc = GetDC(NULL);
    INT dpi = 96;

    if (hdc)
    {
        dpi = GetDeviceCaps(hdc, LOGPIXELSY);
        ReleaseDC(NULL, hdc);
    }

    if (dpi <= 0)
        dpi = 96;

    return MulDiv(Value, dpi, 96);
}

static inline BOOL
ShellGetTaskbarMaterial(COLORREF *pcr, INT *pcyTaskRow = NULL)
{
    HTHEME hTheme;
    COLORREF cr = 0;
    BOOL bComposited = FALSE;
    HRESULT hr;

    if (pcyTaskRow)
        *pcyTaskRow = 0;

    if (ShellLayoutIsClassic())
        return FALSE;
    if (ShellPlasmaPanelColor(pcr))
        return TRUE;
    if (!IsThemeActive())
        return FALSE;
    hTheme = ShellOpenTaskbarMaterial();
    if (!hTheme)
        return FALSE;
    hr = GetThemeBool(hTheme, 0, 0, SHELL_TMT_COMPOSITED, &bComposited);
    if (SUCCEEDED(hr) && bComposited)
        hr = GetThemeColor(hTheme, 0, 0, SHELL_TMT_FILLCOLOR, &cr);
    else
        hr = E_FAIL;
    if (SUCCEEDED(hr) && pcyTaskRow)
    {
        POINT MinSize;
        if (SUCCEEDED(GetThemePosition(hTheme, 0, 0, TMT_MINSIZE, &MinSize)) &&
            MinSize.y > 0)
        {
            *pcyTaskRow = ShellScaleForDpi(MinSize.y);
        }
    }
    CloseThemeData(hTheme);
    if (FAILED(hr))
        return FALSE;
    *pcr = cr;
    return TRUE;
}

static inline COLORREF
ShellLiftColor(COLORREF cr, INT lift)
{
    return RGB(max(0, min(255, GetRValue(cr) + lift)),
               max(0, min(255, GetGValue(cr) + lift)),
               max(0, min(255, GetBValue(cr) + lift)));
}

static inline BOOL
ShellTaskbarIsLight(VOID)
{
    COLORREF cr;

    return ShellGetTaskbarMaterial(&cr) && ShellColorIsLight(cr);
}

#define SHELL_TRAY_PANEL_CLASS L"PlasmaTrayPanel"
#define SHELL_TRAY_PANEL_SOLID L"LiberNT.Shell.TrayPanelSolid"
#define SHELL_FLAT_BAR         L"LiberNT.Shell.FlatBar"

static inline BOOL
ShellTrayOnPanel(HWND hwnd)
{
    WCHAR szClass[32];
    HWND hwndRoot = GetAncestor(hwnd, GA_ROOT);

    return hwndRoot && GetClassNameW(hwndRoot, szClass, _countof(szClass)) && !wcscmp(szClass, SHELL_TRAY_PANEL_CLASS);
}

/* A bar over the whole width of the display, of a theme with the flat look: 40 px buttons in a 48 px bar */
static inline BOOL
ShellOnFlatBar(HWND hwnd)
{
    return GetPropW(GetAncestor(hwnd, GA_ROOT), SHELL_FLAT_BAR) != NULL;
}

static inline BOOL
ShellTrayOnWallpaper(HWND hwnd)
{
    return ShellTrayOnPanel(hwnd) && !GetPropW(GetAncestor(hwnd, GA_ROOT), SHELL_TRAY_PANEL_SOLID);
}

static inline BOOL
ShellTrayIsLight(HWND hwnd)
{
    return !ShellTrayOnWallpaper(hwnd) && ShellTaskbarIsLight();
}

static inline HWND
ShellTrayNotifyWindow(HWND hwndTray)
{
    HWND hwndNotify = FindWindowExW(hwndTray, NULL, L"TrayNotifyWnd", NULL);
    HWND hwndPanel = NULL;

    /* The panels of other taskbars hold a clock only */
    while (!hwndNotify && (hwndPanel = FindWindowExW(NULL, hwndPanel, SHELL_TRAY_PANEL_CLASS, NULL)) != NULL)
        hwndNotify = FindWindowExW(hwndPanel, NULL, L"TrayNotifyWnd", NULL);
    return hwndNotify;
}

#define ASSERT(cond) \
    do if (!(cond)) { \
        Win32DbgPrint(__FILE__, __LINE__, "ASSERTION %s FAILED!\n", #cond); \
        } while (0)

extern HINSTANCE hExplorerInstance;
extern HANDLE hProcessHeap;
extern HKEY hkExplorer;
extern BOOL bExplorerIsShell;

/*
 * explorer.c
 */

static inline
LONG
SetWindowStyle(IN HWND hWnd,
               IN LONG dwStyleMask,
               IN LONG dwStyle)
{
    return SHSetWindowBits(hWnd, GWL_STYLE, dwStyleMask, dwStyle);
}

static inline
LONG
SetWindowExStyle(IN HWND hWnd,
                 IN LONG dwStyleMask,
                 IN LONG dwStyle)
{
    return SHSetWindowBits(hWnd, GWL_EXSTYLE, dwStyleMask, dwStyle);
}

HMENU
LoadPopupMenu(IN HINSTANCE hInstance,
              IN LPCWSTR lpMenuName);

HMENU
FindSubMenu(IN HMENU hMenu,
            IN UINT uItem,
            IN BOOL fByPosition);

BOOL
GetCurrentLoggedOnUserName(OUT LPWSTR szBuffer,
                           IN DWORD dwBufferSize);

BOOL
FormatMenuString(IN HMENU hMenu,
                 IN UINT uPosition,
                 IN UINT uFlags,
                 ...);

BOOL GetRegValue(IN LPCWSTR pszSubKey, IN LPCWSTR pszValueName, IN BOOL bDefaultValue);
BOOL SetRegDword(IN LPCWSTR pszSubKey, IN LPCWSTR pszValueName, IN DWORD dwValue);
BOOL GetAdvancedBool(IN LPCWSTR pszValueName, IN BOOL bDefaultValue);
BOOL SetAdvancedDword(IN LPCWSTR pszValueName, IN DWORD dwValue);
BOOL GetVersionInfoString(IN LPCWSTR szFileName, IN LPCWSTR szVersionInfo, OUT LPWSTR szBuffer, IN UINT cbBufLen);

#define TRAY_PILL_HOT     1
#define TRAY_PILL_PRESSED 2
#define TRAY_PILL_CHECKED 3

VOID ShellDrawTrayPill(IN HDC hdc, IN const RECT *prc, IN INT iState);
VOID ShellGetTrayPillRect(IN const RECT *prcClient, OUT RECT *prcPill);
VOID ShellDrawTrayGlyph(IN HDC hdc, IN const RECT *prc, IN UINT nIconId);
VOID ShellDrawTrayGlyphEx(IN HDC hdc, IN const RECT *prc, IN UINT nIconId, IN BOOL bLight, IN BOOL bShadow);
VOID ShellDrawFlatTrayGlyph(IN HDC hdc, IN const RECT *prc, IN LPCWSTR pszIcon, IN LPCWSTR pszGlyph, IN BOOL bLight);
HICON ShellCopyThemeIcon(IN LPCWSTR pszName, IN INT Size);
VOID ShellResetThemeIcons(VOID);
BOOL ShellThemeIsFlat(VOID);
VOID ShellMarkFlatBar(IN HWND hwndBar, IN HWND hwndStart, IN BOOL bWasFlat, IN BOOL bFlat);
VOID ShellDrawIconTinted(IN HDC hdc, IN INT x, IN INT y, IN HICON hIcon, IN INT cx, IN INT cy, IN COLORREF crInk);
VOID ShellDrawIconShadowed(IN HDC hdc, IN INT x, IN INT y, IN HICON hIcon, IN INT cx, IN INT cy);
VOID ShellDrawTextLayer(IN HDC hdc, IN INT x, IN INT y, IN INT cx, IN INT cy, IN const ULONG *pLayer, IN BOOL bShadow);
HBITMAP ShellRenderTextShadow(IN const ULONG *pLayer, IN INT cx, IN INT cy, OUT INT *pPad);
VOID ShellBlendShadow(IN HDC hdc, IN INT x, IN INT y, IN HBITMAP hbm, IN INT Pad);
#define TNWM_DRAWTEXTSHADOW (WM_USER + 0x7608)
#define SHELL_TEXT_SHADOW_SPREAD 38

/*
 *  rshell.c
 */

VOID InitRSHELL(VOID);
HRESULT WINAPI _CStartMenu_CreateInstance(REFIID riid, void **ppv);
HANDLE WINAPI _SHCreateDesktop(IShellDesktopTray *ShellDesk);
BOOL WINAPI _SHDesktopMessageLoop(HANDLE hDesktop);
void WINAPI _ShellDDEInit(BOOL bInit);
HRESULT WINAPI _CBandSiteMenu_CreateInstance(REFIID riid, void **ppv);
HRESULT WINAPI _CBandSite_CreateInstance(LPUNKNOWN pUnkOuter, REFIID riid, void **ppv);

/*
 * traywnd.c
 */

#define TWM_GETTASKSWITCH (WM_USER + 236)
#define TWM_OPENSTARTMENU (WM_USER + 260)
#define TWM_SHOWVOLUMEFLYOUT (WM_USER + 270)
#define TWM_SHOWNETWORKFLYOUT (WM_USER + 271)
#define TWM_SHOWCALENDARFLYOUT (WM_USER + 272)
#define TWM_SHOWPOWERFLYOUT (WM_USER + 273)
#define TWM_SHOWBLUETOOTHFLYOUT (WM_USER + 274)
#define TWM_SETTINGSCHANGED (WM_USER + 300)
#define TWM_SETZORDER (WM_USER + 338)
#define TWM_UPDATESECONDARYTRAYS (WM_USER + 339)
#define TWM_WINDOWACTIVATED (WM_USER + 340)

extern const GUID IID_IShellDesktopTray;

#define INTERFACE ITrayWindow
DECLARE_INTERFACE_(ITrayWindow, IUnknown)
{
    /*** IUnknown methods ***/
    STDMETHOD_(HRESULT, QueryInterface) (THIS_ REFIID riid, void** ppvObject) PURE;
    STDMETHOD_(ULONG, AddRef) (THIS) PURE;
    STDMETHOD_(ULONG, Release) (THIS) PURE;
    /*** ITrayWindow methods ***/
    STDMETHOD_(HRESULT, Open) (THIS) PURE;
    STDMETHOD_(HRESULT, Close) (THIS) PURE;
    STDMETHOD_(HWND, GetHWND) (THIS) PURE;
    STDMETHOD_(BOOL, IsSpecialHWND) (THIS_ HWND hWnd) PURE;
    STDMETHOD_(BOOL, IsHorizontal) (THIS) PURE;
    STDMETHOD_(HWND, DisplayProperties) (THIS) PURE;
    STDMETHOD_(BOOL, ExecContextMenuCmd) (THIS_ UINT uiCmd) PURE;
    STDMETHOD_(BOOL, Lock) (THIS_ BOOL bLock) PURE;
    STDMETHOD_(BOOL, IsTaskWnd) (THIS_ HWND hWnd) PURE;
    STDMETHOD_(HRESULT, NotifyFullScreenToAppBars)(THIS_ HMONITOR hMonitor, BOOL bFullOpening) PURE;
};
#undef INTERFACE

#if defined(COBJMACROS)
/*** IUnknown methods ***/
#define ITrayWindow_QueryInterface(p,a,b)   (p)->lpVtbl->QueryInterface(p,a,b)
#define ITrayWindow_AddRef(p)               (p)->lpVtbl->AddRef(p)
#define ITrayWindow_Release(p)              (p)->lpVtbl->Release(p)
/*** ITrayWindow methods ***/
#define ITrayWindow_Open(p)                 (p)->lpVtbl->Open(p)
#define ITrayWindow_Close(p)                (p)->lpVtbl->Close(p)
#define ITrayWindow_GetHWND(p)              (p)->lpVtbl->GetHWND(p)
#define ITrayWindow_IsSpecialHWND(p,a)      (p)->lpVtbl->IsSpecialHWND(p,a)
#define ITrayWindow_IsHorizontal(p)         (p)->lpVtbl->IsHorizontal(p)
#define ITrayWindow_DisplayProperties(p)    (p)->lpVtbl->DisplayProperties(p)
#define ITrayWindow_ExecContextMenuCmd(p,a) (p)->lpVtbl->ExecContextMenuCmd(p,a)
#define ITrayWindow_Lock(p,a)               (p)->lpVtbl->Lock(p,a)
#define ITrayWindow_IsTaskWnd(p,a)          (p)->lpVtbl->IsTaskWnd(p,a)
#define ITrayWindow_NotifyFullScreenToAppBars(p,a,b) (p)->lpVtbl->NotifyFullScreenToAppBars(p,a,b)
#endif

HRESULT CreateTrayWindow(ITrayWindow ** ppTray);

VOID
TrayProcessMessages(IN OUT ITrayWindow *Tray);

VOID
TrayMessageLoop(IN OUT ITrayWindow *Tray);

/*
 * settings.c
 */

enum TrayIconsMode
{
    TIM_Default,
    TIM_NeverCompact,
    TIM_AlwaysCompact,
    TIM_Max = TIM_AlwaysCompact
};

typedef struct _TW_STUCKRECTS2
{
    DWORD cbSize;
    LONG Unknown;
    union
    {
        DWORD dwFlags;
        struct
        {
            DWORD AutoHide : 1;
            DWORD AlwaysOnTop : 1;
            DWORD SmSmallIcons : 1; // Start menu Small Icons
            DWORD HideClock : 1;
        };
    };
    DWORD Position;
    SIZE Size;
    RECT Rect;
} TW_STRUCKRECTS2, *PTW_STUCKRECTS2;

struct TaskbarSettings
{
    BOOL bLock;
    BOOL bGroupButtons;
    BOOL bShowSeconds;
    BOOL bPreferDate;
    BOOL bHideInactiveIcons;
    BOOL bSmallIcons;
    TrayIconsMode eCompactTrayIcons;
    BOOL bShowDesktopButton;
    TW_STRUCKRECTS2 sr;

    BOOL Load();
    BOOL Save();
    inline BOOL UseCompactTrayIcons()
    {
        switch (eCompactTrayIcons)
        {
            case TIM_NeverCompact:
                return FALSE;
            case TIM_AlwaysCompact:
                return TRUE;
            default:
                return bSmallIcons;
        }
    }
};

extern TaskbarSettings g_TaskbarSettings;

/*
 * shellservice.cpp
 */
HRESULT InitShellServices(HDPA * phdpa);
HRESULT ShutdownShellServices(HDPA hdpa);

/*
 * startup.cpp
 */

VOID ReleaseStartupMutex();
VOID ProcessRunOnceItems();
BOOL DoStartStartupItems(ITrayWindow *Tray);
INT ProcessStartupItems();
static inline VOID DoFinishStartupItems() { ReleaseStartupMutex(); }

/*
 * trayprop.h
 */

VOID
DisplayTrayProperties(IN HWND hwndOwner, IN HWND hwndTaskbar);

/*
 * desktop.cpp
 */
HANDLE
DesktopCreateWindow(IN OUT ITrayWindow *Tray);

VOID
DesktopDestroyShellWindow(IN HANDLE hDesktop);


/*
 * notifyiconscust.cpp
 */
VOID
ShowCustomizeNotifyIcons(HINSTANCE, HWND);

/*
 * taskband.cpp
 */

extern const GUID CLSID_ITaskBand;  /* Internal Task Band CLSID */
HRESULT CTaskBand_CreateInstance(IN ITrayWindow *Tray, HWND hWndStartButton, REFIID riid, void **ppv);

/*
 * tbsite.cpp
 */

#define INTERFACE ITrayBandSite
DECLARE_INTERFACE_(ITrayBandSite, IUnknown)
{
    /*** IUnknown methods ***/
    STDMETHOD_(HRESULT, QueryInterface) (THIS_ REFIID riid, void** ppvObject) PURE;
    STDMETHOD_(ULONG, AddRef) (THIS) PURE;
    STDMETHOD_(ULONG, Release) (THIS) PURE;
    /*** IBandSiteStreamCallback ***/
    STDMETHOD_(HRESULT, OnLoad)(THIS_ IStream *pStm, REFIID riid, PVOID *pvObj) PURE;
    STDMETHOD_(HRESULT, OnSave)(THIS_ IUnknown *pUnk, IStream *pStm) PURE;
    /*** ITrayBandSite methods ***/
    STDMETHOD_(HRESULT, IsTaskBand) (THIS_ IUnknown *punk) PURE;
    STDMETHOD_(HRESULT, ProcessMessage) (THIS_ HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, LRESULT *plResult) PURE;
    STDMETHOD_(HRESULT, AddContextMenus) (THIS_ HMENU hmenu, UINT indexMenu, UINT idCmdFirst, UINT idCmdLast, UINT uFlags, IContextMenu **ppcm) PURE;
    STDMETHOD_(HRESULT, Lock) (THIS_ BOOL bLock) PURE;
};
#undef INTERFACE

#if defined(COBJMACROS)
/*** IUnknown methods ***/
#define ITrayBandSite_QueryInterface(p,a,b)             (p)->lpVtbl->QueryInterface(p,a,b)
#define ITrayBandSite_AddRef(p)                         (p)->lpVtbl->AddRef(p)
#define ITrayBandSite_Release(p)                        (p)->lpVtbl->Release(p)
/*** IBandSiteStreamCallback methods ***/
#define ITrayBandSite_OnLoad(p,a,b,c)                   (p)->lpVtbl->OnLoad(p,a,b,c)
#define ITrayBandSite_OnSave(p,a,b)                     (p)->lpVtbl->OnSave(p,a,b)
/*** ITrayBandSite methods ***/
#define ITrayBandSite_IsTaskBand(p,a)                   (p)->lpVtbl->IsTaskBand(p,a)
#define ITrayBandSite_ProcessMessage(p,a,b,c,d,e)       (p)->lpVtbl->ProcessMessage(p,a,b,c,d,e)
#define ITrayBandSite_AddContextMenus(p,a,b,c,d,e,f)    (p)->lpVtbl->AddContextMenus(p,a,b,c,d,e,f)
#define ITrayBandSite_Lock(p,a)                         (p)->lpVtbl->Lock(p,a)
#endif

HRESULT CTrayBandSite_CreateInstance(IN ITrayWindow *tray, IN IDeskBand* pTaskBand, OUT ITrayBandSite** pBandSite);

/*
 * startctxmnu.cpp
 */
HRESULT CStartMenuBtnCtxMenu_CreateInstance(ITrayWindow * TrayWnd, IN HWND hWndOwner, IContextMenu ** ppCtxMenu);

/*
 * startmnu.cpp
 */
IMenuPopup*
CreateStartMenu(IN ITrayWindow *Tray,
                OUT IMenuBand **ppMenuBand,
                IN HBITMAP hbmBanner OPTIONAL,
                IN BOOL bSmallIcons);
HRESULT
UpdateStartMenu(IN OUT IMenuPopup *pMenuPopup,
                IN HBITMAP hbmBanner  OPTIONAL,
                IN BOOL bSmallIcons,
                IN BOOL bRefresh);

/* The last press of a mouse button that the taskbar took out of its queue */
VOID ShellNotePress(const MSG *Msg);
ULONGLONG ShellPressTick(VOID);
/* A pop-up closed at Dismissed, and now its button was clicked: was it the press of this click that closed it? */
BOOL ShellClosedByPress(ULONGLONG Dismissed, UINT Guard);

#include "startmnu2.h"
#include "trayflyouts.h"

/*
 * startmnucust.cpp
 */
VOID
ShowCustomizeClassic(HINSTANCE, HWND);
VOID
ClearRecentAndMru();

/*
* startmnusite.cpp
*/
HRESULT
CStartMenuSite_CreateInstance(IN OUT ITrayWindow *Tray, const IID & riid, PVOID * ppv);

/*
 * trayntfy.c
 */

/* TrayClockWnd */
HRESULT CTrayClockWnd_CreateInstance(HWND hwndParent, REFIID riid, void **ppv);

static inline BOOL GetHideClock()
{
    return g_TaskbarSettings.sr.HideClock || SHRestricted(REST_HIDECLOCK);
}

/* TrayNotifyWnd */
#define TNWM_GETMINIMUMSIZE (WM_USER + 0x100)
#define TNWM_CHANGETRAYPOS  (WM_USER + 0x104)
#define TNWM_GETSHOWDESKTOPBUTTON (WM_USER + 0x7601)
#define TNWM_GETTRAYICONS   (WM_USER + 0x7602)
#define TNWM_TRAYICONEVENT  (WM_USER + 0x7603)
#define TNWM_SETPROMOTED    (WM_USER + 0x7604)
#define TNWM_GETICONANCHOR  (WM_USER + 0x7605)
#define TCWM_NOTIFICATIONSCHANGED (WM_USER + 0x7606)
#define TNWM_GETPANELROW    (WM_USER + 0x7607)
#define TNWM_GETSYSTEMICONS (WM_USER + 0x7609)

#define SHELL_PANEL_TRAY_GAP       2
#define SHELL_PANEL_TRAY_PAD       10
#define SHELL_PANEL_TRAY_CELL      20
#define SHELL_PANEL_TRAY_ICON_GAP  10

#define SHELL_FLAT_BAR_MARGIN      8
#define SHELL_FLAT_BAR_GAP         4
#define SHELL_FLAT_TRAY_EDGE       16
#define SHELL_FLAT_TRAY_BUTTON     32
#define SHELL_FLAT_TRAY_GLYPH      20

#define TNWM_MINSIZE_MODERN 2

#define NTNWM_REALIGN   (0x1)
#define NTNWM_ICONSCHANGED (0x2)

#define TRAYICON_APP       0
#define TRAYICON_NETWORK   1
#define TRAYICON_VOLUME    2
#define TRAYICON_POWER     3
#define TRAYICON_BLUETOOTH 4

typedef struct _TRAYICONITEM
{
    HWND hWnd;
    UINT uID;
    INT Kind;
    INT iImage;
    WCHAR szTip[128];
} TRAYICONITEM, *PTRAYICONITEM;

typedef struct _TRAYICONLIST
{
    HIMAGELIST himl;
    UINT cItems;
    TRAYICONITEM Items[32];
} TRAYICONLIST, *PTRAYICONLIST;

typedef struct _TRAYICONEVENT
{
    HWND hWnd;
    UINT uID;
    UINT uMsg;
} TRAYICONEVENT, *PTRAYICONEVENT;

static inline BOOL
ShellIsModernTray(IN BOOL bHorizontal)
{
    COLORREF cr;
    return bHorizontal && ShellGetTaskbarMaterial(&cr);
}

HRESULT CTrayNotifyWnd_CreateInstance(HWND hwndParent, REFIID riid, void **ppv);

/* SysPagerWnd */
HRESULT CSysPagerWnd_CreateInstance(HWND hwndParent, REFIID riid, void **ppv);

#include "traydeskbtn.h"

/*
 * taskswnd.c
 */

#define TSWM_UPDATETASKBARPOS   (WM_USER + 2)
#define TSWM_ACTIVATETASKINDEX  (WM_USER + 8)
#define TSWM_GETIDEALWIDTH      (WM_USER + 9)
#define TSWM_ICONANSWERED       (WM_USER + 10)
#define TSWM_REFRESHPLACES      (WM_USER + 11)

HRESULT CTaskSwitchWnd_CreateInstance(IN HWND hWndParent, IN OUT ITrayWindow *Tray, REFIID riid, void **ppv);

HRESULT
Tray_OnStartMenuDismissed(ITrayWindow* Tray);

HRESULT
IsSameObject(IN IUnknown *punk1, IN IUnknown *punk2);

#endif /* _EXPLORER_PRECOMP__H_ */
