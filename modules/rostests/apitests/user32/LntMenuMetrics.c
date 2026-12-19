/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that popup menus follow the menu metrics a theme publishes through the private SPI
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"
#include <libernt/lntspi.h>
#include <libernt/dwmframe.h>
#include <dwmapi.h>

static HMENU s_hMenu;
static RECT s_Window, s_Items[3];
static UINT_PTR s_Props[5], s_Glass[6];
static COLORREF s_Corner, s_Padding, s_Separator, s_SeparatorSide;
static UINT_PTR s_Border;
static POINT s_At = { 100, 100 };
static BOOL s_Seen;
static INT s_ArrowSize, s_ArrowPadding;
static COLORREF s_ArrowColor;
static BOOL s_Submenu;

static LRESULT CALLBACK
MetricsOwnerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_ENTERIDLE && wParam == MSGF_MENU)
    {
        HWND hwndMenu = FindWindowW(L"#32768", NULL);
        UINT i;

        if (!s_Seen && hwndMenu && IsWindowVisible(hwndMenu))
        {
            GetWindowRect(hwndMenu, &s_Window);
            for (i = 0; i < _countof(s_Items); i++)
                GetMenuItemRect(NULL, s_hMenu, i, &s_Items[i]);
            s_Props[0] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_CORNER_RADIUS);
            s_Props[1] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_TRANSITION);
            s_Props[2] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_TRANSITION_FROM_LT);
            s_Props[3] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_TRANSITION_FROM_RB);
            s_Props[4] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_TRANSITION_CURVE);
            s_Glass[0] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_SYSTEM_BACKDROP_TYPE);
            s_Glass[1] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_BACKDROP_REGION);
            s_Glass[2] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_BACKDROP_COLOR);
            s_Glass[3] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_BACKDROP_COLORIZATION);
            s_Glass[4] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_BACKDROP_OPACITY);
            s_Glass[5] = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_BACKDROP_GLASS);
            {
                HDC Window = GetWindowDC(hwndMenu), Client = GetDC(hwndMenu);
                RECT Rect;

                GetClientRect(hwndMenu, &Rect);
                s_Corner = GetPixel(Window, 0, 0);
                s_Padding = GetPixel(Client, Rect.right / 2, 0);
                s_Border = (UINT_PTR)GetPropW(hwndMenu, DWM_PROP_BORDER_COLOR);
                {
                    RECT Line = s_Items[1];

                    MapWindowPoints(NULL, hwndMenu, (POINT *)&Line, 2);
                    s_Separator = GetPixel(Client, (Line.left + Line.right) / 2, Line.top + (Line.bottom - Line.top) / 2);
                    s_SeparatorSide = Line.left > 0 ? GetPixel(Client, Line.left - 1, Line.top + (Line.bottom - Line.top) / 2)
                                                    : CLR_INVALID;
                }
                if (s_ArrowSize)
                {
                    RECT Item = s_Items[0];

                    MapWindowPoints(NULL, hwndMenu, (POINT *)&Item, 2);
                    s_ArrowColor = GetPixel(Client, Item.right - s_ArrowPadding - s_ArrowSize / 2,
                                            (Item.top + Item.bottom) / 2);
                }
                ReleaseDC(hwndMenu, Client);
                ReleaseDC(hwndMenu, Window);
            }
            s_Seen = TRUE;
            EndMenu();
        }
        return 0;
    }
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static BOOL
OpenMenu(HWND hwnd)
{
    s_hMenu = CreatePopupMenu();
    if (s_Submenu)
    {
        HMENU hSub = CreatePopupMenu();

        AppendMenuW(hSub, MF_STRING, 102, L"Icons");
        AppendMenuW(s_hMenu, MF_POPUP, (UINT_PTR)hSub, L"View");
    }
    else
        AppendMenuW(s_hMenu, MF_STRING, 100, L"Open");
    AppendMenuW(s_hMenu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(s_hMenu, MF_STRING, 101, L"Refresh\tF5");
    s_Seen = FALSE;
    SetRectEmpty(&s_Window);
    ZeroMemory(s_Items, sizeof(s_Items));
    ZeroMemory(s_Props, sizeof(s_Props));
    ZeroMemory(s_Glass, sizeof(s_Glass));
    TrackPopupMenu(s_hMenu, 0, s_At.x, s_At.y, 0, hwnd, NULL);
    DestroyMenu(s_hMenu);
    s_hMenu = NULL;
    return s_Seen;
}

static BOOL CALLBACK
FindOccluderProc(HWND hwnd, LPARAM lParam)
{
    RECT *pTarget = (RECT *)lParam, Rect, Overlap;
    WCHAR Class[16];

    if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) ||
        hwnd == GetShellWindow() || (GetClassNameW(hwnd, Class, _countof(Class)) && !lstrcmpW(Class, L"#32768")))
        return TRUE;
    GetWindowRect(hwnd, &Rect);
    if (IntersectRect(&Overlap, &Rect, pTarget))
    {
        SetRectEmpty(pTarget);
        return FALSE;
    }
    return TRUE;
}

