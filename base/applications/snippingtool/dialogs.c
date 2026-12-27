/*
 * PROJECT:     LiberNT Snipping Tool
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Win11-styled modal dialogs (custom delay input)
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "app.h"

#define SNIP_DLG_CLASS L"SnipTool11Dialog"

typedef struct _DelayDlgState
{
    HWND     hwnd;
    HWND     owner;
    HWND     edit;
    HBRUSH   editBg;
    BtnStrip btns;
    int      value;
    BOOL     accepted;
    BOOL     done;
} DelayDlgState;

static void LayoutDelayDlg(DelayDlgState *d)
{
    RECT rc;
    RECT ba;

    GetClientRect(d->hwnd, &rc);
    ba.left = rc.left + DpiScale(16);
    ba.right = rc.right - DpiScale(16);
    ba.top = rc.bottom - DpiScale(52);
    ba.bottom = rc.bottom - DpiScale(8);
    BtnStrip_LayoutRight(&d->btns, &ba, DpiScale(8));

    if (d->edit)
    {
        MoveWindow(d->edit, DpiScale(24), DpiScale(62), DpiScale(120), DpiScale(26), TRUE);
    }
}

static void AcceptDelayDlg(DelayDlgState *d)
{
    WCHAR buf[16] = L"";
    int v;

    if (d->edit)
        GetWindowTextW(d->edit, buf, ARRAYSIZE(buf));

    v = _wtoi(buf);
    if (v < 0) v = 0;
    if (v > 60) v = 60;
    d->value = v;
    d->accepted = TRUE;
    d->done = TRUE;
}

static LRESULT CALLBACK DelayDlgProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    DelayDlgState *d = (DelayDlgState *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg)
    {
    case WM_NCCREATE:
    {
        CREATESTRUCTW *cs = (CREATESTRUCTW *)lp;
        d = (DelayDlgState *)cs->lpCreateParams;
        d->hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)d);
        return TRUE;
    }

    case WM_CREATE:
    {
        WCHAR init[16];
        BtnStrip_Init(&d->btns, hwnd);
        BtnStrip_Add(&d->btns, IDOK, L"OK", IC_NONE, BS_ACCENT, TRUE);
        BtnStrip_Add(&d->btns, IDCANCEL, L"Cancel", IC_NONE, BS_OUTLINE, TRUE);

        d->editBg = CreateSolidBrush(g_theme.inputBg);
        d->edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                  WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_NUMBER | ES_AUTOHSCROLL,
                                  DpiScale(24), DpiScale(62), DpiScale(120), DpiScale(26),
                                  hwnd, (HMENU)(UINT_PTR)IDC_DELAY_EDIT,
                                  g_app.hInst, NULL);
        if (d->edit)
        {
            SendMessageW(d->edit, WM_SETFONT, (WPARAM)g_theme.fBody, TRUE);
            SendMessageW(d->edit, EM_SETLIMITTEXT, 2, 0);
            StringCchPrintfW(init, ARRAYSIZE(init), L"%d", d->value);
            SetWindowTextW(d->edit, init);
        }
        DwmSetWindowAttribute(hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &g_theme.dark, sizeof(g_theme.dark));
        LayoutDelayDlg(d);
        return 0;
    }

    case WM_SIZE:
        LayoutDelayDlg(d);
        return 0;

    case WM_CTLCOLOREDIT:
    {
        HDC hdc = (HDC)wp;
        SetTextColor(hdc, g_theme.textMain);
        SetBkColor(hdc, g_theme.inputBg);
        return (LRESULT)(d->editBg ? d->editBg : GetStockObject(WHITE_BRUSH));
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        BufPaint bp;
        HDC dc = BufPaint_Begin(&bp, hdc, &ps.rcPaint);
        RECT rc, br, lbl, hint;

        GetClientRect(hwnd, &rc);
        FillRect32(dc, &ps.rcPaint, g_theme.cardBg);

        lbl.left = DpiScale(24);
        lbl.top = DpiScale(18);
        lbl.right = rc.right - DpiScale(24);
        lbl.bottom = DpiScale(42);
        DrawTextClip(dc, L"Custom delay (seconds, 0 - 60):", &lbl,
                     g_theme.fBodySemi, g_theme.textMain,
                     DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        hint.left = DpiScale(156);
        hint.top = DpiScale(62);
        hint.right = rc.right - DpiScale(24);
        hint.bottom = DpiScale(88);
        DrawTextClip(dc, L"seconds", &hint, g_theme.fBody, g_theme.textSec,
                     DT_LEFT | DT_SINGLELINE | DT_VCENTER);

        br.left = rc.left;
        br.top = rc.bottom - DpiScale(56);
        br.right = rc.right;
        br.bottom = rc.bottom;
        FillRect32(dc, &br, g_theme.dark ? Blend(g_theme.cardBg, RGB(0, 0, 0), 18)
                                     : Blend(g_theme.cardBg, RGB(0, 0, 0), 3));
        DrawHLine(dc, br.top, br.left, br.right, g_theme.divider);

        BtnStrip_Paint(&d->btns, dc);

        BufPaint_End(&bp);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        int id = BtnStrip_OnMouse(&d->btns, msg, pt);
        if (id == IDOK)
        {
            AcceptDelayDlg(d);
            return 0;
        }
        if (id == IDCANCEL)
        {
            d->accepted = FALSE;
            d->done = TRUE;
            return 0;
        }
        return 0;
    }

    case WM_CLOSE:
        d->accepted = FALSE;
        d->done = TRUE;
        return 0;

    case WM_DESTROY:
        if (d->editBg)
        {
            DeleteObject(d->editBg);
            d->editBg = NULL;
        }
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void RegisterDlgClass(void)
{
    static BOOL s_reg = FALSE;
    WNDCLASSW wc;

    if (s_reg)
        return;

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = DelayDlgProc;
    wc.hInstance = g_app.hInst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = SNIP_DLG_CLASS;
    RegisterClassW(&wc);
    s_reg = TRUE;
}

BOOL Dialog_CustomDelay(HWND owner, int *delaySec)
{
    DelayDlgState d;
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    DWORD exStyle = WS_EX_DLGMODALFRAME;
    RECT adj = { 0, 0, DpiScale(340), DpiScale(162) };
    int ww, wh, x, y;
    RECT orc;
    HMONITOR mon;
    MONITORINFO mi;
    MSG msg;

    RegisterDlgClass();
    ZeroMemory(&d, sizeof(d));
    d.owner = owner;
    d.value = (delaySec && *delaySec >= 0 && *delaySec <= 60) ? *delaySec : 3;

    AdjustWindowRectEx(&adj, style, FALSE, exStyle);
    ww = adj.right - adj.left;
    wh = adj.bottom - adj.top;

    GetWindowRect(owner, &orc);
    x = orc.left + ((orc.right - orc.left) - ww) / 2;
    y = orc.top + ((orc.bottom - orc.top) - wh) / 2;

    mon = MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST);
    ZeroMemory(&mi, sizeof(mi));
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(mon, &mi))
    {
        if (x < mi.rcWork.left) x = mi.rcWork.left;
        if (y < mi.rcWork.top) y = mi.rcWork.top;
        if (x + ww > mi.rcWork.right) x = mi.rcWork.right - ww;
        if (y + wh > mi.rcWork.bottom) y = mi.rcWork.bottom - wh;
    }

    EnableWindow(owner, FALSE);
    CreateWindowExW(exStyle, SNIP_DLG_CLASS, L"Custom Delay", style,
                    x, y, ww, wh, owner, NULL, g_app.hInst, &d);

    ShowWindow(d.hwnd, SW_SHOW);
    SetForegroundWindow(d.hwnd);
    if (d.edit)
    {
        SetFocus(d.edit);
        SendMessageW(d.edit, EM_SETSEL, 0, -1);
    }

    while (!d.done && GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_KEYDOWN)
        {
            if (msg.wParam == VK_ESCAPE)
            {
                d.accepted = FALSE;
                d.done = TRUE;
                continue;
            }
            if (msg.wParam == VK_RETURN)
            {
                AcceptDelayDlg(&d);
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    EnableWindow(owner, TRUE);
    if (d.hwnd)
        DestroyWindow(d.hwnd);
    SetForegroundWindow(owner);

    if (d.accepted && delaySec)
        *delaySec = d.value;

    return d.accepted;
}
