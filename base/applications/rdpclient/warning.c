/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Ask before opening a connection file and warn about the resources it shares
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <windows.h>
#include <commctrl.h>
#include <cryptuiapi.h>
#include <shellapi.h>
#include "client.h"
#include "dialog.h"
#include "publisher.h"
#include "resource.h"
#include "store.h"

#define CLIENT_KEY L"Software\\Microsoft\\Terminal Server Client"
#define CONSENT_VALUE L"RdpLaunchConsentAccepted"
#define PERMISSIONS_KEY CLIENT_KEY L"\\PublisherPermissions\\"
#define POLICY_KEY L"Software\\Policies\\Microsoft\\Windows NT\\Terminal Services\\Client"
#define POLICY_VALUE L"RedirectionWarningDialogVersion"
#define HASH_SIZE 32
#define PERMISSIONS_PATH_SIZE (ARRAYSIZE(PERMISSIONS_KEY) + HASH_SIZE * 2 + 2)

#define UNSIGNED_BANNER RGB(0xFF, 0xBB, 0x83)
#define SIGNED_BANNER RGB(0xF8, 0xD2, 0x67)
#define UNSIGNED_SHIELD RGB(0xFE, 0x6F, 0x07)
#define SIGNED_SHIELD RGB(0xDA, 0x90, 0x2B)

#define WARNING_WIDTH 540
#define WARNING_HEIGHT 531
#define GLYPH_SIZE 32
#define BANNER_ICON 8
#define BANNER_TEXT 48
#define TEXT_LEFT 11
#define TEXT_WIDTH 429
#define LABEL_TOP 210
#define PANEL_LEFT 66
#define PANEL_TOP 231
#define PANEL_WIDTH 408
#define ROW_INDENT 5
#define ROW_HEIGHT 20
#define PLAIN_ROWS 7
#define SCROLLED_HEIGHT 150
#define NOTE_GAP 3
#define NOTE_HEIGHT 21
#define REMEMBER_HEIGHT 20
#define LINE_GAP 13
#define LINE_WIDTH 542
#define LINE_HEIGHT 2
#define BUTTON_GAP 17
#define BUTTON_WIDTH 75
#define BUTTON_HEIGHT 23
#define CONNECT_LEFT 372
#define CANCEL_LEFT 455
#define FOOTER_HEIGHT 51

static const struct
{
    DWORD Resource;
    UINT Label;
    LPCWSTR Value;
} Rows[] = {
    { RDPCLIENT_RESOURCE_SMARTCARDS, IDS_SEC_SMARTCARDS, L"SmartCards" },
    { RDPCLIENT_RESOURCE_WEBAUTHN, IDS_SEC_WEBAUTHN, L"WebAuthn" },
    { RDPCLIENT_RESOURCE_DRIVES, IDS_SEC_DRIVES, L"Drives" },
    { RDPCLIENT_RESOURCE_DEVICES, IDS_SEC_DEVICES, L"PnP" },
    { RDPCLIENT_RESOURCE_CLIPBOARD, IDS_SEC_CLIPBOARD, L"Clipboard" },
    { RDPCLIENT_RESOURCE_CAMERAS, IDS_SEC_CAMERAS, L"Cameras" },
    { RDPCLIENT_RESOURCE_MICROPHONE, IDS_SEC_MICROPHONES, L"Microphones" },
    { RDPCLIENT_RESOURCE_LOCATION, IDS_SEC_LOCATION, L"Location" },
    { RDPCLIENT_RESOURCE_PORTS, IDS_SEC_PORTS, L"Ports" },
    { RDPCLIENT_RESOURCE_PRINTERS, IDS_SEC_PRINTERS, L"Printers" },
    { RDPCLIENT_RESOURCE_POS_DEVICES, IDS_SEC_POS_DEVICES, L"PosDevices" },
};

