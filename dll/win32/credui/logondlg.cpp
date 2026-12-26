/*
 * PROJECT:     LiberNT Credentials UI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The logon window: user name, password and what became of the last try
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <shellframe.h>
#include <uxtheme.h>
#include <stdio.h>
#include "credui_resources.h"
#include "logonerror.h"
#include "logonlayout.h"
#include "logondlg.h"

using ShellFrame::Canvas;
using ShellFrame::TextStyle;

extern "C" HINSTANCE hinstCredUI;

extern "C" DWORD WINAPI
LntNetworkErrorText(DWORD Error, PWSTR Text, DWORD Chars)
{
    UINT id = LogonErrorText(Error);
    DWORD length = id ? LoadStringW(hinstCredUI, id, Text, Chars) : 0;

    if (length == 0)
        length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, Error, 0, Text, Chars,
                                NULL);
    while (length > 0 && (Text[length - 1] == L'\n' || Text[length - 1] == L'\r' || Text[length - 1] == L' '))
        Text[--length] = 0;
    return length;
}

#define WM_ATTEMPT_DONE  (WM_APP + 1)
#define TEXT_FORMAT      (DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX)

namespace
{

class LogonWindow
{
public:
    LogonWindow(PLOGON_PROMPT prompt);
    DWORD Run();

private:
    static INT_PTR CALLBACK DialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK EditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);
    static LRESULT CALLBACK ButtonProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data);
    static DWORD WINAPI AttemptThread(LPVOID parameter);

    INT_PTR HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void OnInit();
    HWND AddButton(int id, UINT text, DWORD style);
    HWND AddEdit(int id, DWORD style);
    HWND AddText(int id, PCWSTR text);
    void UpdateFonts();
    WCHAR HidingCharacter();
    void Layout(BOOL center);
    void Paint();
    void PaintField(Canvas &canvas, const RECT &box, HWND edit);
    void DrawButton(const DRAWITEMSTRUCT *item);
    void PaintCue(HWND edit, HDC hdc);
    void UpdateStatus();
    void SetReveal(BOOL reveal);
    void EnableInput(BOOL enable);
    void Submit();
    void OnAttemptDone(DWORD error);
    void Close(DWORD result);
    int TextHeight(HDC hdc, PCWSTR text, TextStyle style);
    UINT Direction() const { return m_Metrics.RightToLeft ? DT_RTLREADING | DT_RIGHT : 0; }
    COLORREF Body() const;
    COLORREF ErrorColor() const;

    PLOGON_PROMPT m_Prompt;
    HWND m_hwnd;
    HWND m_HeadingText;
    HWND m_MessageText;
    HWND m_StatusText;
    HWND m_User;
    HWND m_Password;
    HWND m_Reveal;
    HWND m_Save;
    HWND m_Ok;
    HWND m_Cancel;
    HWND m_CloseButton;
    HWND m_Hot;
    ShellFrame::Theme m_Theme;
    LOGON_METRICS m_Metrics;
    LOGON_LAYOUT m_Layout;
    HANDLE m_Thread;
    BOOL m_Retry;
    BOOL m_Cancelled;
    BOOL m_Revealed;
    BOOL m_Given;
    BOOL m_SaveChecked;
    BOOL m_StatusIsError;
    DWORD m_Error;
    DWORD m_Result;
    WCHAR m_Heading[128];
    WCHAR m_Title[64];
    WCHAR m_Message[512];
    WCHAR m_Status[512];
    WCHAR m_UserCue[64];
    WCHAR m_PasswordCue[64];
};

LogonWindow::LogonWindow(PLOGON_PROMPT prompt) :
    m_Prompt(prompt),
    m_hwnd(NULL),
    m_HeadingText(NULL),
    m_MessageText(NULL),
    m_StatusText(NULL),
    m_User(NULL),
    m_Password(NULL),
    m_Reveal(NULL),
    m_Save(NULL),
    m_Ok(NULL),
    m_Cancel(NULL),
    m_CloseButton(NULL),
    m_Hot(NULL),
    m_Metrics(),
    m_Layout(),
    m_Thread(NULL),
    m_Retry(FALSE),
    m_Cancelled(FALSE),
    m_Revealed(FALSE),
    m_Given(prompt->Password[0] != 0),
    m_SaveChecked(prompt->Save),
    m_StatusIsError(FALSE),
    m_Error(prompt->Error),
    m_Result(ERROR_CANCELLED)
{
    WCHAR format[256];

    m_Status[0] = 0;
    m_Message[0] = 0;
    LoadStringW(hinstCredUI, IDS_LOGON_TITLE, m_Title, ARRAYSIZE(m_Title));
    LoadStringW(hinstCredUI, IDS_LOGON_USER, m_UserCue, ARRAYSIZE(m_UserCue));
    LoadStringW(hinstCredUI, IDS_LOGON_PASSWORD, m_PasswordCue, ARRAYSIZE(m_PasswordCue));
    if (prompt->Heading)
        lstrcpynW(m_Heading, prompt->Heading, ARRAYSIZE(m_Heading));
    else
        LoadStringW(hinstCredUI, IDS_LOGON_HEADING, m_Heading, ARRAYSIZE(m_Heading));
    if (prompt->Message)
    {
        lstrcpynW(m_Message, prompt->Message, ARRAYSIZE(m_Message));
    }
    else if (prompt->Target)
    {
        LoadStringW(hinstCredUI, IDS_LOGON_MESSAGE, format, ARRAYSIZE(format));
        _snwprintf(m_Message, ARRAYSIZE(m_Message) - 1, format, prompt->Target);
        m_Message[ARRAYSIZE(m_Message) - 1] = 0;
    }
}

DWORD
LogonWindow::Run()
{
    struct
    {
        DLGTEMPLATE Header;
        WORD Menu;
        WORD Class;
        WORD Title;
    } dialog = {};
    ACTCTXW context = { sizeof(context) };
    HANDLE controls;
    ULONG_PTR cookie = 0;
    BOOL composed = FALSE;
    BOOL activated;
    DWORD error = NO_ERROR;

    m_Metrics.Caption = IsAppThemed() && SUCCEEDED(DwmIsCompositionEnabled(&composed)) && composed;
    m_Metrics.Save = m_Prompt->ShowSave;
    dialog.Header.style = WS_POPUP | WS_SYSMENU | WS_CLIPCHILDREN;
    dialog.Header.style |= m_Metrics.Caption ? WS_DLGFRAME : WS_CAPTION | DS_MODALFRAME;
    dialog.Header.dwExtendedStyle = WS_EX_CONTROLPARENT;
    /* The labels of the other version do not read from the right on every system */
    context.dwFlags = ACTCTX_FLAG_HMODULE_VALID | ACTCTX_FLAG_RESOURCE_NAME_VALID;
    context.hModule = hinstCredUI;
    context.lpResourceName = MAKEINTRESOURCEW(123);
    controls = CreateActCtxW(&context);
    activated = controls != INVALID_HANDLE_VALUE && ActivateActCtx(controls, &cookie);
    if (DialogBoxIndirectParamW(hinstCredUI, &dialog.Header, m_Prompt->Owner, DialogProc, (LPARAM)this) == -1)
    {
        error = GetLastError();
        if (error == NO_ERROR)
            error = ERROR_GEN_FAILURE;
    }
    if (activated)
        DeactivateActCtx(0, cookie);
    if (controls != INVALID_HANDLE_VALUE)
        ReleaseActCtx(controls);
    if (m_Thread)
    {
        WaitForSingleObject(m_Thread, INFINITE);
        CloseHandle(m_Thread);
    }
    return error != NO_ERROR ? error : m_Result;
}

