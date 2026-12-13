/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test where TrackPopupMenu places a popup menu that does not fit below or beside its point
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

static RECT s_MenuRect, s_MenuClient, s_FirstItem;
static HMENU s_hTrackMenu;
static BOOL s_MenuSeen;

static LRESULT CALLBACK
PlacementOwnerProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    if (uMsg == WM_ENTERIDLE && wParam == MSGF_MENU)
    {
        HWND hwndMenu = FindWindowW(L"#32768", NULL);

        if (!s_MenuSeen && hwndMenu && IsWindowVisible(hwndMenu))
        {
            GetWindowRect(hwndMenu, &s_MenuRect);
            GetClientRect(hwndMenu, &s_MenuClient);
            if (s_hTrackMenu)
                GetMenuItemRect(NULL, s_hTrackMenu, 0, &s_FirstItem);
            s_MenuSeen = TRUE;
            EndMenu();
        }
        return 0;
    }
    if (uMsg == WM_MEASUREITEM)
    {
        MEASUREITEMSTRUCT *pmis = (MEASUREITEMSTRUCT *)lParam;

        pmis->itemWidth = 80;
        pmis->itemHeight = (UINT)pmis->itemData;
        return TRUE;
    }
    if (uMsg == WM_DRAWITEM)
        return TRUE;
    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

static BOOL
TrackAt(HWND hwnd, UINT cItems, UINT uFlags, INT x, INT y, RECT *prcMenu)
{
    HMENU hMenu = CreatePopupMenu();
    UINT i;

    for (i = 0; i < cItems; i++)
        AppendMenuW(hMenu, MF_STRING, 100 + i, L"Placement item");
    s_MenuSeen = FALSE;
    SetRectEmpty(&s_MenuRect);
    SetRectEmpty(&s_FirstItem);
    s_hTrackMenu = hMenu;
    TrackPopupMenu(hMenu, uFlags, x, y, 0, hwnd, NULL);
    s_hTrackMenu = NULL;
    DestroyMenu(hMenu);
    *prcMenu = s_MenuRect;
    return s_MenuSeen;
}

static BOOL
TrackOwnerDrawn(HWND hwnd, UINT cItems, UINT cyItem, INT x, INT y, RECT *prcMenu)
{
    HMENU hMenu = CreatePopupMenu();
    UINT i;

    for (i = 0; i < cItems; i++)
        AppendMenuW(hMenu, MF_OWNERDRAW, 100 + i, (LPCWSTR)(ULONG_PTR)cyItem);
    s_MenuSeen = FALSE;
    SetRectEmpty(&s_MenuRect);
    SetRectEmpty(&s_FirstItem);
    s_hTrackMenu = hMenu;
    TrackPopupMenu(hMenu, 0, x, y, 0, hwnd, NULL);
    s_hTrackMenu = NULL;
    DestroyMenu(hMenu);
    *prcMenu = s_MenuRect;
    return s_MenuSeen;
}

