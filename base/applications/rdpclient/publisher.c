/*
 * PROJECT:     LiberNT Remote Desktop client
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Warn about a connection file whose publisher cannot be identified
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdlib.h>
#include <freerdp/config.h>
#include <freerdp/channels/audin.h>
#include <freerdp/channels/location.h>
#include <freerdp/channels/rdpdr.h>
#include "certificate.h"
#include "client.h"
#include "dialog.h"
#include "publisher.h"
#include "resource.h"
#include "store.h"

#define PUBLISHER_KEY L"Software\\Microsoft\\Terminal Server Client\\LocalDevices"
#define PUBLISHER_COLUMNS 2

static const struct
{
    DWORD Resource;
    int Id;
} Resources[] = {
    { RDPCLIENT_RESOURCE_DRIVES, IDC_PUB_DRIVES },         { RDPCLIENT_RESOURCE_PORTS, IDC_PUB_PORTS },
    { RDPCLIENT_RESOURCE_CLIPBOARD, IDC_PUB_CLIPBOARD },   { RDPCLIENT_RESOURCE_DEVICES, IDC_PUB_DEVICES },
    { RDPCLIENT_RESOURCE_PRINTERS, IDC_PUB_PRINTERS },     { RDPCLIENT_RESOURCE_MICROPHONE, IDC_PUB_MICROPHONE },
    { RDPCLIENT_RESOURCE_LOCATION, IDC_PUB_LOCATION },
};

static const int Details[] = { IDC_PUB_TOP_LINE, IDC_PUB_LABEL, IDC_PUB_NOTE, IDC_PUB_BOTTOM_LINE };
static const int Footer[] = { IDC_PUB_DETAILS, IDOK, IDCANCEL };

typedef struct PUBLISHER_PROMPT
{
    HINSTANCE Instance;
    const char *Host;
    DWORD Resources;
    BOOL Remember;
    BOOL Expanded;
    int Delta;
    HICON Icons[2];
} PUBLISHER_PROMPT;

static BOOL Asked(const rdpFile *file, const char *name, int fallback)
{
    int value = freerdp_client_rdp_file_get_integer_option(file, name);
    return (value == -1 ? fallback : value) != 0;
}

static BOOL Listed(const rdpFile *file, const char *name)
{
    const char *value = freerdp_client_rdp_file_get_string_option(file, name);
    return value && value[0];
}

DWORD RdpClientFileResources(const rdpFile *file)
{
    DWORD resources = 0;
    assert(file);
    if (Listed(file, "drivestoredirect") || Asked(file, "redirectdrives", 0))
        resources |= RDPCLIENT_RESOURCE_DRIVES;
    if (Asked(file, "redirectcomports", 0))
        resources |= RDPCLIENT_RESOURCE_PORTS;
    if (Asked(file, "redirectclipboard", 1))
        resources |= RDPCLIENT_RESOURCE_CLIPBOARD;
    if (Listed(file, "devicestoredirect"))
        resources |= RDPCLIENT_RESOURCE_DEVICES;
    if (Asked(file, "redirectprinters", 1))
        resources |= RDPCLIENT_RESOURCE_PRINTERS;
    if (Asked(file, "audiocapturemode", 0))
        resources |= RDPCLIENT_RESOURCE_MICROPHONE;
    if (Asked(file, "redirectlocation", 0))
        resources |= RDPCLIENT_RESOURCE_LOCATION;
    return resources;
}

BOOL RdpClientFileTrusted(const char *host, DWORD resources)
{
    WCHAR *name;
    HKEY key;
    DWORD stored = 0, type = REG_NONE, size = sizeof(stored);
    LSTATUS error;
    assert(host);
    name = RdpClientWide(host);
    if (!name)
        return FALSE;
    error = RegOpenKeyExW(HKEY_CURRENT_USER, PUBLISHER_KEY, 0, KEY_QUERY_VALUE, &key);
    if (error == ERROR_SUCCESS)
    {
        error = RegQueryValueExW(key, name, NULL, &type, (BYTE *)&stored, &size);
        RegCloseKey(key);
    }
    free(name);
    return error == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(stored) && !(resources & ~stored);
}

BOOL RdpClientTrustFile(const char *host, DWORD resources)
{
    WCHAR *name;
    HKEY key;
    LSTATUS error;
    assert(host);
    name = RdpClientWide(host);
    if (!name)
        return FALSE;
    error = RegCreateKeyExW(HKEY_CURRENT_USER, PUBLISHER_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
    if (error == ERROR_SUCCESS)
    {
        error = RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE *)&resources, sizeof(resources));
        RegCloseKey(key);
    }
    free(name);
    return error == ERROR_SUCCESS;
}

static RECT ChildRect(HWND window, int id)
{
    RECT rect;
    GetWindowRect(GetDlgItem(window, id), &rect);
    MapWindowPoints(NULL, window, (POINT *)&rect, 2);
    return rect;
}

static void MoveChild(HWND window, int id, int x, int y)
{
    SetWindowPos(GetDlgItem(window, id), NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Grow(HWND window, int delta)
{
    RECT rect;
    GetWindowRect(window, &rect);
    SetWindowPos(window, NULL, 0, 0, rect.right - rect.left, rect.bottom - rect.top + delta,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Show(HWND window, int id, BOOL show)
{
    ShowWindow(GetDlgItem(window, id), show ? SW_SHOW : SW_HIDE);
    EnableWindow(GetDlgItem(window, id), show);
}

static void SetIcon(HWND window, int id, HICON icon)
{
    if (icon)
        SendDlgItemMessageW(window, id, STM_SETICON, (WPARAM)icon, 0);
}

static void LayoutResources(HWND window, PUBLISHER_PROMPT *prompt)
{
    const RECT first = ChildRect(window, IDC_PUB_DRIVES);
    const RECT second = ChildRect(window, IDC_PUB_PORTS);
    const int pitch = ChildRect(window, IDC_PUB_CLIPBOARD).top - first.top;
    const int rows = (ARRAYSIZE(Resources) + PUBLISHER_COLUMNS - 1) / PUBLISHER_COLUMNS;
    const int bottom = first.top + rows * pitch;
    HWND child;
    RECT rect;
    int used = 0, unused;
    size_t i;
    assert(pitch > 0);
    assert(second.left > first.left);
    for (i = 0; i < ARRAYSIZE(Resources); ++i)
    {
        if (!(prompt->Resources & Resources[i].Resource))
            continue;
        MoveChild(window, Resources[i].Id, used % PUBLISHER_COLUMNS ? second.left : first.left,
                  first.top + used / PUBLISHER_COLUMNS * pitch);
        CheckDlgButton(window, Resources[i].Id, BST_CHECKED);
        used++;
    }
    unused = rows - (used + PUBLISHER_COLUMNS - 1) / PUBLISHER_COLUMNS;
    assert(unused >= 0 && unused <= rows);
    if (!unused)
        return;
    for (child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
    {
        GetWindowRect(child, &rect);
        MapWindowPoints(NULL, window, (POINT *)&rect, 2);
        if (rect.top >= bottom)
            SetWindowPos(child, NULL, rect.left, rect.top - unused * pitch, 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    Grow(window, -unused * pitch);
}

static void ShowDetails(HWND window, PUBLISHER_PROMPT *prompt, BOOL expanded)
{
    WCHAR text[64];
    const int delta = expanded ? prompt->Delta : -prompt->Delta;
    RECT rect;
    size_t i;
    assert(prompt->Delta > 0);
    assert(prompt->Expanded != expanded);
    prompt->Expanded = expanded;
    for (i = 0; i < ARRAYSIZE(Details); ++i)
        ShowWindow(GetDlgItem(window, Details[i]), expanded ? SW_SHOW : SW_HIDE);
    for (i = 0; i < ARRAYSIZE(Resources); ++i)
        Show(window, Resources[i].Id, expanded && (prompt->Resources & Resources[i].Resource));
    for (i = 0; i < ARRAYSIZE(Footer); ++i)
    {
        rect = ChildRect(window, Footer[i]);
        MoveChild(window, Footer[i], rect.left, rect.top + delta);
    }
    Grow(window, delta);
    if (LoadStringW(prompt->Instance, expanded ? IDS_PUB_HIDE : IDS_PUB_SHOW, text, ARRAYSIZE(text)))
        SetDlgItemTextW(window, IDC_PUB_DETAILS, text);
    InvalidateRect(window, NULL, TRUE);
}

static void InitPrompt(HWND window, PUBLISHER_PROMPT *prompt)
{
    HDC dc = GetDC(window);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSY) : USER_DEFAULT_SCREEN_DPI;
    int size = MulDiv(32, dpi, USER_DEFAULT_SCREEN_DPI);
    WCHAR *host = RdpClientWide(prompt->Host);
    HICON icon = LoadIconW(prompt->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT));
    if (dc)
        ReleaseDC(window, dc);
    if (icon)
    {
        SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)icon);
        SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)icon);
    }
    prompt->Icons[0] = RdpClientGlyph(L"shield_error_24_regular", size);
    prompt->Icons[1] = (HICON)LoadImageW(prompt->Instance, MAKEINTRESOURCEW(IDI_RDPCLIENT), IMAGE_ICON, size, size, 0);
    SetIcon(window, IDC_PUB_BANNER, prompt->Icons[0]);
    SetIcon(window, IDC_PUB_ICON, prompt->Icons[1]);
    if (host)
        SetDlgItemTextW(window, IDC_PUB_HOST, host);
    free(host);
    LayoutResources(window, prompt);
    prompt->Delta = ChildRect(window, IDC_PUB_DETAILS).top - ChildRect(window, IDC_PUB_TOP_LINE).top;
    prompt->Expanded = TRUE;
    ShowDetails(window, prompt, FALSE);
    SendMessageW(window, DM_SETDEFID, IDCANCEL, 0);
    SendMessageW(window, WM_NEXTDLGCTL, (WPARAM)GetDlgItem(window, IDCANCEL), TRUE);
}

static void Accept(HWND window, PUBLISHER_PROMPT *prompt)
{
    size_t i;
    for (i = 0; i < ARRAYSIZE(Resources); ++i)
    {
        if (IsDlgButtonChecked(window, Resources[i].Id) != BST_CHECKED)
            prompt->Resources &= ~Resources[i].Resource;
    }
    prompt->Remember = IsDlgButtonChecked(window, IDC_PUB_REMEMBER) == BST_CHECKED;
    EndDialog(window, IDOK);
}

static INT_PTR CALLBACK PromptProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    PUBLISHER_PROMPT *prompt = (PUBLISHER_PROMPT *)GetWindowLongPtrW(window, DWLP_USER);
    int id;
    switch (message)
    {
    case WM_INITDIALOG:
        prompt = (PUBLISHER_PROMPT *)lParam;
        assert(prompt);
        SetWindowLongPtrW(window, DWLP_USER, (LONG_PTR)prompt);
        InitPrompt(window, prompt);
        return FALSE;
    case WM_PAINT:
        RdpClientPaintBanner(window, IDC_PUB_BANNER);
        return TRUE;
    case WM_CTLCOLORSTATIC:
        id = GetDlgCtrlID((HWND)lParam);
        if (id != IDC_PUB_BANNER && id != IDC_PUB_HEADER)
            return FALSE;
        SetBkMode((HDC)wParam, TRANSPARENT);
        SetTextColor((HDC)wParam, RGB(0, 0, 0));
        return (INT_PTR)GetStockObject(NULL_BRUSH);
    case WM_COMMAND:
        if (!prompt)
            break;
        switch (LOWORD(wParam))
        {
        case IDC_PUB_DETAILS:
            ShowDetails(window, prompt, !prompt->Expanded);
            return TRUE;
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

BOOL RdpClientPublisherPrompt(HINSTANCE instance, HWND owner, const char *host, DWORD *resources, BOOL *remember)
{
    PUBLISHER_PROMPT prompt;
    INT_PTR result = -1;
    size_t i;
    assert(host);
    assert(resources);
    assert(remember);
    ZeroMemory(&prompt, sizeof(prompt));
    prompt.Instance = instance;
    prompt.Host = host;
    prompt.Resources = *resources;
    if (RdpClientGlyphsStart())
    {
        result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_PUBLISHER), owner, PromptProc, (LPARAM)&prompt);
        for (i = 0; i < ARRAYSIZE(prompt.Icons); ++i)
        {
            if (prompt.Icons[i])
                DestroyIcon(prompt.Icons[i]);
        }
        RdpClientGlyphsStop();
    }
    if (result != IDOK)
        return FALSE;
    assert(!(prompt.Resources & ~*resources));
    *resources = prompt.Resources;
    *remember = prompt.Remember;
    return TRUE;
}

static BOOL DropChannel(rdpSettings *settings, const char *name)
{
    return !freerdp_dynamic_channel_collection_find(settings, name) ||
           freerdp_dynamic_channel_collection_del(settings, name);
}

BOOL RdpClientDropResources(rdpSettings *settings, DWORD resources)
{
    assert(settings);
    if ((resources & RDPCLIENT_RESOURCE_DRIVES) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectDrives, FALSE) ||
         !freerdp_settings_set_string(settings, FreeRDP_DrivesToRedirect, NULL) ||
         !RdpClientDropDevices(settings, RDPDR_DTYP_FILESYSTEM)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_PORTS) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectSerialPorts, FALSE) ||
         !freerdp_settings_set_bool(settings, FreeRDP_RedirectParallelPorts, FALSE) ||
         !RdpClientDropDevices(settings, RDPDR_DTYP_SERIAL) || !RdpClientDropDevices(settings, RDPDR_DTYP_PARALLEL)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_CLIPBOARD) &&
        !freerdp_settings_set_bool(settings, FreeRDP_RedirectClipboard, FALSE))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_PRINTERS) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_RedirectPrinters, FALSE) ||
         !RdpClientDropDevices(settings, RDPDR_DTYP_PRINT)))
        return FALSE;
    if ((resources & RDPCLIENT_RESOURCE_MICROPHONE) &&
        (!freerdp_settings_set_bool(settings, FreeRDP_AudioCapture, FALSE) ||
         !DropChannel(settings, AUDIN_CHANNEL_NAME)))
        return FALSE;
    return !(resources & RDPCLIENT_RESOURCE_LOCATION) || DropChannel(settings, LOCATION_CHANNEL_NAME);
}

BOOL RdpClientCheckPublisher(HINSTANCE instance, rdpSettings *settings, const rdpFile *file)
{
    const char *host;
    DWORD asked, allowed;
    BOOL remember = FALSE;
    assert(settings);
    assert(file);
    host = freerdp_settings_get_string(settings, FreeRDP_ServerHostname);
    if (!host)
        return FALSE;
    asked = RdpClientFileResources(file);
    /* FIXME: signed files are not verified and get the warning for an unknown publisher */
    if (RdpClientFileTrusted(host, asked))
        return TRUE;
    allowed = asked;
    if (!RdpClientPublisherPrompt(instance, NULL, host, &allowed, &remember))
        return FALSE;
    assert(!(allowed & ~asked));
    if (remember)
        RdpClientTrustFile(host, allowed);
    return RdpClientDropResources(settings, asked & ~allowed);
}