INT_PTR CALLBACK
LogonWindow::DialogProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    LogonWindow *self = (LogonWindow *)GetWindowLongPtrW(hwnd, DWLP_USER);

    if (msg == WM_INITDIALOG)
    {
        self = (LogonWindow *)lParam;
        self->m_hwnd = hwnd;
        SetWindowLongPtrW(hwnd, DWLP_USER, lParam);
        self->OnInit();
        return FALSE;
    }
    return self ? self->HandleMessage(msg, wParam, lParam) : FALSE;
}

HWND
LogonWindow::AddButton(int id, UINT text, DWORD style)
{
    WCHAR caption[128];
    HWND button;

    LoadStringW(hinstCredUI, text, caption, ARRAYSIZE(caption));
    button = CreateWindowExW(0, L"Button", caption, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | style, 0, 0, 0, 0, m_hwnd,
                             (HMENU)(INT_PTR)id, hinstCredUI, NULL);
    SetWindowSubclass(button, ButtonProc, id, (DWORD_PTR)this);
    return button;
}

HWND
LogonWindow::AddEdit(int id, DWORD style)
{
    HWND edit = CreateWindowExW(m_Metrics.RightToLeft ? WS_EX_RIGHT : 0, L"Edit", NULL,
                                WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | style, 0, 0, 0, 0, m_hwnd,
                                (HMENU)(INT_PTR)id, hinstCredUI, NULL);

    SetWindowSubclass(edit, EditProc, id, (DWORD_PTR)this);
    return edit;
}