static VOID
CheckHeightCap(HWND hwnd, const MONITORINFO *pMonitor, const RECT *prcWork)
{
    static const struct { UINT Items; UINT Height; } Cases[] =
    {
        { 20, 0 }, { 40, 0 }, { 100, 0 }, { 100, 10 }, { 100, 20 }, { 100, 37 }, { 28, 20 }, { 29, 20 }, { 30, 20 },
    };
    LONG cyMonitor = pMonitor->rcMonitor.bottom - pMonitor->rcMonitor.top;
    RECT Menu;
    UINT i, j;
    INT y;

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        for (j = 0; j < 2; j++)
        {
            LONG cyFrame = 2 * GetSystemMetrics(SM_CYDLGFRAME), cyArrow = GetSystemMetrics(SM_CYVSCROLL);
            LONG cyItem, cyTop, cyExpected;
            BOOL bOpened;

            y = j ? prcWork->bottom + 10 : prcWork->top + 10;
            if (Cases[i].Height)
                bOpened = TrackOwnerDrawn(hwnd, Cases[i].Items, Cases[i].Height, prcWork->left + 100, y, &Menu);
            else
                bOpened = TrackAt(hwnd, Cases[i].Items, 0, prcWork->left + 100, y, &Menu);
            ok(bOpened, "The menu of %u items of height %u did not open\n", Cases[i].Items, Cases[i].Height);
            cyItem = s_FirstItem.bottom - s_FirstItem.top;
            cyTop = s_FirstItem.top - Menu.top;
            trace("%u items of height %u from y %d: %ld,%ld-%ld,%ld, %ld tall, client %ld tall, first item %ld,%ld-%ld,%ld\n",
                  Cases[i].Items, Cases[i].Height, y, Menu.left, Menu.top, Menu.right, Menu.bottom,
                  Menu.bottom - Menu.top, s_MenuClient.bottom - s_MenuClient.top, s_FirstItem.left, s_FirstItem.top,
                  s_FirstItem.right, s_FirstItem.bottom);
            ok(Menu.top >= pMonitor->rcMonitor.top && Menu.bottom <= pMonitor->rcMonitor.bottom,
               "The menu of %u items of height %u from y %d is at %ld,%ld-%ld,%ld, outside the monitor\n",
               Cases[i].Items, Cases[i].Height, y, Menu.left, Menu.top, Menu.right, Menu.bottom);
            ok(!Cases[i].Height || cyItem == (LONG)Cases[i].Height, "The first item is %ld tall instead of %u\n",
               cyItem, Cases[i].Height);
            if (cyItem <= 0)
                continue;
            if ((LONG)Cases[i].Items * cyItem + cyFrame <= cyMonitor)
            {
                ok(Menu.bottom - Menu.top == (LONG)Cases[i].Items * cyItem + cyFrame && cyTop == cyFrame / 2,
                   "The menu of %u items of %ld px that fits the monitor is %ld tall with its first item %ld px "
                   "below its top instead of %ld tall\n", Cases[i].Items, cyItem, Menu.bottom - Menu.top, cyTop,
                   (LONG)Cases[i].Items * cyItem + cyFrame);
                continue;
            }
            ok(cyTop == cyFrame / 2 + cyArrow,
               "The first item of the menu of %u items of %ld px is %ld px below its top instead of %ld, under a "
               "scroll arrow\n", Cases[i].Items, cyItem, cyTop, cyFrame / 2 + cyArrow);
            cyExpected = cyFrame + 2 * cyArrow + (cyMonitor - cyFrame - 2 * cyArrow) / cyItem * cyItem;
            ok(Menu.bottom - Menu.top == cyExpected,
               "The menu of %u items of %ld px taller than the monitor is %ld tall instead of %ld, the whole items "
               "that fit between its scroll arrows\n", Cases[i].Items, cyItem, Menu.bottom - Menu.top, cyExpected);
        }
    }
}

static VOID
WorkArea(RECT *prcWork)
{
    SystemParametersInfoW(SPI_GETWORKAREA, 0, prcWork, 0);
}

