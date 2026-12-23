/*
 * PROJECT:     LiberNT Explorer
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The page in the place of a folder that is not there yet
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "cabinet.h"
#include "folderpage.h"
#include <libernt/logonprompt.h>

#define PAGE_CLASS L"CabinetFolderPage"
#define IDT_SPINNER 1
#define SPINNER_INTERVAL_MS 90
#define SPINNER_DOTS 8

CFolderPage::CFolderPage() :
    m_hwnd(NULL), m_Title(NULL), m_Text(NULL), m_Retry(NULL), m_TitleFont(NULL), m_TextFont(NULL), m_Brush(NULL),
    m_State(FolderWaitIdle), m_Spinner(), m_Frame(0)
{
}

CFolderPage::~CFolderPage()
{
    if (m_hwnd)
        DestroyWindow(m_hwnd);
    if (m_Brush)
        DeleteObject(m_Brush);
}

int
CFolderPage::Scale(int value) const
{
    return MulDiv(value, GetDpiForWindow(m_hwnd), 96);
}

BOOL
CFolderPage::Create(HWND parent)
{
    WNDCLASSEXW wc = { sizeof(wc) };
    WCHAR text[64];

    wc.lpfnWndProc = WindowProc;
    wc.hInstance = CabinetModule();
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszClassName = PAGE_CLASS;
    RegisterClassExW(&wc);
    if (!CreateWindowExW(WS_EX_CONTROLPARENT, PAGE_CLASS, NULL, WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0,
                         parent, NULL, CabinetModule(), this))
        return FALSE;
    m_Title = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | WS_VISIBLE | SS_CENTER | SS_NOPREFIX, 0, 0, 0, 0, m_hwnd,
                              NULL, CabinetModule(), NULL);
    m_Text = CreateWindowExW(0, WC_STATICW, NULL, WS_CHILD | WS_VISIBLE | SS_CENTER | SS_NOPREFIX, 0, 0, 0, 0, m_hwnd,
                             NULL, CabinetModule(), NULL);
    LoadStringW(CabinetModule(), IDS_CAB_TRY_AGAIN, text, _countof(text));
    m_Retry = CreateWindowExW(0, WC_BUTTONW, text, WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0, m_hwnd,
                              (HMENU)IDC_CABINET_RETRY, CabinetModule(), NULL);
    return m_Title && m_Text && m_Retry;
}

static void
FolderPageErrorText(DWORD error, PWSTR text, DWORD chars)
{
    HMODULE credUi = LoadLibraryW(L"credui.dll");
    PLNT_NETWORK_ERROR explain = credUi ? (PLNT_NETWORK_ERROR)GetProcAddress(credUi, LNT_NETWORK_ERROR_ENTRY) : NULL;

    if (!explain || !explain(error, text, chars))
        text[0] = UNICODE_NULL;
    if (credUi)
        FreeLibrary(credUi);
}

void
CFolderPage::Show(FOLDER_WAIT_STATE state, PCWSTR name, DWORD error)
{
    WCHAR format[128], title[MAX_PATH + 128], text[512] = L"";
    UINT id = state == FolderWaitSpinner ? IDS_CAB_CONNECTING :
              state == FolderWaitStopped ? IDS_CAB_STOPPED : IDS_CAB_CANNOT_OPEN;

    if (state != FolderWaitSpinner && state != FolderWaitStopped && state != FolderWaitFailed)
    {
        Hide();
        return;
    }
    LoadStringW(CabinetModule(), id, format, _countof(format));
    StringCchPrintfW(title, _countof(title), format, name);
    if (state == FolderWaitFailed)
        FolderPageErrorText(error, text, _countof(text));
    m_State = state;
    SetWindowTextW(m_Title, title);
    SetWindowTextW(m_Text, text);
    ShowWindow(m_Retry, state == FolderWaitSpinner ? SW_HIDE : SW_SHOWNA);
    if (state == FolderWaitSpinner)
        SetTimer(m_hwnd, IDT_SPINNER, SPINNER_INTERVAL_MS, NULL);
    else
        KillTimer(m_hwnd, IDT_SPINNER);
    Layout();
    SetWindowPos(m_hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(m_hwnd, NULL, TRUE);
    NotifyWinEvent(EVENT_SYSTEM_ALERT, m_Title, OBJID_CLIENT, CHILDID_SELF);
}

void
CFolderPage::Hide()
{
    m_State = FolderWaitIdle;
    KillTimer(m_hwnd, IDT_SPINNER);
    ShowWindow(m_hwnd, SW_HIDE);
}

void
CFolderPage::Place(const RECT &rc)
{
    MoveWindow(m_hwnd, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, TRUE);
}

void
CFolderPage::SetFonts(HFONT title, HFONT text)
{
    m_TitleFont = title;
    m_TextFont = text;
    SendMessageW(m_Title, WM_SETFONT, (WPARAM)title, TRUE);
    SendMessageW(m_Text, WM_SETFONT, (WPARAM)text, TRUE);
    SendMessageW(m_Retry, WM_SETFONT, (WPARAM)text, TRUE);
    Layout();
}

void
CFolderPage::Focus()
{
    SetFocus(IsWindowVisible(m_Retry) ? m_Retry : m_hwnd);
}

static int
FolderPageTextHeight(HWND window, HFONT font, int width)
{
    WCHAR text[MAX_PATH + 512];
    RECT rc = { 0, 0, width, 0 };
    HDC dc;
    HGDIOBJ old;

    if (!GetWindowTextW(window, text, _countof(text)))
        return 0;
    dc = GetDC(window);
    old = SelectObject(dc, font);
    DrawTextW(dc, text, -1, &rc, DT_CALCRECT | DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
    SelectObject(dc, old);
    ReleaseDC(window, dc);
    return rc.bottom;
}

void
CFolderPage::Layout()
{
    int width, left, top, spinner = Scale(32), gap = Scale(12), title, text;
    SIZE button = { 0, 0 };
    RECT client;

    GetClientRect(m_hwnd, &client);
    width = min(Scale(480), max(0, (int)client.right - 2 * Scale(16)));
    left = (client.right - width) / 2;
    title = FolderPageTextHeight(m_Title, m_TitleFont, width);
    text = FolderPageTextHeight(m_Text, m_TextFont, width);
    SetRectEmpty(&m_Spinner);
    if (m_State == FolderWaitSpinner)
    {
        top = max(0, ((int)client.bottom - spinner - gap - title) / 2);
        SetRect(&m_Spinner, (client.right - spinner) / 2, top, (client.right + spinner) / 2, top + spinner);
        top += spinner + gap;
    }
    else
    {
        SendMessageW(m_Retry, BCM_GETIDEALSIZE, 0, (LPARAM)&button);
        button.cx = max((int)button.cx + Scale(16), Scale(96));
        button.cy = max((int)button.cy, Scale(32));
        top = max(0, ((int)client.bottom - title - text - button.cy - 2 * gap) / 2);
    }
    MoveWindow(m_Title, left, top, width, title, TRUE);
    top += title + gap;
    MoveWindow(m_Text, left, top, width, text, TRUE);
    if (text)
        top += text + gap;
    MoveWindow(m_Retry, (client.right - button.cx) / 2, top, button.cx, button.cy, TRUE);
}

void
CFolderPage::PaintSpinner(HDC dc)
{
    static const int dots[SPINNER_DOTS][2] = { { 1000, 0 }, { 707, 707 }, { 0, 1000 }, { -707, 707 },
                                               { -1000, 0 }, { -707, -707 }, { 0, -1000 }, { 707, -707 } };
    CabinetPalette palette;
    int size = m_Spinner.right - m_Spinner.left, dot = max(1, size / 10), radius = size / 2 - dot - 1;
    int x = (m_Spinner.left + m_Spinner.right) / 2, y = (m_Spinner.top + m_Spinner.bottom) / 2;
    HGDIOBJ pen = SelectObject(dc, GetStockObject(NULL_PEN));

    CabinetGetPalette(&palette);
    for (UINT i = 0; i < SPINNER_DOTS; i++)
    {
        int weight = 255 - (int)((m_Frame + SPINNER_DOTS - i) % SPINNER_DOTS) * 28;
        HBRUSH brush = CreateSolidBrush(
            RGB((GetRValue(palette.Text) * weight + GetRValue(palette.Body) * (255 - weight)) / 255,
                (GetGValue(palette.Text) * weight + GetGValue(palette.Body) * (255 - weight)) / 255,
                (GetBValue(palette.Text) * weight + GetBValue(palette.Body) * (255 - weight)) / 255));
        HGDIOBJ old = SelectObject(dc, brush);
        int cx = x + dots[i][0] * radius / 1000, cy = y + dots[i][1] * radius / 1000;

        Ellipse(dc, cx - dot, cy - dot, cx + dot + 1, cy + dot + 1);
        SelectObject(dc, old);
        DeleteObject(brush);
    }
    SelectObject(dc, pen);
}

LRESULT CALLBACK
CFolderPage::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    CFolderPage *self = (CFolderPage *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    if (msg == WM_NCCREATE)
    {
        self = (CFolderPage *)((CREATESTRUCTW *)lParam)->lpCreateParams;
        self->m_hwnd = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)self);
    }
    return self ? self->HandleMessage(msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT
CFolderPage::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    HWND hwnd = m_hwnd;
    CabinetPalette palette;

    switch (msg)
    {
        case WM_SIZE:
            if (m_Retry)
                Layout();
            break;
        case WM_TIMER:
            m_Frame = (m_Frame + 1) % SPINNER_DOTS;
            InvalidateRect(m_hwnd, &m_Spinner, TRUE);
            return 0;
        case WM_ERASEBKGND:
        {
            RECT client;
            HBRUSH brush;

            CabinetGetPalette(&palette);
            brush = CreateSolidBrush(palette.Body);
            GetClientRect(m_hwnd, &client);
            FillRect((HDC)wParam, &client, brush);
            DeleteObject(brush);
            return TRUE;
        }
        case WM_PAINT:
        {
            PAINTSTRUCT paint;
            HDC dc = BeginPaint(m_hwnd, &paint);

            if (m_State == FolderWaitSpinner)
                PaintSpinner(dc);
            EndPaint(m_hwnd, &paint);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            CabinetGetPalette(&palette);
            if (m_Brush)
                DeleteObject(m_Brush);
            m_Brush = CreateSolidBrush(palette.Body);
            SetTextColor((HDC)wParam, palette.Text);
            SetBkColor((HDC)wParam, palette.Body);
            return (LRESULT)m_Brush;
        case WM_COMMAND:
            return SendMessageW(GetParent(m_hwnd), msg, wParam, lParam);
        case WM_NCDESTROY:
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            m_hwnd = NULL;
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