static BOOL
FreeOfWindows(INT x, INT y, INT cx, INT cy)
{
    RECT Target = { x, y, x + cx, y + cy };

    EnumWindows(FindOccluderProc, (LPARAM)&Target);
    return !IsRectEmpty(&Target);
}

static VOID
CheckGlass(HWND hwnd, const LNTMENUGLASS *Glass, UINT Level, PCSTR Scene)
{
    ok(OpenMenu(hwnd), "The menu %s did not open\n", Scene);
    ok(s_Glass[0] == DWM_BACKDROP_TRANSIENT && s_Glass[1] == DWM_BACKDROP_REGION_WINDOW &&
           s_Glass[2] == Glass->crKey + 1 && s_Glass[5] == Glass->ulGlass,
       "The menu %s has backdrop type %Iu, region %Iu, key 0x%06Ix and glass 0x%08Ix instead of transient window "
       "glass 0x%08lx over key 0x%06lx\n", Scene, s_Glass[0], s_Glass[1], s_Glass[2] - 1, s_Glass[5], Glass->ulGlass,
       (ULONG)Glass->crKey);
    ok(s_Glass[3] == Glass->crTint[Level] + 1 && s_Glass[4] == (UINT_PTR)Glass->bAlpha[Level] + 1,
       "The menu %s tints 0x%06Ix at %Iu instead of level %u: 0x%06lx at %u\n", Scene, s_Glass[3] - 1, s_Glass[4] - 1,
       Level, (ULONG)Glass->crTint[Level], Glass->bAlpha[Level]);
    ok(s_Corner == Glass->crKey && s_Padding == Glass->crKey,
       "The menu %s paints its frame 0x%06lx and padding 0x%06lx instead of the glass key 0x%06lx\n", Scene,
       (ULONG)s_Corner, (ULONG)s_Padding, (ULONG)Glass->crKey);
}

static VOID
CheckMenuArrow(HWND hwnd, INT Dpi)
{
    LNTMENUARROW *Arrow = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Arrow));
    INT i;

    if (!Arrow)
        return;
    Arrow->cbSize = sizeof(*Arrow);
    Arrow->iSize = MulDiv(12, Dpi, 96);
    for (i = 0; i < Arrow->iSize * Arrow->iSize; i++)
    {
        Arrow->ulNormal[i] = 0xFF00C000;
        Arrow->ulDisabled[i] = 0xFF808080;
    }
    ok(SystemParametersInfoW(SPI_SETLNTMENUARROW, 0, Arrow, 0), "SPI_SETLNTMENUARROW failed, error %lu\n",
       GetLastError());
    s_ArrowSize = Arrow->iSize;
    s_ArrowPadding = MulDiv(10, Dpi, 96);
    s_ArrowColor = CLR_INVALID;
    s_Submenu = TRUE;
    ok(OpenMenu(hwnd), "The menu with a submenu did not open\n");
    ok(s_ArrowColor == RGB(0, 0xC0, 0),
       "The submenu arrow shows 0x%06lx instead of the theme's published arrow 0x00c000\n", (ULONG)s_ArrowColor);
    s_Submenu = FALSE;
    s_ArrowSize = 0;
    ZeroMemory(Arrow, sizeof(*Arrow));
    Arrow->cbSize = sizeof(*Arrow);
    SystemParametersInfoW(SPI_SETLNTMENUARROW, 0, Arrow, 0);
    HeapFree(GetProcessHeap(), 0, Arrow);
}