START_TEST(TrackPopupMenuPlacement)
{
    WNDCLASSW Class = { 0 };
    MONITORINFO Monitor = { sizeof(Monitor) };
    RECT Work, SavedWork, Menu;
    BOOL bOwnWork = FALSE;
    HWND hwnd;
    INT x, y, Tall;

    Class.lpfnWndProc = PlacementOwnerProc;
    Class.hInstance = GetModuleHandleW(NULL);
    Class.lpszClassName = L"TrackPopupMenuPlacement";
    RegisterClassW(&Class);
    hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, Class.lpszClassName, L"Placement", WS_POPUP | WS_VISIBLE, 0, 0, 40, 40,
                           NULL, NULL, Class.hInstance, NULL);
    ok(hwnd != NULL, "The owner window could not be created\n");
    if (!hwnd)
        return;
    SetForegroundWindow(hwnd);
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &Monitor);
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &SavedWork, 0);
    Work = SavedWork;
    if (Monitor.rcMonitor.bottom - Work.bottom < 76)
    {
        Work.bottom = Monitor.rcMonitor.bottom - 76;
        bOwnWork = SystemParametersInfoW(SPI_SETWORKAREA, 0, &Work, 0);
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &Work, 0);
    }
    Tall = 10;
    WorkArea(&Work);
    x = Work.left + 100;
    y = Work.bottom - 10;
    ok(TrackAt(hwnd, Tall, 0, x, y, &Menu), "The menu did not open\n");
    ok(Menu.left == x && Menu.bottom == y && Menu.bottom - Menu.top > Work.bottom - y,
       "A menu taller than the space below its point is at %ld,%ld-%ld,%ld instead of ending at the point %d,%d\n",
       Menu.left, Menu.top, Menu.right, Menu.bottom, x, y);
    ok(TrackAt(hwnd, Tall, TPM_BOTTOMALIGN, x, y, &Menu), "The bottom-aligned menu did not open\n");
    ok(Menu.left == x && Menu.bottom == y, "A bottom-aligned menu is at %ld,%ld-%ld,%ld instead of ending at %d,%d\n",
       Menu.left, Menu.top, Menu.right, Menu.bottom, x, y);
    WorkArea(&Work);
    y = Work.top + 10;
    ok(TrackAt(hwnd, Tall, TPM_BOTTOMALIGN, x, y, &Menu), "The bottom-aligned menu did not open\n");
    ok(Menu.top == Work.top && Menu.bottom - Menu.top > y - Work.top,
       "A bottom-aligned menu taller than the space above its point is at %ld,%ld-%ld,%ld instead of at the top of "
       "the work area %ld\n", Menu.left, Menu.top, Menu.right, Menu.bottom, Work.top);
    WorkArea(&Work);
    y = Work.bottom - 10;
    ok(TrackAt(hwnd, 3, 0, x, y, &Menu), "The short menu did not open\n");
    ok(Menu.bottom == y && Menu.bottom - Menu.top > Work.bottom - y &&
           Menu.bottom - Menu.top <= Monitor.rcMonitor.bottom - y,
       "A menu that fits the monitor but not the work area below its point is at %ld,%ld-%ld,%ld instead of ending "
       "at %d\n", Menu.left, Menu.top, Menu.right, Menu.bottom, y);
    WorkArea(&Work);
    y = Work.bottom + 10;
    ok(TrackAt(hwnd, 3, 0, x, y, &Menu), "The short menu did not open\n");
    ok(Menu.bottom == y && Menu.bottom - Menu.top > Monitor.rcMonitor.bottom - y,
       "A menu below the work area that does not fit the monitor is at %ld,%ld-%ld,%ld instead of ending at %d\n",
       Menu.left, Menu.top, Menu.right, Menu.bottom, y);
    WorkArea(&Work);
    x = Work.right - 10;
    y = Work.top + 100;
    ok(TrackAt(hwnd, 3, 0, x, y, &Menu), "The short menu did not open\n");
    ok(Menu.right == Work.right && Menu.top == y,
       "A menu wider than the space right of its point is at %ld,%ld-%ld,%ld instead of against the right edge %ld\n",
       Menu.left, Menu.top, Menu.right, Menu.bottom, Work.right);
    WorkArea(&Work);
    x = Work.right - 10;
    y = Work.bottom - 10;
    ok(TrackAt(hwnd, Tall, 0, x, y, &Menu), "The menu did not open\n");
    ok(Menu.right == Work.right && Menu.bottom == y,
       "A menu at the bottom right corner is at %ld,%ld-%ld,%ld instead of against the right edge %ld and ending at "
       "%d\n", Menu.left, Menu.top, Menu.right, Menu.bottom, Work.right, y);
    WorkArea(&Work);
    trace("Monitor %ld,%ld-%ld,%ld, work area %ld,%ld-%ld,%ld, SM_CYSCREEN %d, SM_CYMENU %d, SM_CYVSCROLL %d, "
          "SM_CYDLGFRAME %d\n", Monitor.rcMonitor.left, Monitor.rcMonitor.top, Monitor.rcMonitor.right,
          Monitor.rcMonitor.bottom, Work.left, Work.top, Work.right, Work.bottom, GetSystemMetrics(SM_CYSCREEN),
          GetSystemMetrics(SM_CYMENU), GetSystemMetrics(SM_CYVSCROLL), GetSystemMetrics(SM_CYDLGFRAME));
    CheckHeightCap(hwnd, &Monitor, &Work);

    if (bOwnWork)
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &SavedWork, 0);
    DestroyWindow(hwnd);
}