HWND
LogonWindow::AddText(int id, PCWSTR text)
{
    return CreateWindowExW(m_Metrics.RightToLeft ? WS_EX_RIGHT | WS_EX_RTLREADING : 0, L"Static", text,
                           WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_EDITCONTROL, 0, 0, 0, 0, m_hwnd,
                           (HMENU)(INT_PTR)id, hinstCredUI, NULL);
}

void
LogonWindow::OnInit()
{
    DWORD corner = 2;
    BOOL dark;
    WCHAR direction[8];

    m_Metrics.RightToLeft = LoadStringW(hinstCredUI, IDS_LOGON_DIRECTION, direction, ARRAYSIZE(direction)) &&
                            direction[0] == L'R';
    SetWindowTextW(m_hwnd, m_Title);
    m_Theme.Update(m_hwnd);
    if (m_Metrics.Caption)
        DwmSetWindowAttribute(m_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));
    dark = m_Theme.IsDark();
    DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    m_HeadingText = AddText(IDC_HEADING, m_Heading);
    m_MessageText = AddText(IDC_MESSAGE, m_Message);
    m_User = AddEdit(IDC_USERNAME, WS_GROUP | (m_Prompt->KeepUser ? ES_READONLY : 0));
    m_Password = AddEdit(IDC_PASSWORD, ES_PASSWORD);
    m_Reveal = AddButton(IDC_SHOW, IDS_LOGON_SHOW, WS_TABSTOP);
    m_StatusText = AddText(IDC_STATUS, L"");
    if (m_Prompt->ShowSave)
        m_Save = AddButton(IDC_SAVE, IDS_LOGON_SAVE, WS_TABSTOP);
    m_Ok = AddButton(IDOK, IDS_LOGON_OK, WS_TABSTOP);
    m_Cancel = AddButton(IDCANCEL, IDS_LOGON_CANCEL, WS_TABSTOP);
    if (m_Metrics.Caption)
        m_CloseButton = AddButton(IDCLOSE, IDS_LOGON_CLOSE, 0);
    SendMessageW(m_hwnd, DM_SETDEFID, IDOK, 0);
    SendMessageW(m_User, EM_LIMITTEXT, CREDUI_MAX_USERNAME_LENGTH, 0);
    SendMessageW(m_Password, EM_LIMITTEXT, CREDUI_MAX_PASSWORD_LENGTH, 0);
    SetWindowTextW(m_User, m_Prompt->User);
    ShowWindow(m_Reveal, SW_HIDE);
    SetWindowTextW(m_Password, m_Prompt->Password);
    UpdateFonts();
    UpdateStatus();
    Layout(TRUE);
    SetFocus(m_Prompt->User[0] ? m_Password : m_User);
    SetForegroundWindow(m_hwnd);
}

void
LogonWindow::UpdateFonts()
{
    HWND children[] = { m_MessageText, m_User, m_Password, m_Reveal, m_StatusText, m_Save, m_Ok, m_Cancel, m_CloseButton };

    for (HWND child : children)
    {
        if (child)
            SendMessageW(child, WM_SETFONT, (WPARAM)m_Theme.Font(TextStyle::Body), FALSE);
    }
    SendMessageW(m_HeadingText, WM_SETFONT, (WPARAM)m_Theme.Font(TextStyle::Subtitle), FALSE);
    if (!m_Revealed)
        SendMessageW(m_Password, EM_SETPASSWORDCHAR, HidingCharacter(), 0);
}

WCHAR
LogonWindow::HidingCharacter()
{
    static const WCHAR candidates[] = { 0x25CF, 0x2022 };
    WCHAR result = L'*';
    HDC hdc = GetDC(m_Password);
    HGDIOBJ old = SelectObject(hdc, m_Theme.Font(TextStyle::Body));

    for (WCHAR candidate : candidates)
    {
        WORD glyph = 0xFFFF;

        if (GetGlyphIndicesW(hdc, &candidate, 1, &glyph, GGI_MARK_NONEXISTING_GLYPHS) == 1 && glyph != 0xFFFF)
        {
            result = candidate;
            break;
        }
    }
    SelectObject(hdc, old);
    ReleaseDC(m_Password, hdc);
    return result;
}