static const struct
{
    int Id;
    RECT Rect;
} Fixed[] = {
    { IDC_SEC_BANNER, { 0, 0, 540, 49 } },
    { IDC_SEC_TEXT, { 11, 59, 515, 113 } },
    { IDC_SEC_ICON, { 11, 112, 43, 144 } },
    { IDC_SEC_PUBLISHER_LABEL, { 66, 114, 179, 135 } },
    { IDC_SEC_PUBLISHER, { 179, 114, 439, 135 } },
    { IDC_SEC_PUBLISHER_LINK, { 179, 114, 439, 135 } },
    { IDC_SEC_TYPE_LABEL, { 66, 135, 179, 156 } },
    { IDC_SEC_TYPE, { 179, 135, 439, 156 } },
    { IDC_SEC_HOST_LABEL, { 66, 156, 179, 177 } },
    { IDC_SEC_HOST, { 179, 156, 439, 177 } },
    { IDC_SEC_TOP_LINE, { 0, 197, 542, 199 } },
    { IDC_SEC_LABEL, { 11, LABEL_TOP, 440, PANEL_TOP } },
};

typedef struct WARNING_PROMPT
{
    HINSTANCE Instance;
    const char *Host;
    PCCERT_CONTEXT Signer;
    DWORD Shown;
    DWORD Allowed;
    BOOL Remember;
    int Dpi;
    int Rows;
    int Extent;
    int Position;
    HWND Panel;
    WNDPROC PanelProc;
    HICON Shield;
    HICON Computer;
} WARNING_PROMPT;

typedef struct CONSENT
{
    BOOL Checked;
} CONSENT;

static int Scale(const WARNING_PROMPT *prompt, int value)
{
    return MulDiv(value, prompt->Dpi, USER_DEFAULT_SCREEN_DPI);
}

static void OpenLink(HWND window, LPCWSTR url)
{
    if (url && url[0])
        ShellExecuteW(window, L"open", url, NULL, NULL, SW_SHOWNORMAL);
}

BOOL RdpClientLegacyWarning(void)
{
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_LOCAL_MACHINE, POLICY_KEY, POLICY_VALUE, RRF_RT_REG_DWORD, NULL, &value, &size) ==
               ERROR_SUCCESS &&
           value == 1;
}

static BOOL ConsentAccepted(void)
{
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, CLIENT_KEY, CONSENT_VALUE, RRF_RT_REG_DWORD, NULL, &value, &size) ==
               ERROR_SUCCESS &&
           value != 0;
}

static HRESULT CALLBACK ConsentProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, LONG_PTR data)
{
    CONSENT *consent = (CONSENT *)data;
    assert(consent);
    switch (message)
    {
    case TDN_CREATED:
        SendMessageW(window, TDM_ENABLE_BUTTON, IDOK, FALSE);
        break;
    case TDN_VERIFICATION_CLICKED:
        consent->Checked = wParam != 0;
        SendMessageW(window, TDM_ENABLE_BUTTON, IDOK, consent->Checked);
        break;
    case TDN_HYPERLINK_CLICKED:
        OpenLink(window, (LPCWSTR)lParam);
        break;
    case TDN_BUTTON_CLICKED:
        if (wParam == IDOK && !consent->Checked)
            return S_FALSE;
        break;
    }
    return S_OK;
}

