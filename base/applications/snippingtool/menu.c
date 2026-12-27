/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Win11-styled rounded popup menu (pure C)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "app.h"

#define SNIP_MENU_CLASS L"SnipTool11Menu"

typedef struct _PopupMenuState
{
    HWND         hwnd;
    const MItem *items;
    int          n;
    int          hot;
    int          width;
    int          height;
    UINT         result;
    BOOL         done;
} PopupMenuState;

static PopupMenuState s_menu;

static int ItemH(const MItem *it)
{
    return (it->flags & MIF_SEP) ? DpiScale(9) : DpiScale(34);
}

static int CalcMenuHeight(const MItem *items, int n)
{
    int h = DpiScale(8);
    int i;
    for (i = 0; i < n; i++)
        h += ItemH(&items[i]);
    return h + DpiScale(8);
}

static int CalcMenuWidth(const MItem *items, int n)
{
    HDC dc = GetDC(NULL);
    HGDIOBJ old = SelectObject(dc, g_theme.fBody);
    int w = DpiScale(160);
    int i;

    for (i = 0; i < n; i++)
    {
        SIZE sz = { 0, 0 };
        int need;
        if (items[i].flags & MIF_SEP)
            continue;
        if (items[i].text)
            GetTextExtentPoint32W(dc, items[i].text, lstrlenW(items[i].text), &sz);
        need = sz.cx + DpiScale(38) + DpiScale(28);
        if (need > w)
            w = need;
    }

    SelectObject(dc, old);
    ReleaseDC(NULL, dc);
    if (w > DpiScale(340))
        w = DpiScale(340);
    return w;
}

static int ItemAtY(int y)
{
    int cy = DpiScale(8);
    int i;
    for (i = 0; i < s_menu.n; i++)
    {
        int h = ItemH(&s_menu.items[i]);
        if (y >= cy && y < cy + h)
            return (s_menu.items[i].flags & MIF_SEP) ? -1 : i;
        cy += h;
    }
    return -1;
}

static void ItemRect(int idx, RECT *r)
{
    int cy = DpiScale(8);
    int i;
    for (i = 0; i < s_menu.n; i++)
    {
        int h = ItemH(&s_menu.items[i]);
        if (i == idx)
        {
            r->left = DpiScale(5);
            r->right = s_menu.width - DpiScale(5);
            r->top = cy;
            r->bottom = cy + h;
            return;
        }
        cy += h;
    }
    SetRectEmpty(r);
}