int
LogonWindow::TextHeight(HDC hdc, PCWSTR text, TextStyle style)
{
    RECT rc = { 0, 0, LogonTextWidth(&m_Metrics), 0 };
    HGDIOBJ old;

    if (!text[0])
        return 0;
    old = SelectObject(hdc, m_Theme.Font(style));
    DrawTextW(hdc, text, -1, &rc, DT_CALCRECT | TEXT_FORMAT);
    SelectObject(hdc, old);
    return rc.bottom;
}

void
LogonWindow::Layout(BOOL center)
{
    struct
    {
        HWND Window;
        const RECT *Rect;
    } places[] =
    {
        { m_HeadingText, &m_Layout.Heading },
        { m_MessageText, &m_Layout.Message },
        { m_StatusText, &m_Layout.Status },
        { m_User, &m_Layout.User },
        { m_Password, &m_Layout.Password },
        { m_Reveal, &m_Layout.Reveal },
        { m_Save, &m_Layout.Save },
        { m_Ok, &m_Layout.Ok },
        { m_Cancel, &m_Layout.Cancel },
        { m_CloseButton, &m_Layout.Close },
    };
    MONITORINFO monitor = { sizeof(monitor) };
    HDC hdc = GetDC(m_hwnd);
    RECT frame, around;
    UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;

    m_Metrics.Dpi = m_Theme.Dpi();
    m_Metrics.Heading = TextHeight(hdc, m_Heading, TextStyle::Subtitle);
    m_Metrics.Message = TextHeight(hdc, m_Message, TextStyle::Body);
    m_Metrics.Status = TextHeight(hdc, m_Status, TextStyle::Body);
    ReleaseDC(m_hwnd, hdc);
    LogonComputeLayout(&m_Metrics, &m_Layout);
    for (const auto &place : places)
    {
        if (place.Window)
            SetWindowPos(place.Window, NULL, place.Rect->left, place.Rect->top, place.Rect->right - place.Rect->left,
                         place.Rect->bottom - place.Rect->top, flags);
    }

    SetRect(&frame, 0, 0, m_Layout.Client.cx, m_Layout.Client.cy);
    if (!m_Metrics.Caption)
    {
        AdjustWindowRectExForDpi(&frame, (DWORD)GetWindowLongPtrW(m_hwnd, GWL_STYLE), FALSE,
                                 (DWORD)GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE), m_Metrics.Dpi);
    }
    OffsetRect(&frame, -frame.left, -frame.top);
    if (center)
    {
        GetMonitorInfoW(MonitorFromWindow(m_Prompt->Owner ? m_Prompt->Owner : m_hwnd, MONITOR_DEFAULTTOPRIMARY), &monitor);
        around = monitor.rcWork;
        if (m_Prompt->Owner && IsWindowVisible(m_Prompt->Owner) && !IsIconic(m_Prompt->Owner))
            GetWindowRect(m_Prompt->Owner, &around);
        OffsetRect(&frame, (around.left + around.right - frame.right) / 2, (around.top + around.bottom - frame.bottom) / 2);
        OffsetRect(&frame, min(0, monitor.rcWork.right - frame.right), min(0, monitor.rcWork.bottom - frame.bottom));
        OffsetRect(&frame, max(0, monitor.rcWork.left - frame.left), max(0, monitor.rcWork.top - frame.top));
    }
    else
    {
        flags |= SWP_NOMOVE;
    }
    SetWindowPos(m_hwnd, NULL, frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top,
                 flags | SWP_FRAMECHANGED);
    RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

COLORREF
LogonWindow::Body() const
{
    const ShellFrame::Palette &c = m_Theme.Colors();

    return m_Theme.IsDark() && !m_Theme.IsHighContrast() ? c.ToolbarBand : c.Content;
}

COLORREF
LogonWindow::ErrorColor() const
{
    if (m_Theme.IsHighContrast())
        return m_Theme.Colors().Text;
    return m_Theme.IsDark() ? RGB(0xFF, 0x99, 0xA4) : RGB(0xC4, 0x2B, 0x1C);
}

void
LogonWindow::UpdateStatus()
{
    WCHAR text[ARRAYSIZE(m_Status)] = L"", format[128];
    BOOL error = FALSE;

    if (m_Thread)
    {
        LoadStringW(hinstCredUI, IDS_LOGON_CONNECTING, text, ARRAYSIZE(text));
    }
    else if (m_Error != NO_ERROR)
    {
        error = TRUE;
        if (!LntNetworkErrorText(m_Error, text, ARRAYSIZE(text)))
        {
            LoadStringW(hinstCredUI, IDS_LOGON_ERROR, format, ARRAYSIZE(format));
            _snwprintf(text, ARRAYSIZE(text) - 1, format, m_Error);
        }
    }
    else if (GetFocus() == m_Password && (GetKeyState(VK_CAPITAL) & 1))
    {
        LoadStringW(hinstCredUI, IDS_CAPSLOCKONTITLE, text, ARRAYSIZE(text));
    }
    if (!wcscmp(text, m_Status) && error == m_StatusIsError)
        return;
    wcscpy(m_Status, text);
    m_StatusIsError = error;
    SetWindowTextW(m_StatusText, m_Status);
    if (m_Layout.Client.cx)
        Layout(FALSE);
}