BOOL RdpClientLaunchConsent(HINSTANCE instance, HWND owner)
{
    TASKDIALOGCONFIG config;
    CONSENT consent = { FALSE };
    BOOL checked = FALSE;
    DWORD value = 1;
    int button = 0;
    HKEY key;
    if (ConsentAccepted())
        return TRUE;
    ZeroMemory(&config, sizeof(config));
    config.cbSize = sizeof(config);
    config.hwndParent = owner;
    config.hInstance = instance;
    config.dwFlags = TDF_ENABLE_HYPERLINKS | TDF_ALLOW_DIALOG_CANCELLATION;
    config.dwCommonButtons = TDCBF_OK_BUTTON | TDCBF_CANCEL_BUTTON;
    config.pszWindowTitle = MAKEINTRESOURCEW(IDS_TITLE);
    config.pszMainIcon = TD_WARNING_ICON;
    config.pszMainInstruction = MAKEINTRESOURCEW(IDS_CONSENT_HEADER);
    config.pszContent = MAKEINTRESOURCEW(IDS_CONSENT_TEXT);
    config.pszVerificationText = MAKEINTRESOURCEW(IDS_CONSENT_ALLOW);
    config.pfCallback = ConsentProc;
    config.lpCallbackData = (LONG_PTR)&consent;
    if (FAILED(TaskDialogIndirect(&config, &button, NULL, &checked)) || button != IDOK || !checked)
        return FALSE;
    assert(consent.Checked);
    if (RegCreateKeyExW(HKEY_CURRENT_USER, CLIENT_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) == ERROR_SUCCESS)
    {
        RegSetValueExW(key, CONSENT_VALUE, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
        RegCloseKey(key);
    }
    return TRUE;
}

static BOOL PermissionsPath(PCCERT_CONTEXT signer, WCHAR *path, size_t count)
{
    const size_t prefix = ARRAYSIZE(PERMISSIONS_KEY) - 1;
    BYTE hash[HASH_SIZE];
    DWORD size = sizeof(hash);
    size_t i;
    assert(signer);
    assert(count >= PERMISSIONS_PATH_SIZE);
    if (!CertGetCertificateContextProperty(signer, CERT_SHA256_HASH_PROP_ID, hash, &size) || size != sizeof(hash))
        return FALSE;
    wcscpy(path, PERMISSIONS_KEY);
    for (i = 0; i < sizeof(hash); ++i)
        _snwprintf(path + prefix + i * 2, 3, L"%02X", hash[i]);
    wcscpy(path + prefix + ARRAYSIZE(hash) * 2, L"00");
    return TRUE;
}

DWORD RdpClientPublisherChoices(PCCERT_CONTEXT signer)
{
    WCHAR path[PERMISSIONS_PATH_SIZE];
    DWORD choices = 0, value, size;
    size_t i;
    if (!PermissionsPath(signer, path, ARRAYSIZE(path)))
        return 0;
    for (i = 0; i < ARRAYSIZE(Rows); ++i)
    {
        size = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, path, Rows[i].Value, RRF_RT_REG_DWORD, NULL, &value, &size) ==
                ERROR_SUCCESS &&
            value != 0)
            choices |= Rows[i].Resource;
    }
    return choices;
}

BOOL RdpClientRememberChoices(PCCERT_CONTEXT signer, DWORD shown, DWORD allowed)
{
    WCHAR path[PERMISSIONS_PATH_SIZE];
    const DWORD value = 1;
    BOOL result = TRUE;
    LSTATUS error;
    HKEY key;
    size_t i;
    assert(!(allowed & ~shown));
    if (!PermissionsPath(signer, path, ARRAYSIZE(path)) ||
        RegCreateKeyExW(HKEY_CURRENT_USER, path, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL) != ERROR_SUCCESS)
        return FALSE;
    for (i = 0; i < ARRAYSIZE(Rows); ++i)
    {
        if (!(shown & Rows[i].Resource))
            continue;
        if (allowed & Rows[i].Resource)
            error = RegSetValueExW(key, Rows[i].Value, 0, REG_DWORD, (const BYTE *)&value, sizeof(value));
        else
            error = RegDeleteValueW(key, Rows[i].Value);
        if (error != ERROR_SUCCESS && error != ERROR_FILE_NOT_FOUND)
            result = FALSE;
    }
    RegCloseKey(key);
    return result;
}

