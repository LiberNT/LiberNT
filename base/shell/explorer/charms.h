/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Metro right edge shortcuts and clock
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#pragma once

#include <shellframe.h>

typedef CWinTraits<WS_POPUP, WS_EX_TOOLWINDOW | WS_EX_TOPMOST> CCharmTraits;

class CCharmClock : public CWindowImpl<CCharmClock, CWindow, CCharmTraits>
{
public:
    DECLARE_WND_CLASS_EX(L"LiberNT.CharmClock", 0, 0)

    static void Label(HDC dc, LPCWSTR text, RECT rect, int pixels, int weight)
    {
        HFONT font = CreateFontW(-pixels, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ old = font ? SelectObject(dc, font) : NULL;
        DrawTextW(dc, text, -1, &rect, DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS | DT_CENTER);
        if (old)
            SelectObject(dc, old);
        if (font)
            DeleteObject(font);
    }

    LRESULT Paint(UINT, WPARAM, LPARAM, BOOL &)
    {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(&ps);
        RECT rect;
        GetClientRect(&rect);
        FillRect(dc, &rect, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255,255,255));
        SYSTEMTIME now;
        GetLocalTime(&now);
        WCHAR time[48] = {}, day[64] = {}, date[64] = {};
        GetTimeFormatW(LOCALE_USER_DEFAULT, TIME_NOSECONDS, &now, NULL, time, _countof(time));
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &now, L"dddd", day, _countof(day));
        GetDateFormatW(LOCALE_USER_DEFAULT, 0, &now, L"MMMM d", date, _countof(date));
        RECT left = rect;
        left.right = rect.right * 3 / 5;
        Label(dc, time, left, min(rect.bottom * 11 / 20, left.right / max(lstrlenW(time) * 55 / 100, 1)), FW_LIGHT);
        rect.left = left.right;
        RECT upper = rect;
        upper.top = rect.bottom / 4;
        upper.bottom = rect.bottom / 2;
        Label(dc, day, upper, rect.bottom / 5, FW_LIGHT);
        OffsetRect(&upper, 0, rect.bottom / 4);
        Label(dc, date, upper, rect.bottom / 5, FW_LIGHT);
        EndPaint(&ps);
        return 0;
    }

    BEGIN_MSG_MAP(CCharmClock)
        MESSAGE_HANDLER(WM_PAINT, Paint)
    END_MSG_MAP()
};

class CMetroCharms : public CWindowImpl<CMetroCharms, CWindow, CCharmTraits>
{
    BOOL m_Started = FALSE, m_Keyboard = FALSE;
    HICON m_Icons[5] = {};
    INT m_Hot = -1, m_Pressed = -1, m_Width = 0, m_Height = 0;
    CCharmClock m_Clock;

    INT Hit(POINT pt)
    {
        for (INT i = 0; i < (INT)_countof(m_Icons); ++i)
        {
            RECT rect = ShellCharmButton(m_Width, m_Height, i);
            if (PtInRect(&rect, pt))
                return i;
        }
        return -1;
    }

    void Select(INT next)
    {
        if (m_Hot != next)
        {
            m_Hot = next;
            InvalidateRect(NULL, FALSE);
        }
    }

    void Activate(INT item)
    {
        HWND tray = ::GetWindow(m_hWnd, GW_OWNER);
        Close();
        switch (item)
        {
            case 0:
                ::PostMessageW(tray, WM_APP_START_SEARCH, 0, 0);
                break;
            case 1:
            {
                WCHAR path[MAX_PATH];
                if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_COMMON_DOCUMENTS | CSIDL_FLAG_CREATE,
                                               NULL, SHGFP_TYPE_CURRENT, path)))
                    ShellExecuteW(NULL, L"open", path, NULL, NULL, SW_SHOWNORMAL);
                break;
            }
            case 2:
                ::PostMessageW(tray, TWM_OPENSTARTMENU, 0, 0);
                break;
            case 3:
                ShellExecuteW(NULL, L"open", L"ms-settings:devices", NULL, NULL, SW_SHOWNORMAL);
                break;
            case 4:
                ShellExecuteW(NULL, L"open", L"ms-settings:", NULL, NULL, SW_SHOWNORMAL);
                break;
        }
    }