void
LogonWindow::PaintField(Canvas &canvas, const RECT &box, HWND edit)
{
    const ShellFrame::Palette &c = m_Theme.Colors();
    BOOL focus = GetFocus() == edit;
    float radius = m_Theme.ScaleF(4.0f);
    RECT line = box;

    canvas.FillRound(box, radius, focus ? c.ControlFillFocus : c.ControlFill);
    canvas.FrameRound(box, radius, c.ControlStroke);
    InflateRect(&line, -m_Theme.Scale(2), 0);
    line.top = line.bottom - m_Theme.Scale(focus ? 2 : 1);
    canvas.Fill(line, focus ? c.Accent : c.ControlStrongStroke);
}

void
LogonWindow::Paint()
{
    const ShellFrame::Palette &c = m_Theme.Colors();
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(m_hwnd, &ps);
    RECT client;

    GetClientRect(m_hwnd, &client);
    {
        Canvas canvas(hdc, client);

        canvas.Fill(client, Body());
        canvas.Fill(m_Layout.Footer, c.Window);
        canvas.Line(client.left, m_Layout.Footer.top, client.right, m_Layout.Footer.top, c.Divider);
        if (m_Metrics.Caption)
        {
            canvas.Icon(L"shield_20_filled", m_Layout.Shield, c.Accent);
            canvas.Text(m_Title, m_Layout.Title, m_Theme.Font(TextStyle::Caption), c.Text,
                        DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | Direction());
        }
        PaintField(canvas, m_Layout.UserBox, m_User);
        PaintField(canvas, m_Layout.PasswordBox, m_Password);
    }
    EndPaint(m_hwnd, &ps);
}