static void PaintMenu(HDC dc)
{
    RECT rc;
    int i;

    GetClientRect(s_menu.hwnd, &rc);
    FillRect32(dc, &rc, g_theme.cardBg);
    FillRoundRect(dc, &rc, CLR_NONE, g_theme.cardBorder, DpiScale(8));

    for (i = 0; i < s_menu.n; i++)
    {
        const MItem *it = &s_menu.items[i];
        RECT r;
        BOOL dis;
        COLORREF tc;
        RECT tr;

        ItemRect(i, &r);
        if (it->flags & MIF_SEP)
        {
            DrawHLine(dc, (r.top + r.bottom) / 2, r.left + DpiScale(6), r.right - DpiScale(6), g_theme.divider);
            continue;
        }

        dis = (it->flags & MIF_DISABLED) != 0;
        if (i == s_menu.hot && !dis)
            FillRoundRect(dc, &r, g_theme.hoverBg, CLR_NONE, DpiScale(4));

        tc = dis ? g_theme.textDis : g_theme.textMain;

        if (it->flags & (MIF_CHECKED | MIF_RADIO))
        {
            RECT ck = { r.left + DpiScale(8), r.top + DpiScale(9), r.left + DpiScale(24), r.bottom - DpiScale(9) };
            if (it->flags & MIF_RADIO)
            {
                RECT dot = { ck.left + DpiScale(5), ck.top + DpiScale(5), ck.left + DpiScale(11), ck.top + DpiScale(11) };
                FillRoundRect(dc, &dot, tc, CLR_NONE, DpiScale(3));
            }
            else
            {
                DrawGlyph(dc, &ck, IC_CHECK, tc);
            }
        }
        else if (it->icon != IC_NONE)
        {
            RECT ic = { r.left + DpiScale(8), r.top + DpiScale(9), r.left + DpiScale(24), r.bottom - DpiScale(9) };
            DrawGlyph(dc, &ic, it->icon, dis ? g_theme.textDis : g_theme.textSec);
        }

        tr.left = r.left + DpiScale(32);
        tr.top = r.top;
        tr.right = r.right - DpiScale(12);
        tr.bottom = r.bottom;
        DrawTextClip(dc, it->text, &tr,
                     (it->flags & MIF_DEFAULT) ? g_theme.fBodySemi : g_theme.fBody,
                     tc, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }
}

static LRESULT CALLBACK MenuProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        BufPaint bp;
        HDC dc = BufPaint_Begin(&bp, hdc, &ps.rcPaint);
        PaintMenu(dc);
        BufPaint_End(&bp);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RegisterMenuClass(void)
{
    static BOOL s_reg = FALSE;
    WNDCLASSW wc;

    if (s_reg)
        return;

    ZeroMemory(&wc, sizeof(wc));
    wc.style = CS_DROPSHADOW | CS_SAVEBITS;
    wc.lpfnWndProc = MenuProc;
    wc.hInstance = g_app.hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = SNIP_MENU_CLASS;
    RegisterClassW(&wc);
    s_reg = TRUE;
}

static void SetHot(int idx)
{
    if (s_menu.hot != idx)
    {
        s_menu.hot = idx;
        if (s_menu.hwnd)
            InvalidateRect(s_menu.hwnd, NULL, FALSE);
    }
}

static void MoveHot(int delta)
{
    int i;
    int start = s_menu.hot;
    if (s_menu.n <= 0)
        return;

    for (i = 0; i < s_menu.n; i++)
    {
        int cand;
        if (start < 0)
            cand = delta > 0 ? i : (s_menu.n - 1 - i);
        else
            cand = (start + delta * (i + 1) + s_menu.n * 4) % s_menu.n;

        if (!(s_menu.items[cand].flags & (MIF_SEP | MIF_DISABLED)))
        {
            SetHot(cand);
            return;
        }
    }
}

UINT Menu_Show(HWND owner, POINT screenPt, const MItem *items, int n)
{
    int x = screenPt.x;
    int y = screenPt.y;
    HMONITOR mon;
    MONITORINFO mi;
    HRGN rgn;
    MSG msg;

    if (!items || n <= 0)
        return 0;

    RegisterMenuClass();
    ZeroMemory(&s_menu, sizeof(s_menu));
    s_menu.items = items;
    s_menu.n = n;
    s_menu.hot = -1;
    s_menu.width = CalcMenuWidth(items, n);
    s_menu.height = CalcMenuHeight(items, n);

    mon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi))
    {
        if (x + s_menu.width > mi.rcWork.right)
            x = mi.rcWork.right - s_menu.width;
        if (x < mi.rcWork.left)
            x = mi.rcWork.left;
        if (y + s_menu.height > mi.rcWork.bottom)
            y = mi.rcWork.bottom - s_menu.height;
        if (y < mi.rcWork.top)
            y = mi.rcWork.top;
    }

    s_menu.hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE,
                                  SNIP_MENU_CLASS, L"", WS_POPUP,
                                  x, y, s_menu.width, s_menu.height,
                                  owner, NULL, g_app.hInst, NULL);
    if (!s_menu.hwnd)
        return 0;

    rgn = CreateRoundRectRgn(0, 0, s_menu.width + 1, s_menu.height + 1, DpiScale(10), DpiScale(10));
    if (rgn)
        SetWindowRgn(s_menu.hwnd, rgn, TRUE);

    ShowWindow(s_menu.hwnd, SW_SHOWNOACTIVATE);
    SetCapture(owner);

    while (!s_menu.done && GetMessageW(&msg, NULL, 0, 0))
    {
        switch (msg.message)
        {
        case WM_MOUSEMOVE:
        {
            POINT scr = msg.pt;
            RECT wr;
            GetWindowRect(s_menu.hwnd, &wr);
            if (PtInRect(&wr, scr))
                SetHot(ItemAtY(scr.y - wr.top));
            else
                SetHot(-1);
            break;
        }
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        {
            POINT scr = msg.pt;
            RECT wr;
            GetWindowRect(s_menu.hwnd, &wr);
            if (!PtInRect(&wr, scr))
            {
                s_menu.result = 0;
                s_menu.done = TRUE;
            }
            break;
        }
        case WM_LBUTTONUP:
        {
            POINT scr = msg.pt;
            RECT wr;
            GetWindowRect(s_menu.hwnd, &wr);
            if (PtInRect(&wr, scr))
            {
                int idx = ItemAtY(scr.y - wr.top);
                if (idx >= 0 && !(s_menu.items[idx].flags & MIF_DISABLED))
                {
                    s_menu.result = s_menu.items[idx].id;
                    s_menu.done = TRUE;
                }
            }
            else
            {
                s_menu.result = 0;
                s_menu.done = TRUE;
            }
            break;
        }
        case WM_KEYDOWN:
            if (msg.wParam == VK_ESCAPE)
            {
                s_menu.result = 0;
                s_menu.done = TRUE;
            }
            else if (msg.wParam == VK_DOWN)
            {
                MoveHot(1);
            }
            else if (msg.wParam == VK_UP)
            {
                MoveHot(-1);
            }
            else if (msg.wParam == VK_RETURN && s_menu.hot >= 0)
            {
                s_menu.result = s_menu.items[s_menu.hot].id;
                s_menu.done = TRUE;
            }
            break;

        case WM_ACTIVATE:
        case WM_ACTIVATEAPP:
            if (LOWORD(msg.wParam) == WA_INACTIVE)
            {
                s_menu.result = 0;
                s_menu.done = TRUE;
            }
            break;

        case WM_CAPTURECHANGED:
            s_menu.done = TRUE;
            break;

        default:
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            break;
        }
    }

    if (GetCapture() == owner)
        ReleaseCapture();
    if (s_menu.hwnd)
    {
        DestroyWindow(s_menu.hwnd);
        s_menu.hwnd = NULL;
    }

    return s_menu.result;
}

UINT Menu_ShowBelow(HWND owner, const RECT *anchorClient, const MItem *items, int n)
{
    POINT pt = { anchorClient->left, anchorClient->bottom + DpiScale(4) };
    ClientToScreen(owner, &pt);
    return Menu_Show(owner, pt, items, n);
}