START_TEST(LntMenuMetrics)
{
    LNTMENUMETRICS Saved = { sizeof(Saved) }, Metrics = { sizeof(Metrics) }, Read = { sizeof(Read) };
    WNDCLASSW Class = { 0 };
    BOOL Flat = FALSE, Animate = FALSE;
    HWND Desktop = GetDesktopWindow();
    HANDLE SavedMotion, SavedCurve;
    LNTMENUGLASS *Glass, *SavedGlass;
    LONG Width, Height;
    HDC Screen;
    HWND hwnd;
    INT Dpi, Frame, Inset, BaseHeight, BaseSeparator;

    if (!is_reactos())
    {
        skip("The menu metrics SPI is private to LiberNT\n");
        return;
    }
    ok(SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Saved, 0), "SPI_GETLNTMENUMETRICS failed, error %lu\n",
       GetLastError());
    ok(Saved.cbSize == sizeof(Saved), "The metrics come back with cbSize %u\n", Saved.cbSize);

    Class.lpfnWndProc = MetricsOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"LntMenuMetrics";
    RegisterClassW(&Class);
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"Metrics", WS_POPUP | WS_VISIBLE, 0, 0, 40, 40,
                           NULL, NULL, Class.hInstance, NULL);
    ok(hwnd != NULL, "The owner window could not be created\n");
    if (!hwnd)
        return;
    SetForegroundWindow(hwnd);
    SystemParametersInfoW(SPI_GETFLATMENU, 0, &Flat, 0);
    SystemParametersInfoW(SPI_SETFLATMENU, 0, (PVOID)(ULONG_PTR)TRUE, 0);
    Screen = GetDC(NULL);
    Dpi = GetDeviceCaps(Screen, LOGPIXELSY);
    ReleaseDC(NULL, Screen);
    Frame = GetSystemMetrics(SM_CYDLGFRAME);

    SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0);
    ok(OpenMenu(hwnd), "The menu without theme metrics did not open\n");
    BaseHeight = s_Items[0].bottom - s_Items[0].top;
    BaseSeparator = s_Items[1].bottom - s_Items[1].top;

    Metrics.iItemHeight = 32;
    Metrics.iItemPadding = 10;
    Metrics.iIconGap = 12;
    Metrics.iPadding = 4;
    Metrics.iSeparatorHeight = 9;
    Metrics.iMinWidth = 192;
    Metrics.iRadius = 8;
    Metrics.iItemRadius = 4;
    ok(SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0), "SPI_SETLNTMENUMETRICS failed, error %lu\n",
       GetLastError());
    ok(SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Read, 0) && !memcmp(&Read, &Metrics, sizeof(Read)),
       "The metrics read back as %d/%d/%d/%d/%d/%d/%d/%d\n", Read.iItemHeight, Read.iItemPadding, Read.iIconGap,
       Read.iPadding, Read.iSeparatorHeight, Read.iMinWidth, Read.iRadius, Read.iItemRadius);
    Inset = max(MulDiv(4, Dpi, 96), Frame);
    ok(OpenMenu(hwnd), "The menu with theme metrics did not open\n");
    ok(s_Items[0].bottom - s_Items[0].top == MulDiv(32, Dpi, 96) &&
           s_Items[2].bottom - s_Items[2].top == MulDiv(32, Dpi, 96),
       "The items are %ld and %ld px high instead of the theme's 32\n", s_Items[0].bottom - s_Items[0].top,
       s_Items[2].bottom - s_Items[2].top);
    ok(s_Items[1].bottom - s_Items[1].top == MulDiv(9, Dpi, 96),
       "The separator is %ld px high instead of the theme's 9\n", s_Items[1].bottom - s_Items[1].top);
    ok(s_Items[0].left - s_Window.left == Inset && s_Items[0].top - s_Window.top == Inset,
       "The first item starts %ld,%ld px into the menu instead of the theme's padding %d\n",
       s_Items[0].left - s_Window.left, s_Items[0].top - s_Window.top, Inset);
    ok(s_Window.right - s_Window.left == 2 * Inset + MulDiv(192, Dpi, 96),
       "The menu is %ld px wide instead of the theme's minimum %d\n", s_Window.right - s_Window.left,
       2 * Inset + MulDiv(192, Dpi, 96));
    ok(s_Window.bottom - s_Window.top == 2 * Inset + MulDiv(32 + 9 + 32, Dpi, 96),
       "The menu is %ld px high instead of %d\n", s_Window.bottom - s_Window.top,
       2 * Inset + MulDiv(32 + 9 + 32, Dpi, 96));
    ok(s_Props[0] == (UINT_PTR)MulDiv(8, Dpi, 96), "The menu corner radius is %Iu instead of the theme's 8\n",
       s_Props[0]);
    ok(s_Border == 0, "Without a theme border colour the menu has border colour 0x%08Ix\n", s_Border);
    CheckMenuArrow(hwnd, Dpi);

    Metrics.iPadding = 5;
    Metrics.iItemTint = 23;
    Metrics.ulBorder = LNT_MENU_COLOR(RGB(0xCB, 0xD3, 0xDE));
    Metrics.ulSeparator = LNT_MENU_COLOR(RGB(0xE1, 0xE7, 0xEE));
    Metrics.ulShortcut = LNT_MENU_COLOR(RGB(0x5A, 0x61, 0x6B));
    Metrics.ulIcon = LNT_MENU_COLOR(RGB(0, 0, 0));
    ok(SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0) && SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Read, 0) &&
           !memcmp(&Read, &Metrics, sizeof(Read)), "The menu colours were not kept, error %lu\n", GetLastError());
    ok(OpenMenu(hwnd), "The menu with theme colours did not open\n");
    ok(s_Border == (DWM_COLOR_PROP_RGB_BIT | RGB(0xCB, 0xD3, 0xDE)), "The menu asks for border colour 0x%08Ix\n", s_Border);
    ok(s_Corner == RGB(0xCB, 0xD3, 0xDE), "The menu frame is 0x%06lx\n", (ULONG)s_Corner);
    ok(s_Separator == RGB(0xE1, 0xE7, 0xEE), "The separator is 0x%06lx\n", (ULONG)s_Separator);
    ok(s_SeparatorSide == GetSysColor(COLOR_MENU), "Beside its separator the menu is 0x%06lx instead of 0x%06lx\n",
       (ULONG)s_SeparatorSide, GetSysColor(COLOR_MENU));
    Metrics.ulBorder = RGB(1, 2, 3);
    SetLastError(0xdeadbeef);
    ok(!SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
       "A colour without LNT_MENU_COLOR_SET was accepted, error %lu\n", GetLastError());
    Metrics.iPadding = 4;
    Metrics.iItemTint = 0;
    Metrics.ulBorder = Metrics.ulSeparator = Metrics.ulShortcut = Metrics.ulIcon = 0;
    ok(SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0), "Clearing the menu colours failed, error %lu\n", GetLastError());

    SavedMotion = GetPropW(Desktop, DWM_PROP_MENU_TRANSITION);
    SavedCurve = GetPropW(Desktop, DWM_PROP_MENU_TRANSITION_CURVE);
    SystemParametersInfoW(SPI_GETMENUANIMATION, 0, &Animate, 0);
    SystemParametersInfoW(SPI_SETMENUANIMATION, 0, (PVOID)(ULONG_PTR)TRUE, 0);
    SetPropW(Desktop, DWM_PROP_MENU_TRANSITION, (HANDLE)(ULONG_PTR)DWM_MENU_TRANSITION_PACK(940, 220, -4));
    SetPropW(Desktop, DWM_PROP_MENU_TRANSITION_CURVE, (HANDLE)(ULONG_PTR)DWM_TRANSITION_CURVE(26, 230, 51, 255));
    ok(OpenMenu(hwnd), "The menu with a theme transition did not open\n");
    Width = s_Window.right - s_Window.left;
    Height = s_Window.bottom - s_Window.top;
    ok(((s_Props[1] >> 16) & 0xFF) * DWM_TRANSITION_UNIT_MS == 220 && (s_Props[1] & 0xFF) == 0 &&
           ((s_Props[1] >> 8) & 0xFF) == 255 && s_Props[4] == DWM_TRANSITION_CURVE(26, 230, 51, 255),
       "The menu opens with request 0x%08Ix and curve 0x%08Ix instead of the theme's 220 ms fade on its curve\n",
       s_Props[1], s_Props[4]);
    ok(s_Props[2] == DWM_TRANSITION_POINT(100, 100 - 4) &&
           s_Props[3] == DWM_TRANSITION_POINT(100 + Width * 940 / 1000, 100 + Height * 940 / 1000 - 4),
       "The menu grows from 0x%08Ix-0x%08Ix instead of 94%% of its %ldx%ld size at the click point, 4 px up\n",
       s_Props[2], s_Props[3], Width, Height);
    Glass = (LNTMENUGLASS *)calloc(2, sizeof(LNTMENUGLASS));
    ok(Glass != NULL, "Out of memory\n");
    if (Glass)
    {
        typedef HRESULT(WINAPI *PFN_SET_ATTRIBUTE)(HWND, DWORD, LPCVOID, DWORD);
        PFN_SET_ATTRIBUTE pSetAttribute = (PFN_SET_ATTRIBUTE)GetProcAddress(LoadLibraryW(L"dwmapi.dll"),
                                                                            "DwmSetWindowAttribute");
        MONITORINFO Monitor = { sizeof(Monitor) };
        BOOL Dark = TRUE;
        HWND Cover;
        UINT i;

        SavedGlass = Glass + 1;
        SavedGlass->cbSize = sizeof(*SavedGlass);
        ok(SystemParametersInfoW(SPI_GETLNTMENUGLASS, 0, SavedGlass, 0), "SPI_GETLNTMENUGLASS failed, error %lu\n",
           GetLastError());
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &Monitor);
        Glass->cbSize = sizeof(*Glass);
        Glass->ulGlass = DWM_BACKDROP_GLASS(60, 170);
        Glass->crKey = RGB(240, 244, 250);
        Glass->ulWindowLuma = 950;
        Glass->rcGrid = Monitor.rcMonitor;
        for (i = 0; i < LNT_GLASS_LEVELS; i++)
        {
            Glass->crTint[i] = RGB(i, 100, 200);
            Glass->bAlpha[i] = (BYTE)(100 + i);
        }
        memset(Glass->bLuma, 500 / 4, sizeof(Glass->bLuma));
        ok(SystemParametersInfoW(SPI_SETLNTMENUGLASS, 0, Glass, 0), "SPI_SETLNTMENUGLASS failed, error %lu\n",
           GetLastError());

        Cover = CreateWindowExW(0, Class.lpszClassName, L"Cover", WS_POPUP | WS_VISIBLE, 0, 0, Width + 200,
                                Height + 200, NULL, NULL, Class.hInstance, NULL);
        SetWindowPos(Cover, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SetForegroundWindow(hwnd);
        CheckGlass(hwnd, Glass, 48, "over an application window");
        ok(pSetAttribute && pSetAttribute(Cover, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark)) == S_OK,
           "The cover window could not be made dark\n");
        SetForegroundWindow(hwnd);
        CheckGlass(hwnd, Glass, 9, "over a dark application window");
        DestroyWindow(Cover);

        s_At.x = Monitor.rcWork.right - Width - 8;
        s_At.y = Monitor.rcWork.top + 8;
        if (!FreeOfWindows(s_At.x, s_At.y, Width, Height))
        {
            s_At.y = Monitor.rcWork.bottom - Height - 8;
            s_At.x = Monitor.rcWork.right - Width - 8;
        }
        if (FreeOfWindows(s_At.x, s_At.y, Width, Height))
            CheckGlass(hwnd, Glass, 25, "over the wallpaper");
        else
            skip("Every corner of the work area has a window: the wallpaper case cannot be measured\n");
        s_At.x = s_At.y = 100;

        Glass->ulGlass = 0;
        ok(SystemParametersInfoW(SPI_SETLNTMENUGLASS, 0, Glass, 0), "Clearing the glass failed\n");
        ok(OpenMenu(hwnd), "The menu without glass did not open\n");
        ok(!s_Glass[2] && !s_Glass[5], "Without published glass the menu keeps key 0x%06Ix and glass 0x%08Ix\n",
           s_Glass[2], s_Glass[5]);
        Glass->ulGlass = DWM_BACKDROP_GLASS(60, 170);
        Glass->bLuma[0][0] = 251;
        SetLastError(0xdeadbeef);
        ok(!SystemParametersInfoW(SPI_SETLNTMENUGLASS, 0, Glass, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
           "A wallpaper luma over 1000 was accepted, error %lu\n", GetLastError());
        SystemParametersInfoW(SPI_SETLNTMENUGLASS, 0, SavedGlass, 0);
        free(Glass);
    }

    if (SavedMotion)
        SetPropW(Desktop, DWM_PROP_MENU_TRANSITION, SavedMotion);
    else
        RemovePropW(Desktop, DWM_PROP_MENU_TRANSITION);
    if (SavedCurve)
        SetPropW(Desktop, DWM_PROP_MENU_TRANSITION_CURVE, SavedCurve);
    else
        RemovePropW(Desktop, DWM_PROP_MENU_TRANSITION_CURVE);
    SystemParametersInfoW(SPI_SETMENUANIMATION, 0, (PVOID)(ULONG_PTR)Animate, 0);

    Metrics.iItemHeight = LNT_MENU_METRIC_MAX + 1;
    SetLastError(0xdeadbeef);
    ok(!SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
       "An item height over the limit was accepted, error %lu\n", GetLastError());
    Metrics.iItemHeight = 32;
    Metrics.cbSize = sizeof(Metrics) - 1;
    SetLastError(0xdeadbeef);
    ok(!SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0) && GetLastError() == ERROR_INVALID_PARAMETER,
       "A short structure was accepted, error %lu\n", GetLastError());

    ZeroMemory(&Metrics, sizeof(Metrics));
    Metrics.cbSize = sizeof(Metrics);
    Metrics.iPadding = 4;
    ok(SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Metrics, 0), "Clearing the metrics failed\n");
    ok(SystemParametersInfoW(SPI_GETLNTMENUMETRICS, 0, &Read, 0) && Read.iItemHeight == 0 && Read.iPadding == 0,
       "Metrics without an item height keep %d/%d\n", Read.iItemHeight, Read.iPadding);
    ok(OpenMenu(hwnd), "The menu after clearing the metrics did not open\n");
    ok(s_Items[0].bottom - s_Items[0].top == BaseHeight && s_Items[1].bottom - s_Items[1].top == BaseSeparator,
       "Without theme metrics the items are %ld and %ld px high instead of %d and %d as before\n",
       s_Items[0].bottom - s_Items[0].top, s_Items[1].bottom - s_Items[1].top, BaseHeight, BaseSeparator);
    ok(s_Props[0] == 0, "Without theme metrics the menu still has corner radius %Iu\n", s_Props[0]);

    SystemParametersInfoW(SPI_SETLNTMENUMETRICS, 0, &Saved, 0);
    SystemParametersInfoW(SPI_SETFLATMENU, 0, (PVOID)(ULONG_PTR)Flat, 0);
    DestroyWindow(hwnd);
}