void
LogonWindow::DrawButton(const DRAWITEMSTRUCT *item)
{
    const ShellFrame::Palette &c = m_Theme.Colors();
    BOOL hot = m_Hot == item->hwndItem;
    BOOL pressed = (item->itemState & ODS_SELECTED) != 0;
    BOOL disabled = (item->itemState & ODS_DISABLED) != 0;
    BOOL focus = (item->itemState & ODS_FOCUS) && !(SendMessageW(m_hwnd, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
    BOOL typing = GetFocus() == m_Password;
    const RECT &rc = item->rcItem;
    float radius = m_Theme.ScaleF(4.0f);
    int size = m_Theme.Scale(item->CtlID == IDC_SAVE ? 20 : 16);
    WCHAR text[128];
    Canvas canvas(item->hDC, rc);
    RECT glyph, inner = rc;

    GetWindowTextW(item->hwndItem, text, ARRAYSIZE(text));
    glyph.left = (rc.left + rc.right - size) / 2;
    glyph.top = (rc.top + rc.bottom - size) / 2;
    if (item->CtlID == IDC_SAVE)
        glyph.left = m_Metrics.RightToLeft ? rc.right - size : rc.left;
    glyph.right = glyph.left + size;
    glyph.bottom = glyph.top + size;

    switch (item->CtlID)
    {
        case IDOK:
        case IDCANCEL:
        {
            BOOL accent = item->CtlID == IDOK && !disabled;
            COLORREF fill = accent ? c.Accent : pressed ? c.SubtlePressed : hot ? c.CardHover : c.ControlFill;
            COLORREF ink = disabled ? c.TextDisabled : accent ? c.AccentText : c.Text;

            if (accent && (hot || pressed) && !m_Theme.IsHighContrast())
            {
                int keep = pressed ? 80 : 90;

                fill = RGB((GetRValue(fill) * keep + GetRValue(c.Window) * (100 - keep)) / 100,
                           (GetGValue(fill) * keep + GetGValue(c.Window) * (100 - keep)) / 100,
                           (GetBValue(fill) * keep + GetBValue(c.Window) * (100 - keep)) / 100);
            }
            canvas.Fill(rc, c.Window);
            canvas.FillRound(rc, radius, fill);
            if (!accent)
                canvas.FrameRound(rc, radius, c.ControlStroke);
            canvas.Text(text, rc, m_Theme.Font(TextStyle::Body), ink,
                        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
                        (m_Metrics.RightToLeft ? DT_RTLREADING : 0));
            break;
        }

        case IDC_SAVE:
            canvas.Fill(rc, Body());
            if (m_SaveChecked)
            {
                canvas.FillRound(glyph, radius, disabled ? c.TextDisabled : c.Accent);
                inner = glyph;
                InflateRect(&inner, -m_Theme.Scale(3), -m_Theme.Scale(3));
                canvas.Icon(L"checkmark_16_regular", inner, c.AccentText);
            }
            else
            {
                canvas.FillRound(glyph, radius, hot ? c.SubtleHover : c.ControlFill);
                canvas.FrameRound(glyph, radius, c.ControlStrongStroke);
            }
            inner = rc;
            if (m_Metrics.RightToLeft)
                inner.right = glyph.left - m_Theme.Scale(8);
            else
                inner.left = glyph.right + m_Theme.Scale(8);
            canvas.Text(text, inner, m_Theme.Font(TextStyle::Body), disabled ? c.TextDisabled : c.Text,
                        DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS | Direction());
            break;

        case IDC_SHOW:
            canvas.Fill(rc, typing ? c.ControlFillFocus : c.ControlFill);
            if (hot || pressed)
                canvas.FillRound(rc, radius, pressed ? c.SubtlePressed : c.SubtleHover);
            canvas.Icon(m_Revealed ? L"eye_off_16_regular" : L"eye_16_regular", glyph, c.TextSecondary);
            break;

        case IDCLOSE:
            canvas.Fill(rc, hot || pressed ? c.CloseHover : Body());
            canvas.Icon(L"dismiss_16_regular", glyph, hot || pressed ? c.CloseText : c.Text);
            break;
    }
    if (focus)
    {
        inner = rc;
        InflateRect(&inner, -1, -1);
        canvas.FrameRound(inner, radius, c.Text, m_Theme.ScaleF(1.5f));
    }
}

void
LogonWindow::PaintCue(HWND edit, HDC hdc)
{
    HGDIOBJ old = SelectObject(hdc, m_Theme.Font(TextStyle::Body));
    RECT rc;

    GetClientRect(edit, &rc);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, m_Theme.Colors().TextTertiary);
    DrawTextW(hdc, edit == m_User ? m_UserCue : m_PasswordCue, -1, &rc,
              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS | Direction());
    SelectObject(hdc, old);
}

LRESULT CALLBACK
LogonWindow::EditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    LogonWindow *self = (LogonWindow *)data;
    LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
    HDC hdc;

    UNREFERENCED_PARAMETER(id);
    switch (msg)
    {
        case WM_PAINT:
            if (GetWindowTextLengthW(hwnd) != 0)
                break;
            HideCaret(hwnd);
            hdc = GetDC(hwnd);
            self->PaintCue(hwnd, hdc);
            ReleaseDC(hwnd, hdc);
            ShowCaret(hwnd);
            break;

        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            InvalidateRect(self->m_hwnd, NULL, FALSE);
            InvalidateRect(hwnd, NULL, TRUE);
            InvalidateRect(self->m_Reveal, NULL, FALSE);
            self->UpdateStatus();
            break;

        case WM_KEYDOWN:
        case WM_KEYUP:
            if (wParam == VK_CAPITAL)
                self->UpdateStatus();
            break;
    }
    return result;
}