static void Place(HWND window, const WARNING_PROMPT *prompt, int id, int left, int top, int right, int bottom)
{
    assert(right >= left);
    assert(bottom >= top);
    SetWindowPos(GetDlgItem(window, id), NULL, Scale(prompt, left), Scale(prompt, top), Scale(prompt, right - left),
                 Scale(prompt, bottom - top), SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Show(HWND window, int id, BOOL show)
{
    ShowWindow(GetDlgItem(window, id), show ? SW_SHOW : SW_HIDE);
    EnableWindow(GetDlgItem(window, id), show);
}

static HWND ScrollBar(const WARNING_PROMPT *prompt)
{
    return prompt->Panel ? GetDlgItem(prompt->Panel, IDC_SEC_SCROLL) : NULL;
}

static void ScrollTo(WARNING_PROMPT *prompt, int position)
{
    SCROLLINFO info = { sizeof(info), SIF_POS };
    HWND scroll = ScrollBar(prompt);
    RECT client;
    int i;
    if (!scroll)
        return;
    GetClientRect(prompt->Panel, &client);
    position = min(position, prompt->Extent - client.bottom);
    position = max(position, 0);
    if (position == prompt->Position)
        return;
    prompt->Position = position;
    for (i = 0; i < prompt->Rows; ++i)
        SetWindowPos(GetDlgItem(prompt->Panel, IDC_SEC_ROW + i), NULL, Scale(prompt, ROW_INDENT),
                     i * Scale(prompt, ROW_HEIGHT) - position, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    info.nPos = position;
    SetScrollInfo(scroll, SB_CTL, &info, TRUE);
    InvalidateRect(prompt->Panel, NULL, TRUE);
}

static void Reveal(WARNING_PROMPT *prompt, HWND row)
{
    RECT rect, client;
    GetClientRect(prompt->Panel, &client);
    GetWindowRect(row, &rect);
    MapWindowPoints(NULL, prompt->Panel, (POINT *)&rect, 2);
    if (rect.top < client.top)
        ScrollTo(prompt, prompt->Position + rect.top - client.top);
    else if (rect.bottom > client.bottom)
        ScrollTo(prompt, prompt->Position + rect.bottom - client.bottom);
}

static void Scroll(WARNING_PROMPT *prompt, WORD code)
{
    SCROLLINFO info = { sizeof(info), SIF_TRACKPOS | SIF_PAGE };
    HWND scroll = ScrollBar(prompt);
    if (!scroll || !GetScrollInfo(scroll, SB_CTL, &info))
        return;
    switch (code)
    {
    case SB_LINEUP:
        ScrollTo(prompt, prompt->Position - Scale(prompt, ROW_HEIGHT));
        break;
    case SB_LINEDOWN:
        ScrollTo(prompt, prompt->Position + Scale(prompt, ROW_HEIGHT));
        break;
    case SB_PAGEUP:
        ScrollTo(prompt, prompt->Position - (int)info.nPage);
        break;
    case SB_PAGEDOWN:
        ScrollTo(prompt, prompt->Position + (int)info.nPage);
        break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION:
        ScrollTo(prompt, info.nTrackPos);
        break;
    case SB_TOP:
        ScrollTo(prompt, 0);
        break;
    case SB_BOTTOM:
        ScrollTo(prompt, prompt->Extent);
        break;
    }
}

static LRESULT CALLBACK PanelProc(HWND panel, UINT message, WPARAM wParam, LPARAM lParam)
{
    WARNING_PROMPT *prompt = (WARNING_PROMPT *)GetWindowLongPtrW(panel, GWLP_USERDATA);
    UINT lines = 3;
    assert(prompt);
    assert(prompt->Panel == panel);
    switch (message)
    {
    case WM_COMMAND:
        if (HIWORD(wParam) == BN_SETFOCUS && lParam)
            Reveal(prompt, (HWND)lParam);
        return 0;
    case WM_VSCROLL:
        Scroll(prompt, LOWORD(wParam));
        return 0;
    case WM_MOUSEWHEEL:
        if (!ScrollBar(prompt))
            break;
        SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
        ScrollTo(prompt, prompt->Position - MulDiv(GET_WHEEL_DELTA_WPARAM(wParam),
                                                   (int)lines * Scale(prompt, ROW_HEIGHT), WHEEL_DELTA));
        return 0;
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORSCROLLBAR:
        return SendMessageW(GetParent(panel), message, wParam, lParam);
    }
    return CallWindowProcW(prompt->PanelProc, panel, message, wParam, lParam);
}

static BOOL AddScrollBar(WARNING_PROMPT *prompt, int *width)
{
    SCROLLINFO info = { sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS };
    const int bar = GetSystemMetrics(SM_CXVSCROLL);
    RECT client;
    HWND scroll = CreateWindowExW(0, WC_SCROLLBARW, NULL, WS_CHILD | WS_VISIBLE | SBS_VERT, *width - bar, 0, bar,
                                  Scale(prompt, SCROLLED_HEIGHT), prompt->Panel, (HMENU)(INT_PTR)IDC_SEC_SCROLL,
                                  prompt->Instance, NULL);
    if (!scroll)
        return FALSE;
    GetClientRect(prompt->Panel, &client);
    info.nMax = prompt->Extent - 1;
    info.nPage = client.bottom;
    SetScrollInfo(scroll, SB_CTL, &info, FALSE);
    *width -= bar;
    return TRUE;
}

static BOOL AddRows(HWND window, WARNING_PROMPT *prompt)
{
    HFONT font = (HFONT)SendMessageW(window, WM_GETFONT, 0, 0);
    WCHAR text[128];
    HWND box;
    BOOL scrolled;
    int width, row = 0;
    size_t i;
    for (i = 0; i < ARRAYSIZE(Rows); ++i)
        prompt->Rows += (prompt->Shown & Rows[i].Resource) != 0;
    if (!prompt->Rows)
        return TRUE;
    scrolled = prompt->Rows > PLAIN_ROWS;
    prompt->Extent = prompt->Rows * Scale(prompt, ROW_HEIGHT);
    prompt->Panel =
        CreateWindowExW(WS_EX_CONTROLPARENT | (scrolled ? WS_EX_STATICEDGE : 0), WC_STATICW, NULL,
                        WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | (scrolled ? SS_SUNKEN : 0), Scale(prompt, PANEL_LEFT),
                        Scale(prompt, PANEL_TOP), Scale(prompt, PANEL_WIDTH),
                        scrolled ? Scale(prompt, SCROLLED_HEIGHT) : prompt->Extent, window,
                        (HMENU)(INT_PTR)IDC_SEC_PANEL, prompt->Instance, NULL);
    if (!prompt->Panel)
        return FALSE;
    SetWindowPos(prompt->Panel, GetDlgItem(window, IDC_SEC_LABEL), 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    width = Scale(prompt, PANEL_WIDTH);
    if (scrolled && !AddScrollBar(prompt, &width))
        return FALSE;
    width -= 2 * Scale(prompt, ROW_INDENT);
    for (i = 0; i < ARRAYSIZE(Rows); ++i)
    {
        if (!(prompt->Shown & Rows[i].Resource))
            continue;
        if (!LoadStringW(prompt->Instance, Rows[i].Label, text, ARRAYSIZE(text)))
            text[0] = L'\0';
        box = CreateWindowExW(0, WC_BUTTONW, text,
                              WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX | BS_VCENTER | BS_NOTIFY,
                              Scale(prompt, ROW_INDENT), row * Scale(prompt, ROW_HEIGHT), width,
                              Scale(prompt, ROW_HEIGHT), prompt->Panel, (HMENU)(INT_PTR)(IDC_SEC_ROW + row),
                              prompt->Instance, NULL);
        if (!box)
            return FALSE;
        SendMessageW(box, WM_SETFONT, (WPARAM)font, FALSE);
        if (prompt->Allowed & Rows[i].Resource)
            SendMessageW(box, BM_SETCHECK, BST_CHECKED, 0);
        row++;
    }
    assert(row == prompt->Rows);
    SetWindowLongPtrW(prompt->Panel, GWLP_USERDATA, (LONG_PTR)prompt);
    prompt->PanelProc = (WNDPROC)SetWindowLongPtrW(prompt->Panel, GWLP_WNDPROC, (LONG_PTR)PanelProc);
    return prompt->PanelProc != NULL;
}

static int Layout(HWND window, const WARNING_PROMPT *prompt)
{
    const BOOL rows = prompt->Rows != 0;
    int line = LABEL_TOP, bottom;
    size_t i;
    for (i = 0; i < ARRAYSIZE(Fixed); ++i)
        Place(window, prompt, Fixed[i].Id, Fixed[i].Rect.left, Fixed[i].Rect.top, Fixed[i].Rect.right,
              Fixed[i].Rect.bottom);
    Show(window, IDC_SEC_PUBLISHER, !prompt->Signer);
    Show(window, IDC_SEC_PUBLISHER_LINK, prompt->Signer != NULL);
    Show(window, IDC_SEC_TOP_LINE, rows);
    Show(window, IDC_SEC_LABEL, rows);
    Show(window, IDC_SEC_NOTE, rows);
    Show(window, IDC_SEC_REMEMBER, rows && prompt->Signer);
    if (rows)
    {
        bottom = PANEL_TOP + (prompt->Rows > PLAIN_ROWS ? SCROLLED_HEIGHT : prompt->Rows * ROW_HEIGHT) + NOTE_GAP;
        Place(window, prompt, IDC_SEC_NOTE, TEXT_LEFT, bottom, TEXT_LEFT + TEXT_WIDTH, bottom + NOTE_HEIGHT);
        bottom += NOTE_HEIGHT;
        if (prompt->Signer)
        {
            Place(window, prompt, IDC_SEC_REMEMBER, TEXT_LEFT, bottom, TEXT_LEFT + TEXT_WIDTH,
                  bottom + REMEMBER_HEIGHT);
            bottom += REMEMBER_HEIGHT;
        }
        line = bottom + LINE_GAP;
    }
    Place(window, prompt, IDC_SEC_BOTTOM_LINE, 0, line, LINE_WIDTH, line + LINE_HEIGHT);
    Place(window, prompt, IDOK, CONNECT_LEFT, line + BUTTON_GAP, CONNECT_LEFT + BUTTON_WIDTH,
          line + BUTTON_GAP + BUTTON_HEIGHT);
    Place(window, prompt, IDCANCEL, CANCEL_LEFT, line + BUTTON_GAP, CANCEL_LEFT + BUTTON_WIDTH,
          line + BUTTON_GAP + BUTTON_HEIGHT);
    return line + FOOTER_HEIGHT;
}

static void Size(HWND window, const WARNING_PROMPT *prompt, int height)
{
    MONITORINFO monitor = { sizeof(monitor) };
    RECT outer, client;
    int frameWidth, frameHeight, width, fullHeight;
    GetWindowRect(window, &outer);
    GetClientRect(window, &client);
    frameWidth = outer.right - outer.left - client.right;
    frameHeight = outer.bottom - outer.top - client.bottom;
    width = Scale(prompt, WARNING_WIDTH) + frameWidth;
    fullHeight = Scale(prompt, WARNING_HEIGHT) + frameHeight;
    assert(height <= WARNING_HEIGHT);
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor))
        return;
    SetWindowPos(window, NULL,
                 monitor.rcWork.left + (monitor.rcWork.right - monitor.rcWork.left - width) / 2,
                 monitor.rcWork.top + (monitor.rcWork.bottom - monitor.rcWork.top - fullHeight) / 2, width,
                 Scale(prompt, height) + frameHeight, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void InitSigner(HWND window, const WARNING_PROMPT *prompt)
{
    WCHAR name[256], link[ARRAYSIZE(name) + 8];
    assert(prompt->Signer);
    if (!CertGetNameStringW(prompt->Signer, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, name, ARRAYSIZE(name)))
        name[0] = L'\0';
    _snwprintf(link, ARRAYSIZE(link), L"<a>%ls</a>", name);
    link[ARRAYSIZE(link) - 1] = L'\0';
    SetDlgItemTextW(window, IDC_SEC_PUBLISHER_LINK, link);
}

static BOOL InitWarning(HWND window, WARNING_PROMPT *prompt)
{
    WCHAR text[1024];
    HDC dc = GetDC(window);
    HICON icon = LoadIconW(prompt->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT));
    WCHAR *host = RdpClientWide(prompt->Host);
    int size;
    prompt->Dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : USER_DEFAULT_SCREEN_DPI;
    if (dc)
        ReleaseDC(window, dc);
    size = Scale(prompt, GLYPH_SIZE);
    if (icon)
    {
        SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    }
    prompt->Shield =
        RdpClientGlyphColor(L"shield_error_24_filled", size, prompt->Signer ? SIGNED_SHIELD : UNSIGNED_SHIELD);
    prompt->Computer = (HICON)LoadImageW(prompt->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT), IMAGE_ICON, size, size, 0);
    if (prompt->Computer)
        SendDlgItemMessageW(window, IDC_SEC_ICON, STM_SETICON, (WPARAM)prompt->Computer, 0);
    if (LoadStringW(prompt->Instance, prompt->Signer ? IDS_SEC_SIGNED_HEADER : IDS_SEC_UNSIGNED_HEADER, text,
                    ARRAYSIZE(text)))
        SetDlgItemTextW(window, IDC_SEC_BANNER, text);
    if (LoadStringW(prompt->Instance, prompt->Signer ? IDS_SEC_SIGNED_TEXT : IDS_SEC_UNSIGNED_TEXT, text,
                    ARRAYSIZE(text)))
        SetDlgItemTextW(window, IDC_SEC_TEXT, text);
    if (host)
        SetDlgItemTextW(window, IDC_SEC_HOST, host);
    free(host);
    if (prompt->Signer)
        InitSigner(window, prompt);
    if (!AddRows(window, prompt))
        return FALSE;
    Size(window, prompt, Layout(window, prompt));
    SendMessageW(window, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(window, IDCANCEL), TRUE);
    return TRUE;
}

static void DrawBanner(const WARNING_PROMPT *prompt, const DRAWITEMSTRUCT *item)
{
    WCHAR text[256];
    RECT rect = item->rcItem;
    HBRUSH brush = CreateSolidBrush(prompt->Signer ? SIGNED_BANNER : UNSIGNED_BANNER);
    HFONT font = (HFONT)SendMessageW(item->hwndItem, WM_GETFONT, 0, 0);
    HGDIOBJ old = font ? SelectObject(item->hDC, font) : NULL;
    const int size = Scale(prompt, GLYPH_SIZE);
    if (brush)
    {
        FillRect(item->hDC, &rect, brush);
        DeleteObject(brush);
    }
    if (prompt->Shield)
        DrawIconEx(item->hDC, Scale(prompt, BANNER_ICON), Scale(prompt, BANNER_ICON), prompt->Shield, size, size, 0,
                   NULL, DI_NORMAL);
    if (!GetWindowTextW(item->hwndItem, text, ARRAYSIZE(text)))
        text[0] = L'\0';
    rect.left = Scale(prompt, BANNER_TEXT);
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, RGB(0, 0, 0));
    DrawTextW(item->hDC, text, -1, &rect, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    if (old)
        SelectObject(item->hDC, old);
}

static void Accept(HWND window, WARNING_PROMPT *prompt)
{
    DWORD allowed = 0;
    int row = 0;
    size_t i;
    for (i = 0; i < ARRAYSIZE(Rows); ++i)
    {
        if (!(prompt->Shown & Rows[i].Resource))
            continue;
        if (IsDlgButtonChecked(prompt->Panel, IDC_SEC_ROW + row) == BST_CHECKED)
            allowed |= Rows[i].Resource;
        row++;
    }
    assert(row == prompt->Rows);
    prompt->Allowed = allowed;
    prompt->Remember =
        prompt->Signer && prompt->Rows && IsDlgButtonChecked(window, IDC_SEC_REMEMBER) == BST_CHECKED;
    EndDialog(window, IDOK);
}

static INT_PTR CALLBACK WarningProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    WARNING_PROMPT *prompt = (WARNING_PROMPT *)GetWindowLongPtrW(window, DWLP_USER);
    const NMHDR *header;
    switch (message)
    {
    case WM_INITDIALOG:
        prompt = (WARNING_PROMPT *)lParam;
        assert(prompt);
        SetWindowLongPtrW(window, DWLP_USER, (LONG_PTR)prompt);
        if (!InitWarning(window, prompt))
            EndDialog(window, -1);
        return FALSE;
    case WM_DRAWITEM:
        if (!prompt || wParam != IDC_SEC_BANNER)
            break;
        DrawBanner(prompt, (const DRAWITEMSTRUCT *)lParam);
        return TRUE;
    case WM_NOTIFY:
        header = (const NMHDR *)lParam;
        if (!prompt || (header->code != NM_CLICK && header->code != NM_RETURN))
            break;
        if (header->idFrom == IDC_SEC_TEXT)
        {
            OpenLink(window, ((const NMLINK *)lParam)->item.szUrl);
            return TRUE;
        }
        if (header->idFrom == IDC_SEC_PUBLISHER_LINK && prompt->Signer)
        {
            CryptUIDlgViewContext(CERT_STORE_CERTIFICATE_CONTEXT, (void *)prompt->Signer, window, NULL, 0, NULL);
            return TRUE;
        }
        break;
    case WM_COMMAND:
        if (!prompt)
            break;
        switch (LOWORD(wParam))
        {
        case IDOK:
            Accept(window, prompt);
            return TRUE;
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
        }
        break;
    }
    return FALSE;
}

BOOL RdpClientSecurityPrompt(HINSTANCE instance, HWND owner, const char *host, PCCERT_CONTEXT signer, DWORD shown,
                             DWORD *allowed, BOOL *remember)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_LINK_CLASS | ICC_STANDARD_CLASSES };
    WARNING_PROMPT prompt;
    INT_PTR result = -1;
    assert(host);
    assert(allowed);
    assert(remember);
    ZeroMemory(&prompt, sizeof(prompt));
    prompt.Instance = instance;
    prompt.Host = host;
    prompt.Signer = signer;
    prompt.Shown = shown;
    prompt.Allowed = *allowed & shown;
    InitCommonControlsEx(&controls);
    if (RdpClientGlyphsStart())
    {
        result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_SECURITY), owner, WarningProc, (LPARAM)&prompt);
        if (prompt.Shield)
            DestroyIcon(prompt.Shield);
        if (prompt.Computer)
            DestroyIcon(prompt.Computer);
        RdpClientGlyphsStop();
    }
    if (result != IDOK)
        return FALSE;
    assert(!(prompt.Allowed & ~shown));
    assert(!prompt.Remember || signer);
    *allowed = prompt.Allowed;
    *remember = prompt.Remember;
    return TRUE;
}