public:
    DECLARE_WND_CLASS_EX(L"LiberNT.Charms", 0, 0)

    BOOL Visible() const
    {
        return m_hWnd && ::IsWindowVisible(m_hWnd);
    }

    void Close()
    {
        if (!m_hWnd)
            return;
        KillTimer(1);
        if (::GetCapture() == m_hWnd)
            ReleaseCapture();
        if (m_Clock.IsWindow())
            m_Clock.ShowWindow(SW_HIDE);
        if (Visible())
            ShowWindow(SW_HIDE);
        m_Hot = m_Pressed = -1;
    }

    void Reset()
    {
        Close();
        if (m_hWnd)
            DestroyWindow();
    }

    void Open(HWND tray, const RECT &screen, BOOL keyboard)
    {
        INT w = min(ShellScaleForDpi(86), (screen.bottom - screen.top) / 5);
        if (m_hWnd && m_Width != w)
            Reset();
        m_Width = w;
        m_Height = screen.bottom - screen.top;
        if (!m_hWnd && !Create(tray, CWindow::rcDefault, NULL))
            return;
        m_Keyboard = keyboard;
        m_Hot = keyboard ? 0 : -1;
        m_Pressed = -1;
        SetWindowPos(HWND_TOPMOST, screen.right - w, screen.top, w, m_Height, SWP_SHOWWINDOW | SWP_NOACTIVATE);
        if (keyboard)
        {
            ::SetForegroundWindow(m_hWnd);
            ::SetFocus(m_hWnd);
        }
        InvalidateRect(NULL, FALSE);
        if (!m_Clock.IsWindow())
            m_Clock.Create(m_hWnd, CWindow::rcDefault, NULL, WS_POPUP,
                           WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT);
        if (m_Clock.IsWindow())
        {
            INT width = min(w * 5, screen.right - screen.left - w * 2);
            INT height = w * 7 / 5;
            if (width > 0)
                m_Clock.SetWindowPos(HWND_TOPMOST, screen.left + w / 3, screen.bottom - height - w / 3,
                                     width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
            m_Clock.InvalidateRect(NULL, FALSE);
        }
        SetTimer(1, 1000, NULL);
    }

    void CheckPointer(POINT pt)
    {
        if (!m_Keyboard && m_Pressed < 0 && Visible())
        {
            RECT rect;
            GetWindowRect(&rect);
            if (!PtInRect(&rect, pt))
                Close();
        }
    }

    LRESULT Init(UINT, WPARAM, LPARAM, BOOL &)
    {
        static LPCWSTR const glyphs[] = {L"search_16_regular", L"share_20_regular", L"apps_20_regular",
                                         L"phone_laptop_20_regular", L"settings_24_regular"};
        m_Started = ShellFrame::Startup();
        if (m_Started)
            for (UINT i = 0; i < _countof(m_Icons); ++i)
                m_Icons[i] = ShellFrame::CreateGlyphIcon(glyphs[i], m_Width * 2 / 5, RGB(255,255,255));
        return 0;
    }

    LRESULT Cleanup(UINT, WPARAM, LPARAM, BOOL &)
    {
        for (HICON &icon : m_Icons)
        {
            if (icon)
                DestroyIcon(icon);
            icon = NULL;
        }
        if (m_Started)
            ShellFrame::Shutdown();
        m_Started = FALSE;
        return 0;
    }

    LRESULT Paint(UINT, WPARAM, LPARAM, BOOL &)
    {
        static const UINT names[] =
        {
            IDS_SM2_FIND, IDS_SM2_SHARED, IDS_START, IDS_SM2_DEVICES, IDS_SM2_SETTINGS
        };
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(&ps);
        RECT client;
        GetClientRect(&client);
        FillRect(dc, &client, (HBRUSH)GetStockObject(BLACK_BRUSH));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255,255,255));

        for (INT i = 0; i < (INT)_countof(m_Icons); ++i)
        {
            RECT rect = ShellCharmButton(m_Width, m_Height, i);
            if (i == m_Hot)
            {
                SetDCBrushColor(dc, m_Pressed == i ? RGB(81,52,164) : RGB(58,58,58));
                FillRect(dc, &rect, (HBRUSH)GetStockObject(DC_BRUSH));
            }
            INT side = m_Width * 2 / 5;
            if (m_Icons[i])
                DrawIconEx(dc, (m_Width - side) / 2, rect.top + m_Width / 6, m_Icons[i],
                           side, side, 0, NULL, DI_NORMAL);
            WCHAR title[64] = {};
            LoadStringW(hExplorerInstance, names[i], title, _countof(title));
            rect.top += m_Width * 3 / 5;
            rect.bottom -= m_Width / 12;
            CCharmClock::Label(dc, title, rect, m_Width / 6, FW_NORMAL);
        }
        EndPaint(&ps);
        return 0;
    }

    LRESULT Mouse(UINT msg, WPARAM, LPARAM lp, BOOL &)
    {
        POINT cursor = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        m_Keyboard = FALSE;
        Select(Hit(cursor));
        if (msg == WM_LBUTTONDOWN)
        {
            m_Pressed = m_Hot;
            SetCapture();
            InvalidateRect(NULL, FALSE);
        }
        else if (msg == WM_LBUTTONUP)
        {
            INT pressed = m_Pressed;
            m_Pressed = -1;
            if (::GetCapture() == m_hWnd)
                ReleaseCapture();
            if (m_Hot >= 0 && m_Hot == pressed)
                Activate(m_Hot);
            else
                InvalidateRect(NULL, FALSE);
        }
        return 0;
    }

    LRESULT Key(UINT, WPARAM key, LPARAM, BOOL &)
    {
        m_Keyboard = TRUE;
        if (key == VK_DOWN || key == VK_TAB || key == VK_UP)
        {
            bool up = key == VK_UP || (key == VK_TAB && (GetKeyState(VK_SHIFT) & 0x8000));
            Select(m_Hot < 0 ? (up ? 4 : 0) : (m_Hot + (up ? 4 : 1)) % 5);
        }
        else if ((key == VK_RETURN || key == VK_SPACE) && m_Hot >= 0)
            Activate(m_Hot);
        else if (key == VK_ESCAPE)
            Close();
        return 0;
    }

    LRESULT OnChange(UINT msg, WPARAM wp, LPARAM, BOOL &handled)
    {
        if (msg == WM_CAPTURECHANGED)
        {
            m_Pressed = -1;
            InvalidateRect(NULL, FALSE);
        }
        else if (msg == WM_TIMER)
        {
            if (m_Clock.IsWindow())
                m_Clock.InvalidateRect(NULL, FALSE);
        }
        else if (msg != WM_ACTIVATE || LOWORD(wp) == WA_INACTIVE)
            Close();
        handled = FALSE;
        return 0;
    }

    BEGIN_MSG_MAP(CMetroCharms)
        MESSAGE_HANDLER(WM_CREATE, Init)
        MESSAGE_HANDLER(WM_DESTROY, Cleanup)
        MESSAGE_HANDLER(WM_PAINT, Paint)
        MESSAGE_HANDLER(WM_MOUSEMOVE, Mouse)
        MESSAGE_HANDLER(WM_LBUTTONDOWN, Mouse)
        MESSAGE_HANDLER(WM_LBUTTONUP, Mouse)
        MESSAGE_HANDLER(WM_KEYDOWN, Key)
        MESSAGE_HANDLER(WM_CAPTURECHANGED, OnChange)
        MESSAGE_HANDLER(WM_ACTIVATE, OnChange)
        MESSAGE_HANDLER(WM_DISPLAYCHANGE, OnChange)
        MESSAGE_HANDLER(WM_TIMER, OnChange)
    END_MSG_MAP()
};