LRESULT CALLBACK
LogonWindow::ButtonProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR data)
{
    LogonWindow *self = (LogonWindow *)data;

    switch (msg)
    {
        case WM_ERASEBKGND:
            return 1;

        case WM_GETDLGCODE:
            return id == IDC_SAVE ? DLGC_BUTTON : DLGC_BUTTON | DLGC_DEFPUSHBUTTON;

        case BM_SETSTYLE:
            return 0;

        case BM_GETCHECK:
            return (id == IDC_SAVE && self->m_SaveChecked) || (id == IDC_SHOW && self->m_Revealed) ? BST_CHECKED
                                                                                                 : BST_UNCHECKED;

        case BM_SETCHECK:
            if (id == IDC_SAVE)
                self->m_SaveChecked = wParam == BST_CHECKED;
            else if (id == IDC_SHOW)
                self->SetReveal(wParam == BST_CHECKED);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;

        case WM_MOUSEMOVE:
            if (self->m_Hot != hwnd)
            {
                TRACKMOUSEEVENT track = { sizeof(track), TME_LEAVE, hwnd, 0 };

                self->m_Hot = hwnd;
                TrackMouseEvent(&track);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            break;

        case WM_MOUSELEAVE:
            if (self->m_Hot == hwnd)
                self->m_Hot = NULL;
            InvalidateRect(hwnd, NULL, FALSE);
            break;
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

void
LogonWindow::SetReveal(BOOL reveal)
{
    WCHAR text[64];
    DWORD start = 0, end = 0;
    LONG_PTR style = GetWindowLongPtrW(m_Password, GWL_STYLE);

    m_Revealed = reveal;
    SendMessageW(m_Password, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
    SetWindowLongPtrW(m_Password, GWL_STYLE, reveal ? style & ~ES_PASSWORD : style | ES_PASSWORD);
    SendMessageW(m_Password, EM_SETPASSWORDCHAR, reveal ? 0 : HidingCharacter(), 0);
    SendMessageW(m_Password, EM_SETSEL, start, end);
    LoadStringW(hinstCredUI, reveal ? IDS_LOGON_HIDE : IDS_LOGON_SHOW, text, ARRAYSIZE(text));
    SetWindowTextW(m_Reveal, text);
    InvalidateRect(m_Password, NULL, TRUE);
    InvalidateRect(m_Reveal, NULL, FALSE);
}

DWORD WINAPI
LogonWindow::AttemptThread(LPVOID parameter)
{
    LogonWindow *self = (LogonWindow *)parameter;
    PLOGON_PROMPT prompt = self->m_Prompt;
    DWORD error = prompt->Attempt(prompt->Context, prompt->User, prompt->Password, prompt->Save, &self->m_Retry);

    PostMessageW(self->m_hwnd, WM_ATTEMPT_DONE, error, 0);
    return 0;
}

void
LogonWindow::EnableInput(BOOL enable)
{
    HWND children[] = { m_User, m_Password, m_Reveal, m_Save, m_Ok };

    for (HWND child : children)
    {
        if (child)
            EnableWindow(child, enable);
    }
}

void
LogonWindow::Submit()
{
    if (m_Thread)
        return;
    GetWindowTextW(m_User, m_Prompt->User, ARRAYSIZE(m_Prompt->User));
    if (!m_Prompt->User[0])
    {
        SetFocus(m_User);
        return;
    }
    GetWindowTextW(m_Password, m_Prompt->Password, ARRAYSIZE(m_Prompt->Password));
    m_Prompt->Save = m_Save && m_SaveChecked;
    if (!m_Prompt->Attempt)
    {
        Close(NO_ERROR);
        return;
    }
    m_Retry = FALSE;
    m_Thread = CreateThread(NULL, 0, AttemptThread, this, 0, NULL);
    if (!m_Thread)
    {
        m_Error = GetLastError();
        UpdateStatus();
        return;
    }
    SetFocus(m_Cancel);
    EnableInput(FALSE);
    UpdateStatus();
}

void
LogonWindow::OnAttemptDone(DWORD error)
{
    WaitForSingleObject(m_Thread, INFINITE);
    CloseHandle(m_Thread);
    m_Thread = NULL;
    if (m_Cancelled || error == NO_ERROR || !m_Retry)
    {
        Close(m_Cancelled ? ERROR_CANCELLED : error);
        return;
    }
    SecureZeroMemory(m_Prompt->Password, sizeof(m_Prompt->Password));
    m_Error = error;
    EnableInput(TRUE);
    SetFocus(m_Password);
    SendMessageW(m_Password, EM_SETSEL, 0, -1);
    UpdateStatus();
    MessageBeep(MB_ICONWARNING);
}

void
LogonWindow::Close(DWORD result)
{
    m_Result = result;
    if (result != NO_ERROR)
        SecureZeroMemory(m_Prompt->Password, sizeof(m_Prompt->Password));
    SetWindowTextW(m_Password, L"");
    EndDialog(m_hwnd, 0);
}

INT_PTR
LogonWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    const ShellFrame::Palette &c = m_Theme.Colors();

    switch (msg)
    {
        case WM_ERASEBKGND:
            SetWindowLongPtrW(m_hwnd, DWLP_MSGRESULT, 1);
            return TRUE;

        case WM_PAINT:
            Paint();
            return TRUE;

        case WM_DRAWITEM:
            DrawButton((const DRAWITEMSTRUCT *)lParam);
            return TRUE;

        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORSTATIC:
        {
            HWND child = (HWND)lParam;
            BOOL field = child == m_User || child == m_Password;
            COLORREF back = !field ? Body() : GetFocus() == child ? c.ControlFillFocus : c.ControlFill;
            COLORREF text = c.Text;

            if (field && !IsWindowEnabled(child))
                text = c.TextDisabled;
            else if (child == m_StatusText)
                text = m_StatusIsError ? ErrorColor() : c.TextSecondary;
            SetBkColor((HDC)wParam, back);
            SetTextColor((HDC)wParam, text);
            SetDCBrushColor((HDC)wParam, back);
            return (INT_PTR)GetStockObject(DC_BRUSH);
        }

        case WM_NCCALCSIZE:
            if (!wParam || !m_Metrics.Caption)
                return FALSE;
            SetWindowLongPtrW(m_hwnd, DWLP_MSGRESULT, 0);
            return TRUE;

        case WM_NCHITTEST:
        {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };

            ScreenToClient(m_hwnd, &pt);
            if (!m_Metrics.Caption || pt.y < 0 || pt.y >= m_Theme.Scale(LOGON_CAPTION))
                return FALSE;
            SetWindowLongPtrW(m_hwnd, DWLP_MSGRESULT, HTCAPTION);
            return TRUE;
        }

        case WM_COMMAND:
            if (LOWORD(wParam) == IDC_PASSWORD && HIWORD(wParam) == EN_CHANGE)
            {
                BOOL typed = GetWindowTextLengthW(m_Password) != 0;

                if (!typed)
                    m_Given = FALSE;
                if (!typed && m_Revealed)
                    SetReveal(FALSE);
                ShowWindow(m_Reveal, typed && !m_Given ? SW_SHOWNA : SW_HIDE);
                return TRUE;
            }
            if (HIWORD(wParam) != BN_CLICKED)
                break;
            switch (LOWORD(wParam))
            {
                case IDOK:
                    Submit();
                    return TRUE;

                case IDCANCEL:
                case IDCLOSE:
                    if (!m_Thread)
                    {
                        Close(ERROR_CANCELLED);
                        return TRUE;
                    }
                    m_Cancelled = TRUE;
                    if (m_Prompt->Owner)
                        EnableWindow(m_Prompt->Owner, TRUE);
                    ShowWindow(m_hwnd, SW_HIDE);
                    return TRUE;

                case IDC_SAVE:
                    m_SaveChecked = !m_SaveChecked;
                    InvalidateRect(m_Save, NULL, FALSE);
                    return TRUE;

                case IDC_SHOW:
                    SetReveal(!m_Revealed);
                    SetFocus(m_Password);
                    return TRUE;
            }
            break;

        case WM_ATTEMPT_DONE:
            OnAttemptDone((DWORD)wParam);
            return TRUE;

        case WM_DPICHANGED:
        {
            const RECT *rc = (const RECT *)lParam;

            m_Theme.SetDpi(HIWORD(wParam));
            UpdateFonts();
            SetWindowPos(m_hwnd, NULL, rc->left, rc->top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            Layout(FALSE);
            return TRUE;
        }

        case WM_SYSCOLORCHANGE:
        case WM_THEMECHANGED:
        case WM_SETTINGCHANGE:
            m_Theme.Update(m_hwnd);
            UpdateFonts();
            Layout(FALSE);
            RedrawWindow(m_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
            return TRUE;
    }
    return FALSE;
}

}

extern "C" DWORD
ShowLogonPrompt(PLOGON_PROMPT Prompt)
{
    DWORD error;

    if (!ShellFrame::Startup())
        return ERROR_GEN_FAILURE;
    {
        LogonWindow window(Prompt);

        error = window.Run();
    }
    ShellFrame::Shutdown();
    return error;
}

extern "C" DWORD WINAPI
LntCredUIPromptForLogon(HWND Owner, PCWSTR Target, PCWSTR User, DWORD Error, BOOL Save, PLNT_LOGON_ATTEMPT Attempt,
                        PVOID Context)
{
    PLOGON_PROMPT prompt;
    DWORD result;

    if (!Target || !Attempt)
        return ERROR_INVALID_PARAMETER;
    prompt = (PLOGON_PROMPT)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*prompt));
    if (!prompt)
        return ERROR_NOT_ENOUGH_MEMORY;
    prompt->Owner = Owner;
    prompt->Target = Target;
    prompt->Error = Error;
    prompt->ShowSave = TRUE;
    prompt->Save = Save;
    prompt->Attempt = Attempt;
    prompt->Context = Context;
    if (User)
        lstrcpynW(prompt->User, User, ARRAYSIZE(prompt->User));
    result = ShowLogonPrompt(prompt);
    SecureZeroMemory(prompt, sizeof(*prompt));
    HeapFree(GetProcessHeap(), 0, prompt);
    return result;
}