BOOL RdpClientCheckSecurity(HINSTANCE instance, rdpSettings *settings, const rdpFile *file, PCCERT_CONTEXT signer)
{
    const char *host;
    DWORD shown, allowed;
    BOOL remember = FALSE;
    assert(settings);
    assert(file);
    host = freerdp_settings_get_string(settings, FreeRDP_ServerHostname);
    if (!host)
        return FALSE;
    shown = RdpClientFileResources(file);
    allowed = signer ? RdpClientPublisherChoices(signer) & shown : 0;
    if (!RdpClientSecurityPrompt(instance, NULL, host, signer, shown, &allowed, &remember))
        return FALSE;
    assert(!(allowed & ~shown));
    if (remember)
        RdpClientRememberChoices(signer, shown, allowed);
    return RdpClientDropResources(settings, shown & ~allowed);
}

BOOL RdpClientCheckPublisher(HINSTANCE instance, rdpSettings *settings, const rdpFile *file, PCCERT_CONTEXT signer)
{
    if (RdpClientLegacyWarning())
        return RdpClientCheckLegacyPublisher(instance, settings, file, signer);
    return RdpClientCheckSecurity(instance, settings, file, signer);
}

BOOL RdpClientCheckFile(HINSTANCE instance, rdpSettings *settings, const WCHAR *path, const rdpFile *file)
{
    PCCERT_CONTEXT signer = NULL;
    BOOL result = FALSE;
    assert(settings);
    assert(path);
    assert(file);
    if (!RdpClientLaunchConsent(instance, NULL))
        return FALSE;
    if (RdpClientReadSignature(path, &signer) == RdpClientCorruptFile)
        RdpClientShowCorrupt(instance, NULL);
    else
        result = RdpClientCheckPublisher(instance, settings, file, signer);
    if (signer)
        CertFreeCertificateContext(signer);
    return result;
}
