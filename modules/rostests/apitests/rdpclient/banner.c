/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Act on a Remote Desktop client warning once it is painted, and read its banner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdlib.h>
#include "banner.h"

#define BANNER_ICON_SIZE 32

static HHOOK QueueHook;
static HWND Window;
static BANNER_ACTION Action;

static LRESULT CALLBACK QueueProc(int code, WPARAM wParam, LPARAM lParam)
{
    const MSG *message = (const MSG *)lParam;
    HWND window = Window;
    BANNER_ACTION action = Action;
    if (code == HC_ACTION && wParam == PM_REMOVE && window && message->message == WM_APP && message->hwnd == window &&
        message->lParam == (LPARAM)window)
    {
        Window = NULL;
        Action = NULL;
        ShowWindow(window, SW_SHOWNA);
        RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        action(window);
    }
    return CallNextHookEx(QueueHook, code, wParam, lParam);
}

BOOL BannerHooksStart(void)
{
    QueueHook = SetWindowsHookExW(WH_GETMESSAGE, QueueProc, NULL, GetCurrentThreadId());
    ok(QueueHook != NULL, "SetWindowsHookEx failed: %lu\n", GetLastError());
    return QueueHook != NULL;
}

void BannerHooksStop(void)
{
    if (QueueHook)
        UnhookWindowsHookEx(QueueHook);
    QueueHook = NULL;
}

void BannerAfterPaint(HWND window, BANNER_ACTION action)
{
    ok(Window == NULL, "A dialog is already waiting for its paint\n");
    Window = window;
    Action = action;
    PostMessageW(window, WM_APP, 0, (LPARAM)window);
}

void BannerPixels(HWND window, int banner, COLORREF *icon, COLORREF *beside)
{
    HDC dc = GetDC(window);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : USER_DEFAULT_SCREEN_DPI;
    int size = MulDiv(BANNER_ICON_SIZE, dpi, USER_DEFAULT_SCREEN_DPI);
    RECT rect;
    POINT at;
    *icon = *beside = CLR_INVALID;
    if (!dc)
        return;
    GetWindowRect(GetDlgItem(window, banner), &rect);
    MapWindowPoints(NULL, window, (POINT *)&rect, 2);
    at.x = (rect.left + rect.right - size) / 2 + 1;
    at.y = (rect.top + rect.bottom - size) / 2 + 1;
    *icon = GetPixel(dc, at.x, at.y);
    *beside = GetPixel(dc, rect.left - 2, at.y);
    ReleaseDC(window, dc);
}

void ExpectBanner(COLORREF icon, COLORREF beside)
{
    if (icon == CLR_INVALID || beside == CLR_INVALID)
    {
        skip("The dialog is not on a visible desktop\n");
        return;
    }
    ok(abs(GetRValue(icon) - GetRValue(beside)) <= 8 && abs(GetGValue(icon) - GetGValue(beside)) <= 8 &&
           abs(GetBValue(icon) - GetBValue(beside)) <= 8,
       "The banner icon is drawn on 0x%06lx beside 0x%06lx\n", icon, beside);
}
